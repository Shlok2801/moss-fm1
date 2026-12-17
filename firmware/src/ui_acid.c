/* SPDX-License-Identifier: GPL-3.0-only */
/* (MOSS v3) ACID mode: X0X's 909, 808 and two 303s (firmware/src/acid) as one PERFORM screen: built-in grooves,
 * TB-3PO lines, no step editing. A live instrument: nothing here is saved (MOSS's song is untouched).
 * Menu (HOME held) > SEQ > KNOB 3 (ACID MODE) switches between MOSS and ACID.
 *
 *   white keys   row 1  mute 909 | 808 | 303 A | 303 B      (at the bar; a white top while waiting)
 *                row 2  NEW line | MUTATE | OCT- | OCT+     (the 303 picked)
 *                row 3  -1 | +1 | GROOVE< | GROOVE>         (transpose the 303 picked; the drums' groove, at the bar)
 *                row 4  ACCENT | SLIDE | DRIVE | DROP       (held: every 303 note accented / slid, the 303s driven,
 *                                                            the drums out)
 *   black keys   the 909's 11 sounds muted / back at once (SEL held: the 808's)
 *   KNOB 1..4    CUTOFF RESO ENVMOD DECAY of the 303 picked, always
 *     ARP held   DENSITY SCALE ROOT RANGE (TB-3PO: the line made again as they turn)
 *     GLO held   LEVEL of 909, 808, 303 A, 303 B
 *     EDIT held  ACCENT DRIVE DLY REV of the 303 picked
 *   ALGORITHM    the 303 picked (A / B)      SELECT tempo      PRESETS the DJ filter      PLAY start / stop
 *   FX held + a key: MOSS's punch-in effects over the acid */
static int acid_core1_job_ok;
int acid_core1_run(void (*fn)(uint32_t), uint32_t arg)   /* (acid.h) the 808 on the second core, as X0X */
{
    acid_core1_job_ok = cpu1_on() ? cpu1_run(fn, arg) : 0;
    return acid_core1_job_ok;
}
int acid_core1_wait(void) { return acid_core1_job_ok ? cpu1_wait() : 1; }

static uint8_t a_b = 0;                          /* the 303 picked: 0 A, 1 B */
static uint8_t a_groove;                          /* the groove (pattern) asked for */
static uint8_t a_qmute, a_drop, a_drive, a_drv_was[2];   /* mutes waiting for the bar; DROP held (the drums' mutes
                                                   * before it, +1); DRIVE held, the drives before it */
static uint8_t a_down;                            /* row 4's keys held (bit 0 ACCENT .. 3 DROP) */
static int8_t a_lastpos = -1;
#define A303(b) (ACID_303A + (b))
#define P303_DRIVE 8                              /* bass303 parameter: Drive (its list: acid_param_name) */
static int a_btn(uint32_t b) { return (fm1_in.buttons >> panel.btn[b]) & 1u; }
static int a_black(uint32_t k)
{
    uint32_t i;
    for (i = 0; i < 11u; i++)
        if (PUNCH_BLACK[i] == k)
            return (int)i;
    return -1;
}

UI_SMALL static void acid_mode_set(int on)
{
    if (on == (int)acid_on)
        return;
    if (on) {
        if (song.playing)
            transport_req = 2;
        panic_req = (uint8_t)((1u << NTRK) - 1u);   /* MOSS's notes end */
        layer_unlock();
        perf_on = 0;
        vis_on = 0;
    } else {
        acid_play(0);
    }
    acid_on = (uint8_t)on;
    lcd_fill(0, 0, 240, 240, C_BLACK);
    ui.force = 1;
}

/* ------------------------------------------------------------- keys --- */
UI_SMALL static void a_drums_drop(int on)               /* DROP: the drums out while held, back as they were */
{
    if (on && !a_drop) {
        a_drop = (uint8_t)(1u | acid_muted(ACID_909) << 1 | acid_muted(ACID_808) << 2);
        acid_mute(ACID_909, 1);
        acid_mute(ACID_808, 1);
    } else if (!on && a_drop) {
        acid_mute(ACID_909, (a_drop >> 1) & 1);
        acid_mute(ACID_808, (a_drop >> 2) & 1);
        a_drop = 0;
    }
}
UI_SMALL static void a_drive_hold(int on)
{
    int b;
    if (on == (int)a_drive)
        return;
    for (b = 0; b < 2; b++) {
        if (on) {
            a_drv_was[b] = (uint8_t)acid_param_get(AT_303, b, P303_DRIVE);
            acid_param_set(AT_303, b, P303_DRIVE, 100);
        } else {
            acid_param_set(AT_303, b, P303_DRIVE, a_drv_was[b]);
        }
    }
    a_drive = (uint8_t)on;
}
UI_SMALL static void acid_key(uint32_t k, uint32_t down)
{
    int w = (int)punch_key(k), bl = a_black(k), pat = acid_pat(A303(a_b));
    if (bl >= 0) {                                    /* a drum sound muted / back, at once */
        int kit = a_btn(B_SCL) ? 1 : 0;
        if (down)
            acid_vmute(kit, bl, !acid_vmuted(kit, bl));
        return;
    }
    if (w < 0)
        return;
    if (w >= 12) {                                    /* row 4: held */
        uint32_t bit = 1u << (w - 12);
        a_down = (uint8_t)(down ? a_down | bit : a_down & ~bit);
        if (w == 12)
            acid_hold(AH_ACC, down);
        else if (w == 13)
            acid_hold(AH_SLIDE, down);
        else if (w == 14)
            a_drive_hold(down);
        else
            a_drums_drop(down);
        return;
    }
    if (!down)
        return;
    switch (w) {
    case 0: case 1: case 2: case 3:                   /* mutes, at the bar (now when stopped) */
        if (acid_playing())
            a_qmute ^= (uint8_t)(1u << w);
        else
            acid_mute(w, !acid_muted(w));
        break;
    case 4:
        acid_gen(a_b);
        ui_message("NEW LINE");
        break;
    case 5:
        acid_mutate(a_b);
        ui_message("MUTATED");
        break;
    case 6: case 7: case 8: case 9: {                 /* OCT- OCT+ -1 +1 */
        static const int8_t D[4] = {-12, 12, -1, 1};
        acid_transpose_set(a_b, pat, (int)clamp(acid_transpose(a_b, pat) + D[w - 6], -24, 24));
        break;
    }
    case 10: case 11:                                 /* the groove, at the bar */
        a_groove = (uint8_t)((a_groove + (w == 11 ? 1u : ACID_NGROOVES - 1u)) % ACID_NGROOVES);
        acid_cue(ACID_909, a_groove);
        acid_cue(ACID_808, a_groove);
        break;
    default:
        break;
    }
}

/* ----------------------------------------------------------- knobs --- */
enum { AK_SOUND, AK_GEN, AK_MIX, AK_MORE };
static uint32_t a_knobs(void)                         /* what the knobs are now: the held button's set */
{
    return a_btn(B_ARP) ? AK_GEN : a_btn(B_GLO) ? AK_MIX : a_btn(B_EDIT) ? AK_MORE : AK_SOUND;
}
static const uint8_t A_GEN[4] = {AG_DENS, AG_SCALE, AG_ROOT, AG_OCTS};
/* a knob's parameter (target, voice, index); AT_N for TB-3PO's */
static void a_knob_par(uint32_t k, int *t, int *v, int *i)
{
    switch (a_knobs()) {
    case AK_GEN: *t = AT_N, *v = a_b, *i = A_GEN[k]; break;
    case AK_MIX: *t = AT_MIX, *v = (int)k, *i = AM_LEVEL; break;
    case AK_MORE:
        if (k < 2u)
            *t = AT_303, *v = a_b, *i = k ? P303_DRIVE : 4;   /* Accent, Drive */
        else
            *t = AT_MIX, *v = A303(a_b), *i = k == 2u ? AM_DLY : AM_REV;
        break;
    default: *t = AT_303, *v = a_b, *i = (int)k; break;   /* Cutoff Reso EnvMod Decay */
    }
}
UI_SMALL static void acid_knob(uint32_t k, int32_t s)
{
    int t, v, i;
    ui.hot_col = (uint8_t)k;
    ui.hot_t = 40;
    a_knob_par(k, &t, &v, &i);
    if (t == AT_N) {
        int x = acid_gen_get(v, i);
        acid_gen_set(v, i, x + (i == AG_DENS ? (int)accel(EN_K1 + k, s, 100) : (s > 0 ? 1 : -1)));
        if (acid_gen_get(v, i) != x)
            acid_regen(v);
    } else {
        int mx = acid_param_max(t, v, i);
        acid_param_set(t, v, i, acid_param_get(t, v, i) + (mx > 12 ? (int)accel(EN_K1 + k, s, mx) : (int)s));
    }
}

static void acid_input(uint32_t pressed, uint32_t home)
{
    uint32_t k;
    int32_t s;
    int pos;
    (void)home;
    while (lk_r != lk_w) {                            /* the keys (seq.c key_down / key_up, KB_ACID) */
        uint32_t e = lk_q[lk_r % LKQ];
        lk_r++;
        if ((e >> 8) == KB_ACID)
            acid_key(e & 31u, (e >> 7) & 1u);
    }
    pos = acid_pos(ACID_909);
    if (a_qmute && (!acid_playing() || (pos >= 0 && pos < a_lastpos))) {   /* a new bar: the mutes waiting */
        for (k = 0; k < ACID_NPARTS; k++)
            if ((a_qmute >> k) & 1u) {
                if (a_drop && k < 2u)                 /* (DROP held: it takes effect when DROP lets go) */
                    a_drop ^= (uint8_t)(2u << k);
                else
                    acid_mute((int)k, !acid_muted((int)k));
            }
        a_qmute = 0;
    }
    a_lastpos = (int8_t)pos;
    if ((pressed >> panel.btn[B_PLAY]) & 1u) {
        acid_play(!acid_playing());
        ui.force = 1;
    }
    if ((s = panel_enc(EN_SELECT)) != 0) {
        song.g[G_BPM] = (int16_t)clamp(song.g[G_BPM] + accel(EN_SELECT, s, 200), GP[G_BPM].min, GP[G_BPM].max);
        ui.bpm_t = 40;
    }
    if ((s = panel_enc(EN_ALGO)) != 0) {
        a_b = (uint8_t)(s > 0 ? 1 : 0);
        ui.force = 1;
    }
    if ((s = panel_enc(EN_PRESET)) != 0)
        song.g[G_FILT] = (int16_t)clamp(song.g[G_FILT] + accel(EN_PRESET, s, 127), -64, 63);
    for (k = 0; k < 4u; k++)
        if ((s = panel_enc(EN_K1 + k)) != 0)
            acid_knob(k, s);
}

/* ----------------------------------------------------------- screen --- */
static const char *const ACID_PART[ACID_NPARTS] = {"909", "808", "303 A", "303 B"};

static void acid_draw(void)
{
    static uint32_t head, tiles, foot;
    static tile_t tl[16];
    static char v[4][10], sub[40];
    static const char *const ROW[12] = {"", "", "", "", "new", "mutate", "oct-", "oct+", "-1", "+1", "groove<", "groove>"};
    static const char *const HOLD[4] = {"accent", "slide", "drive", "drop"};
    const char *lab[4], *val[4] = {v[0], v[1], v[2], v[3]};
    int32_t ratio[4];
    int i, pat = acid_pat(A303(a_b)), tp = acid_transpose(a_b, pat), nm = 0;
    uint16_t col = TE_COL[2 + a_b];
    if (!acid_shown_last) {
        lcd_fill(0, 0, 240, 240, C_BLACK);
        acid_shown_last = 1;
        ui.force = 1;
    }
    memset(tl, 0, sizeof tl);
    for (i = 0; i < ACID_NPARTS; i++) {               /* row 1: the parts, heard in their colour */
        int m = acid_muted(i) || (a_drop && i < 2);
        str_cpy(tl[i].lab, ACID_PART[i], 8);
        tl[i].bg = m ? TE_G2 : TE_COL[i];
        tl[i].fg = m ? TE_G3 : C_BLACK;
        if ((a_qmute >> i) & 1u)
            tl[i].top = C_WHITE;
    }
    for (i = 4; i < 12; i++) {
        str_cpy(tl[i].lab, ROW[i], 8);
        tl[i].bg = TE_G1, tl[i].fg = i < 8 ? col : TE_G4;
    }
    for (i = 0; i < 4; i++) {                         /* row 4: held */
        int on = (a_down >> i) & 1u;
        str_cpy(tl[12 + i].lab, HOLD[i], 8);
        tl[12 + i].bg = on ? C_WHITE : TE_DIM[2 + a_b];
        tl[12 + i].fg = on ? C_BLACK : TE_G4;
    }
    if (acid_playing() && acid_pos(ACID_909) >= 0 && (acid_pos(ACID_909) & 3) == 0)
        tl[10].top = tl[11].top = TE_COL[0];          /* (the beat on the groove keys) */
    /* the sub line: the 303 picked, the groove (and the one waiting), the transpose, the sounds muted */
    str_cpy(sub, a_b ? "B " : "A ", sizeof sub);
    str_cpy(sub + str_len(sub), acid_groove_name(acid_pat(ACID_909)), 10);
    if (acid_cued(ACID_909) >= 0) {
        str_cpy(sub + str_len(sub), ">", 2);
        str_cpy(sub + str_len(sub), acid_groove_name(acid_cued(ACID_909)), 10);
    }
    if (tp) {
        str_cpy(sub + str_len(sub), tp > 0 ? " +" : " ", 3);
        fmt_int(sub + str_len(sub), tp);
    }
    for (i = 0; i < 2 * ACID_NDRUM && str_len(sub) < 30u; i++)
        if (acid_vmuted(i / ACID_NDRUM, i % ACID_NDRUM)) {
            if (++nm > 3) {
                str_cpy(sub + str_len(sub), "..", 3);
                break;
            }
            str_cpy(sub + str_len(sub), " -", 3);
            str_cpy(sub + str_len(sub), acid_dname(i / ACID_NDRUM, i % ACID_NDRUM), 4);
        }
    /* the knobs */
    for (i = 0; i < 4; i++) {
        int t, vv, pi;
        a_knob_par((uint32_t)i, &t, &vv, &pi);
        if (t == AT_N) {
            static const char *const GL[4] = {"density", "scale", "root", "range"};
            int x = acid_gen_get(vv, pi);
            lab[i] = GL[i];
            if (pi == AG_SCALE)
                str_cpy(v[i], acid_scale_name(x), 10);
            else if (pi == AG_ROOT) {
                static const char NM[12][3] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
                str_cpy(v[i], NM[x % 12], 10);
            } else
                fmt_int(v[i], x);
            ratio[i] = pi == AG_DENS ? x * 10 : -1;
        } else {
            lab[i] = t == AT_MIX && pi == AM_LEVEL ? ACID_PART[vv] : acid_param_name(t, vv, pi);
            acid_param_fmt(t, vv, pi, v[i]);
            ratio[i] = acid_param_get(t, vv, pi) * 1000 / (acid_param_max(t, vv, pi) ? acid_param_max(t, vv, pi) : 1);
        }
    }
    layer_title(acid_playing() ? "acid >" : "acid", sub, col, &head);
    tiles_draw(tl, &tiles);
    te_dials(184, (const char *const *)lab, val, ratio, 0xAC1Du ^ a_knobs() * 977u ^ a_b * 31u, &foot);
}
