/* SPDX-License-Identifier: GPL-3.0-only */
/* (MOSS v3) ACID mode: X0X's 909, 808 and two 303s (firmware/src/acid) as one PERFORM screen: a starting beat,
 * TB-3PO lines, no step editing. A live instrument: nothing here is saved (MOSS's song is untouched).
 * Menu (HOME held) > SEQ > KNOB 3 (ACID MODE) switches between MOSS and ACID.
 *
 *   white keys   row 1  mute 909 | 808 | 303 A | 303 B      (at the bar; a white top while waiting)
 *                rows 2..4: held, back as it was on letting go
 *                row 2  NO KICK | NO SNR | NO HATS | NO 303        (both kits' kicks / snare, rim, clap / hats,
 *                                                                    cymbals, cowbell; both 303s)
 *                row 3  OCT UP | OPEN | ECHO | VERB         (303s an octave up; their filter and env mod opened;
 *                                                            every part's delay / reverb send full)
 *                row 4  ACCENT | SLIDE | DRIVE | DROP       (every 303 note accented / slid, the 303s driven,
 *                                                            the drums out)
 *                (NEW, MUTATE, transpose: the 303 pages)
 *   black keys   the 909's 11 sounds muted / back at once (SEL held: the 808's)
 *   KNOB 1..4    CUTOFF RESO ENVMOD DECAY of the 303 picked, always
 *     ARP held   DENSITY SCALE ROOT RANGE (TB-3PO: the line made again as they turn)
 *     GLO held   LEVEL of 909, 808, 303 A, 303 B
 *     EDIT held  ACCENT DRIVE DLY REV of the 303 picked
 *   ALGORITHM    the 303 picked (A / B)      SELECT tempo      PRESETS the DJ filter      PLAY start / stop
 *   FX held + a key: MOSS's punch-in effects over the acid
 *
 *   SEQ held: the STEP EDITOR (let go: back to playing). ALGORITHM picks the part edited: 909, 808, 303 A, 303 B
 *     303s   white key tapped: the step a note / a rest; a step held + KNOB 1..4: NOTE, GATE (rest/note/tie),
 *            ACCENT, SLIDE; ENV + white key: accent, LFO + white key: slide
 *     drums  black key: picks the sound (and plays it); white key: its hit on that step; ENV + white key: accent
 *     KNOB 1 LENGTH (1..64, each part its own: polymeter), KNOB 2 SWING, KNOB 3 RATE (1/16, 1/16T, 1/32, 1/8T),
 *     KNOB 4 DIR (303s: forward, reverse, ping-pong, random) (no step held); OCT- / OCT+: steps 1-16, 17-32 ...
 *   PART PAGES: hold FX (909), SEL (808), ENV (303 A) or LFO (303 B) for that part alone (let go: back)
 *     drums  black keys: each sound muted / back; white keys 1..11: the sound the knobs play with;
 *            key 13 ALL ON (every sound back), key 14 ACCENT (held: every hit of the kit accented), key 15 CLEAR
 *            (twice: the picked sound's hits gone), key 16 the part muted / back (at the bar)
 *            knobs TUNE DECAY LEVEL DLY of the sound (OCT+ / OCT-: DRIVE REV PAN ATTACK)
 *            key 12 SOLO (held: only that sound of the kit)
 *     303    keys 1..4 MUTE (at the bar), NEW, MUTATE, WAVE (saw / square); 5..8 OCT-, OCT+, -1, +1;
 *            held, that 303 only: 9..12 ACCENT, SLIDE, DRIVE, OPEN; 13..16 OCT UP, ECHO, VERB, CUT
 *            knobs CUTOFF RESO ENVMOD DECAY of that 303 (OCT+ / OCT-: ACCENT DRIVE DLY REV)
 *     (in ACID, FX is the 909's page: MOSS's punch-ins are not on the keys here)
 *   Hold SEQ, ARP, GLO, EDIT, FX, SEL, ENV or LFO and tap HOME: locked open (hands free); while locked, a tap on
 *   another of them moves the lock to it (screen to screen); HOME unlocks
 *   NEW / MUTATE write over a 303's line
 *   REC held 2 s: CLEAR. The main screen: every part empty; the step editor or a part page: that part only
 *   SAVE + the top black key, twice within 3 s: every part empty (the same as in MOSS) */
static int acid_core1_job_ok;
int acid_core1_run(void (*fn)(uint32_t), uint32_t arg)   /* (acid.h) the 808 on the second core, as X0X */
{
    acid_core1_job_ok = cpu1_on() ? cpu1_run(fn, arg) : 0;
    return acid_core1_job_ok;
}
int acid_core1_wait(void) { return acid_core1_job_ok ? cpu1_wait() : 1; }

static uint8_t a_b = 0;                          /* the 303 picked: 0 A, 1 B */
static uint8_t a_arm;                             /* a drum page's CLEAR pressed once (part + 1), till a_arm_ms */
static uint32_t a_arm_ms, a_rec_ms;               /* ... ; REC held since (0: not held) */
static uint8_t a_rec_done;
static uint8_t a_qmute, a_drop, a_drive, a_drv_was[2];   /* mutes waiting for the bar; DROP held (the drums' mutes
                                                   * before it, +1); DRIVE held, the drives before it */
static uint16_t a_down;                           /* rows 2..4's keys held (bit 0 KICK OUT .. 11 DROP) */
static uint32_t a_vm_was[4];                      /* the sound mutes before KICK / SNARE / HATS OUT (both kits) */
static uint8_t a_out_was, a_tp_was[2], a_open_was[2][2], a_send_was[2][ACID_NPARTS];
static int8_t a_lastpos = -1;
static uint8_t a_ed = ACID_303A, a_bank, a_voice[2], a_held_turned;   /* the step editor: the part, the 16 steps
                                                   * shown, each kit's sound picked, a knob turned on the held step */
static int8_t a_held = -1;                        /* the step held (its white key) */
static uint8_t a_note[2] = {36, 36};              /* each 303's last note (a new step takes it) */
static uint8_t a_lock = NB;                       /* a hold button locked open (held + HOME tapped), NB = none */
static int a_hold(uint32_t b) { return a_lock == b || ((fm1_in.buttons >> panel.btn[b]) & 1u); }
static const uint8_t A_LB[8] = {B_SEQ, B_ARP, B_GLO, B_EDIT, B_FX, B_SCL, B_ENV, B_LFO};   /* the lockable buttons */
static uint8_t a_sw = NB, a_sw_keyed;            /* locked: another of them pressed (moves the lock when let go,
                                                   * unless a key was played meanwhile) */
static int a_editing(void) { return a_hold(B_SEQ); }
static const uint8_t A_PGBTN[ACID_NPARTS] = {B_FX, B_SCL, B_ENV, B_LFO};   /* the part pages' buttons */
static uint8_t a_pgsnd[2], a_pgset;               /* each kit's sound on its page; the knob set (OCT+/-) */
static int a_page_part(void)                      /* the part page shown, -1 none (the editor first) */
{
    int i;
    if (a_editing())
        return -1;
    for (i = 0; i < ACID_NPARTS; i++)
        if (a_hold(A_PGBTN[i]))
            return i;
    return -1;
}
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


/* ------------------------------------------------------------- the step editor (SEQ held) --- */
static int ed_len(void)                           /* the steps shown: a drum sound's own length, else the part's */
{
    int pat = acid_pat(a_ed), vl = a_ed < ACID_303A ? acid_vlen(a_ed, pat, a_voice[a_ed]) : 0;
    return vl ? vl : acid_len(a_ed, pat);
}
static int ed_pos(void) { return a_ed < ACID_303A ? acid_vpos(a_ed, a_voice[a_ed]) : acid_pos(a_ed); }
static void acid_note_txt(char *b, int n)
{
    static const char NM[12][3] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    str_cpy(b, NM[n % 12], 3);
    fmt_int(b + str_len(b), n / 12 - 1);
}
UI_SMALL static void ed_key(uint32_t k, uint32_t down)
{
    int w = (int)punch_key(k), bl = a_black(k), pat = acid_pat(a_ed), s;
    if (a_ed < ACID_303A) {                            /* drums */
        int kit = a_ed;
        if (!down)
            return;
        if (bl >= 0) {
            a_voice[kit] = (uint8_t)bl;
            acid_drum_hit(kit, bl, a_btn(B_ENV));
            return;
        }
        if (w < 0 || (s = a_bank * 16 + w) >= ed_len())
            return;
        if (a_btn(B_ENV))
            acid_daccflip(kit, pat, s);
        else
            acid_dflip(kit, pat, a_voice[kit], s);
        return;
    }
    if (w < 0 || (s = a_bank * 16 + w) >= acid_len(a_ed, pat))
        return;
    {
        int b = a_ed - ACID_303A, g = acid_bgate(b, pat, s), n = acid_bnote(b, pat, s);
        int ac = acid_bacc(b, pat, s), sl = acid_bslide(b, pat, s);
        if (down) {
            if (a_btn(B_ENV))
                acid_bset(b, pat, s, n, g, !ac, sl);
            else if (a_btn(B_LFO))
                acid_bset(b, pat, s, n, g, ac, !sl);
            else
                a_held = (int8_t)s, a_held_turned = 0;
        } else if (a_held == s) {                     /* let go: a tap turns it on / off; a hold that turned a
                                                       * knob leaves it as the knobs set it */
            if (!a_held_turned)
                acid_bset(b, pat, s, g == AG_REST ? a_note[b] : n, g == AG_REST ? AG_NOTE : AG_REST, ac, sl);
            a_held = -1;
        }
    }
}
UI_SMALL static void ed_knob(uint32_t k, int32_t s)
{
    int pat = acid_pat(a_ed);
    ui.hot_col = (uint8_t)k;
    ui.hot_t = 40;
    if (a_ed >= ACID_303A && a_held >= 0) {           /* the held step's note, gate, accent, slide */
        int b = a_ed - ACID_303A, st = a_held, n = acid_bnote(b, pat, st), g = acid_bgate(b, pat, st);
        int ac = acid_bacc(b, pat, st), sl = acid_bslide(b, pat, st);
        if (k == 0u)
            n = (int)clamp(n + s, 12, 96), a_note[b] = (uint8_t)n, g = g == AG_REST ? AG_NOTE : g;
        else if (k == 1u)
            g = (int)clamp(g + (s > 0 ? 1 : -1), AG_REST, AG_TIE);
        else if (k == 2u)
            ac = s > 0;
        else
            sl = s > 0;
        acid_bset(b, pat, st, n, g, ac, sl);
        a_held_turned = 1;
        if (k == 0u && !acid_playing())              /* (stopped: hear the note) */
            acid_bass_on(b, n, ac, 0), acid_bass_off(b);
        return;
    }
    if (k == 0u)
        acid_len_set(a_ed, pat, (int)clamp(acid_len(a_ed, pat) + s, 1, ACID_NSTEPS));
    else if (k == 1u)
        acid_swing((int)clamp(acid_swing_get() + s, 0, 100));
    else if (k == 2u)                                 /* the part's step length */
        acid_rate_set(a_ed, pat, (int)clamp(acid_rate(a_ed, pat) + (s > 0 ? 1 : -1), 0, 3));
    else if (a_ed >= ACID_303A)                       /* a 303's direction */
        acid_dir_set(a_ed, pat, (int)clamp(acid_dir(a_ed, pat) + (s > 0 ? 1 : -1), 0, 3));
    else {                                            /* drums: the sound's own length (0: the kit's) */
        int v = a_voice[a_ed];
        acid_vlen_set(a_ed, pat, v, (int)clamp(acid_vlen(a_ed, pat, v) + s, 0, ACID_NSTEPS));
        if (a_bank * 16 >= ed_len())
            a_bank = 0;
    }
}

/* ------------------------------------------------------------- the part pages (FX / SEL / ENV / LFO held) --- */
/* a knob's parameter on part page p: target, voice, index (-1 none) */
static int a_pidx(int t, int v, const char *name)
{
    int i, n = acid_nparams(t, v);
    for (i = 0; i < n; i++) {
        const char *a = acid_param_name(t, v, i), *b = name;
        while (*a && *a == *b)
            a++, b++;
        if (!*a && !*b)
            return i;
    }
    return -1;
}
static void pg_par(int p, uint32_t k, int *t, int *v, int *i)
{
    static const char *const DN[2][4] = {{"Tune", "Decay", "Level", "Dly"}, {"Drive", "Rev", "Pan", "Attack"}};
    static const char *const BN[2][4] = {{"Cutoff", "Reso", "EnvMod", "Decay"}, {"Accent", "Drive", "", ""}};
    if (p < ACID_303A) {
        *t = p == ACID_808 ? AT_808 : AT_909, *v = a_pgsnd[p];
        *i = a_pidx(*t, *v, DN[a_pgset & 1][k]);
    } else if (a_pgset && k >= 2u) {
        *t = AT_MIX, *v = p, *i = k == 2u ? AM_DLY : AM_REV;
    } else {
        *t = AT_303, *v = p - ACID_303A, *i = a_pidx(AT_303, *v, BN[a_pgset & 1][k]);
    }
}

/* the part pages' held keys (that part only); back as it was on letting go */
static uint8_t a_pgh[16];                         /* a page key held: its part + 1 (0: none) */
static uint8_t pgw_drv[2], pgw_open[2][2], pgw_tp[2], pgw_send[2][2], pgw_cut[2];
static uint16_t pgw_solo[2];                      /* SOLO: the kit's sound mutes before it */
UI_SMALL static void pg_hold(int p, int w, int on)
{
    if (p < ACID_303A) {                          /* drums: key 12 SOLO, key 14 ACCENT */
        int i;
        if (w == 13) {
            acid_hold_kit(p, on);
            return;
        }
        if (w != 11)
            return;
        for (i = 0; i < ACID_NDRUM; i++) {
            if (on) {
                pgw_solo[p] = (uint16_t)((pgw_solo[p] & ~(1u << i)) | (uint32_t)acid_vmuted(p, i) << i);
                acid_vmute(p, i, i != a_pgsnd[p]);
            } else {
                acid_vmute(p, i, (pgw_solo[p] >> i) & 1u);
            }
        }
        return;
    }
    {
        int b = p - ACID_303A, k;
        switch (w) {
        case 8: acid_hold_b(b, AH_ACC, on); break;
        case 9: acid_hold_b(b, AH_SLIDE, on); break;
        case 10:                                  /* DRIVE */
            if (on)
                pgw_drv[b] = (uint8_t)acid_param_get(AT_303, b, P303_DRIVE);
            acid_param_set(AT_303, b, P303_DRIVE, on ? 100 : pgw_drv[b]);
            break;
        case 11:                                  /* OPEN: cutoff, env mod */
            for (k = 0; k < 2; k++) {
                int pi = k ? 2 : 0;
                if (on)
                    pgw_open[b][k] = (uint8_t)acid_param_get(AT_303, b, pi);
                acid_param_set(AT_303, b, pi, on ? (int)clamp(pgw_open[b][k] + (k ? 30 : 45), 0, 127) : pgw_open[b][k]);
            }
            break;
        case 12: {                                /* OCT UP */
            int pat = acid_pat(p);
            if (on)
                pgw_tp[b] = (uint8_t)(acid_transpose(b, pat) + 24);
            acid_transpose_set(b, pat, on ? (int)clamp(pgw_tp[b] - 24 + 12, -24, 24) : pgw_tp[b] - 24);
            break;
        }
        case 13: case 14: {                       /* ECHO / VERB: this 303's send full */
            int am = w == 13 ? AM_DLY : AM_REV, x = w - 13;
            if (on)
                pgw_send[b][x] = (uint8_t)acid_param_get(AT_MIX, p, am);
            acid_param_set(AT_MIX, p, am, on ? 110 : pgw_send[b][x]);
            break;
        }
        case 15:                                  /* CUT: out at once while held */
            if (on)
                pgw_cut[b] = (uint8_t)acid_muted(p);
            acid_mute(p, on ? 1 : pgw_cut[b]);
            break;
        default: break;
        }
    }
}

UI_SMALL static void pg_key(int p, uint32_t k, uint32_t down)
{
    int w = (int)punch_key(k), bl = a_black(k), i;
    if (w >= 0 && (p < ACID_303A ? w == 11 || w == 13 : w >= 8)) {   /* a held key */
        if (down && !a_pgh[w]) {
            a_pgh[w] = (uint8_t)(p + 1);
            pg_hold(p, w, 1);
        }
        return;
    }
    if (!down)
        return;
    if (p < ACID_303A) {
        if (bl >= 0)
            acid_vmute(p, bl, !acid_vmuted(p, bl));
        else if (w >= 0 && w < ACID_NDRUM)
            a_pgsnd[p] = (uint8_t)w;
        else if (w == 12)
            for (i = 0; i < ACID_NDRUM; i++)
                acid_vmute(p, i, 0);
        else if (w == 14) {                            /* CLEAR: the picked sound's hits (twice within 1.5 s) */
            if (a_arm == p + 1 && fm1_ms - a_arm_ms < 1500u) {
                int st, pat = acid_pat(p);
                for (st = 0; st < acid_len(p, pat); st++)
                    if (acid_dhit(p, pat, a_pgsnd[p], st))
                        acid_dflip(p, pat, a_pgsnd[p], st);
                a_arm = 0;
                ui_message("SOUND CLEARED");
            } else {
                a_arm = (uint8_t)(p + 1), a_arm_ms = fm1_ms;
                ui_say("AGAIN: ", "CLEAR");
            }
        }
        else if (w == 15) {
            if (acid_playing())
                a_qmute ^= (uint8_t)(1u << p);
            else
                acid_mute(p, !acid_muted(p));
        }
        return;
    }
    {
        int b = p - ACID_303A, pat = acid_pat(p);
        switch (w) {
        case 0:
            if (acid_playing())
                a_qmute ^= (uint8_t)(1u << p);
            else
                acid_mute(p, !acid_muted(p));
            break;
        case 1: acid_gen(b); ui_message("NEW LINE"); break;
        case 2: acid_mutate(b); ui_message("MUTATED"); break;
        case 3: {
            int wi = a_pidx(AT_303, b, "Wave");
            if (wi >= 0)
                acid_param_set(AT_303, b, wi, !acid_param_get(AT_303, b, wi));
            break;
        }
        case 4: case 5: case 6: case 7: {
            static const int8_t D[4] = {-12, 12, -1, 1};
            acid_transpose_set(b, pat, (int)clamp(acid_transpose(b, pat) + D[w - 4], -24, 24));
            break;
        }
        default: break;
        }
    }
}
UI_SMALL static void pg_knob(int p, uint32_t k, int32_t s)
{
    int t, v, i;
    ui.hot_col = (uint8_t)k;
    ui.hot_t = 40;
    pg_par(p, k, &t, &v, &i);
    if (i >= 0) {
        int mx = acid_param_max(t, v, i);
        acid_param_set(t, v, i, acid_param_get(t, v, i) + (mx > 12 ? (int)accel(EN_K1 + k, s, mx) : (int)s));
    }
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

/* rows 2..3's holds: on press the state is kept, on release it comes back */
/* (acid_dname's order: 909 BD SD LT MT HT RS CP CH OH CR RD, 808 BD SD LT MT HT RS CP CB CY OH CH) */
static const uint8_t OUT_909[3][4] = {{0, 255, 255, 255}, {1, 5, 6, 255}, {7, 8, 9, 10}};
static const uint8_t OUT_808[3][4] = {{0, 255, 255, 255}, {1, 5, 6, 255}, {10, 9, 8, 7}};
UI_SMALL static void a_sounds_out(int g, int on)  /* KICK / SNARE / HATS OUT */
{
    int kit, j;
    for (kit = 0; kit < 2; kit++)
        for (j = 0; j < 4; j++) {
            int v = kit ? OUT_808[g][j] : OUT_909[g][j], bit = kit * 16 + v;
            if (v == 255)
                continue;
            if (on) {
                a_vm_was[g] = (a_vm_was[g] & ~(1u << bit)) | (uint32_t)acid_vmuted(kit, v) << bit;
                acid_vmute(kit, v, 1);
            } else {
                acid_vmute(kit, v, (a_vm_was[g] >> bit) & 1u);
            }
        }
}
UI_SMALL static void a_hold_key(int h, int on)    /* h: 0 KICK OUT .. 11 DROP */
{
    int b, k;
    switch (h) {
    case 0: case 1: case 2: a_sounds_out(h, on); break;
    case 3:                                       /* 303 OUT */
        if (on)
            a_out_was = (uint8_t)(acid_muted(ACID_303A) | acid_muted(ACID_303B) << 1);
        acid_mute(ACID_303A, on ? 1 : a_out_was & 1);
        acid_mute(ACID_303B, on ? 1 : (a_out_was >> 1) & 1);
        break;
    case 4:                                       /* OCT UP: both 303s, +12 while held */
        for (b = 0; b < 2; b++) {
            int pat = acid_pat(A303(b));
            if (on)
                a_tp_was[b] = (uint8_t)(acid_transpose(b, pat) + 24);
            acid_transpose_set(b, pat, on ? (int)clamp(a_tp_was[b] - 24 + 12, -24, 24) : a_tp_was[b] - 24);
        }
        break;
    case 5:                                       /* OPEN: cutoff and env mod up */
        for (b = 0; b < 2; b++)
            for (k = 0; k < 2; k++) {
                int pi = k ? 2 : 0;               /* Cutoff, EnvMod (bass303's first parameters) */
                if (on) {
                    a_open_was[b][k] = (uint8_t)acid_param_get(AT_303, b, pi);
                    acid_param_set(AT_303, b, pi, (int)clamp(a_open_was[b][k] + (k ? 30 : 45), 0, 127));
                } else {
                    acid_param_set(AT_303, b, pi, a_open_was[b][k]);
                }
            }
        break;
    case 6: case 7: {                             /* ECHO / VERB: every part's send full */
        int am = h == 6 ? AM_DLY : AM_REV, x = h - 6;
        for (b = 0; b < ACID_NPARTS; b++) {
            if (on) {
                a_send_was[x][b] = (uint8_t)acid_param_get(AT_MIX, b, am);
                acid_param_set(AT_MIX, b, am, 110);
            } else {
                acid_param_set(AT_MIX, b, am, a_send_was[x][b]);
            }
        }
        break;
    }
    case 8: acid_hold(AH_ACC, on); break;
    case 9: acid_hold(AH_SLIDE, on); break;
    case 10: a_drive_hold(on); break;
    default: a_drums_drop(on); break;
    }
}

UI_SMALL static void acid_key(uint32_t k, uint32_t down)
{
    int w = (int)punch_key(k), bl = a_black(k);
    if (down && bl == 10 && a_btn(B_SAVE)) {          /* SAVE + the top black key twice: CLEAR ALL, as in MOSS */
        static uint8_t armed;
        static uint32_t armed_ms;
        int q;
        if (!(armed && fm1_ms - armed_ms < 3000u)) {
            armed = 1, armed_ms = fm1_ms;
            ui_message("AGAIN: CLEAR ALL");
            return;
        }
        armed = 0;
        for (q = 0; q < ACID_NPARTS; q++)
            acid_clear(q, acid_pat(q));
        a_held = -1;
        ui_message("ALL CLEARED");
        ui.force = 1;
        return;
    }
    if (!down && w >= 0 && a_pgh[w]) {               /* a part page's held key let go (page open or not) */
        pg_hold(a_pgh[w] - 1, w, 0);
        a_pgh[w] = 0;
        return;
    }
    if (!down && w >= 4 && ((a_down >> (w - 4)) & 1u))
        ;                                             /* (a held key let go: its hold ends, editing or not) */
    else if (a_editing() || (!down && a_held >= 0)) {
        ed_key(k, down);
        return;
    }
    else if (a_page_part() >= 0) {
        pg_key(a_page_part(), k, down);
        return;
    }
    if (bl >= 0) {                                    /* a 909 sound muted / back, at once (the 808's: its page) */
        if (down)
            acid_vmute(0, bl, !acid_vmuted(0, bl));
        return;
    }
    if (w < 0)
        return;
    if (w >= 4) {                                     /* rows 2..4: held */
        uint32_t bit = 1u << (w - 4);
        if (down == (uint32_t)((a_down & bit) != 0))
            return;
        a_down = (uint16_t)(down ? a_down | bit : a_down & ~bit);
        a_hold_key(w - 4, (int)down);
        return;
    }
    if (!down)
        return;
    if (acid_playing())                               /* row 1: mutes, at the bar (now when stopped) */
        a_qmute ^= (uint8_t)(1u << w);
    else
        acid_mute(w, !acid_muted(w));
}

/* ----------------------------------------------------------- knobs --- */
enum { AK_SOUND, AK_GEN, AK_MIX, AK_MORE };
static uint32_t a_knobs(void)                         /* what the knobs are now: the held button's set */
{
    return a_hold(B_ARP) ? AK_GEN : a_hold(B_GLO) ? AK_MIX : a_hold(B_EDIT) ? AK_MORE : AK_SOUND;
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
    if (a_editing()) {
        ed_knob(k, s);
        return;
    }
    if (a_page_part() >= 0) {
        pg_knob(a_page_part(), k, s);
        return;
    }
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
    {                                                 /* hold SEQ / ARP / GLO / EDIT / FX / SEL / ENV / LFO + tap HOME:
                                                       * locked open. While locked, tapping another of them moves the
                                                       * lock there (screen to screen); HOME again unlocks */
        if (a_lock != NB && home == BT_TAP) {
            if (a_lock == B_SEQ)
                a_held = -1;
            a_lock = NB;
            a_sw = NB;
            ui.force = 1;
        } else if (home == BT_TAP) {
            for (k = 0; k < 8u; k++)
                if ((fm1_in.buttons >> panel.btn[A_LB[k]]) & 1u) {
                    a_lock = A_LB[k];
                    ui_message("LOCKED");
                    ui.force = 1;
                    break;
                }
        } else if (a_lock != NB) {
            for (k = 0; k < 8u; k++)                  /* a press: a move, if no key is played before it is let go
                                                       * (ENV / LFO + a key in the editor stay accent / slide) */
                if (A_LB[k] != a_lock && ((pressed >> panel.btn[A_LB[k]]) & 1u))
                    a_sw = A_LB[k], a_sw_keyed = 0;
        }
    }
    while (lk_r != lk_w) {                            /* the keys (seq.c key_down / key_up, KB_ACID) */
        uint32_t e = lk_q[lk_r % LKQ];
        lk_r++;
        if ((e >> 8) == KB_ACID) {
            if ((e >> 7) & 1u)
                a_sw_keyed = 1;
            acid_key(e & 31u, (e >> 7) & 1u);
        }
    }
    if (a_sw != NB && !((fm1_in.buttons >> panel.btn[a_sw]) & 1u)) {   /* the button let go: the lock moves */
        if (!a_sw_keyed && a_lock != NB) {
            if (a_lock == B_SEQ)
                a_held = -1;
            a_lock = a_sw;
            ui.force = 1;
        }
        a_sw = NB;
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
    if ((fm1_in.buttons >> panel.btn[B_REC]) & 1u) {  /* REC held 2 s: CLEAR (every part, or the one edited / paged) */
        if (!a_rec_ms)
            a_rec_ms = fm1_ms | 1u;
        else if (!a_rec_done && fm1_ms - a_rec_ms >= 2000u) {
            int one = a_editing() ? a_ed : a_page_part(), q;
            for (q = 0; q < ACID_NPARTS; q++)
                if (one < 0 || q == one)
                    acid_clear(q, acid_pat(q));
            a_held = -1;
            a_rec_done = 1;
            ui_message(one < 0 ? "ALL CLEARED" : "PART CLEARED");
            ui.force = 1;
        }
    } else {
        a_rec_ms = 0;
        a_rec_done = 0;
    }
    if ((pressed >> panel.btn[B_PLAY]) & 1u) {
        acid_play(!acid_playing());
        ui.force = 1;
    }
    if ((s = panel_enc(EN_SELECT)) != 0) {
        song.g[G_BPM] = (int16_t)clamp(song.g[G_BPM] + accel(EN_SELECT, s, 200), GP[G_BPM].min, GP[G_BPM].max);
        ui.bpm_t = 40;
    }
    if ((s = panel_enc(EN_ALGO)) != 0) {
        if (a_editing()) {                            /* the step editor: the part edited */
            a_ed = (uint8_t)clamp(a_ed + s, 0, ACID_NPARTS - 1);
            a_held = -1;
            if (a_bank * 16 >= ed_len())
                a_bank = 0;
        } else {
            a_b = (uint8_t)(s > 0 ? 1 : 0);
            a_ed = (uint8_t)A303(a_b);                /* (SEQ then opens on the 303 picked) */
        }
        ui.force = 1;
    }
    if (a_page_part() >= 0 && ((pressed >> panel.btn[B_OCTUP]) & 1u || (pressed >> panel.btn[B_OCTDN]) & 1u)) {
        a_pgset = (uint8_t)!a_pgset;                  /* the part page's other four knobs */
        ui.force = 1;
    }
    if (a_editing() && ((pressed >> panel.btn[B_OCTUP]) & 1u || (pressed >> panel.btn[B_OCTDN]) & 1u)) {
        int nb = (ed_len() + 15) / 16;
        a_bank = (uint8_t)clamp(a_bank + ((pressed >> panel.btn[B_OCTUP]) & 1u ? 1 : -1), 0, nb - 1);
        ui.force = 1;
    }
    if ((s = panel_enc(EN_PRESET)) != 0)
        song.g[G_FILT] = (int16_t)clamp(song.g[G_FILT] + accel(EN_PRESET, s, 127), -64, 63);
    for (k = 0; k < 4u; k++)
        if ((s = panel_enc(EN_K1 + k)) != 0)
            acid_knob(k, s);
}


/* ------------------------------------------------------------- the lights (ui_input.c ui_leds) --- */
/* the keys lit: the step editor, the steps that play (the part edited; drums: the sound picked, and its black key),
 * the step playing blinking through them; a part page, its sounds heard / its held keys; the main screen, the parts
 * heard, the held keys, the 909's sounds heard */
static uint32_t acid_keys_lit(void)
{
    uint32_t m = 0, i, blink = (fm1_ms / 125u) & 1u;
    int p = a_page_part();
    if (a_editing()) {
        int pat = acid_pat(a_ed), len = ed_len(), pos = ed_pos();
        for (i = 0; i < 16u; i++) {
            int st = a_bank * 16 + (int)i, on;
            if (st >= len)
                continue;
            on = a_ed < ACID_303A ? acid_dhit(a_ed, pat, a_voice[a_ed], st)
                                  : acid_bgate(a_ed - ACID_303A, pat, st) != AG_REST;
            if (acid_playing() && st == pos)
                on = !on || blink;
            if (on)
                m |= 1u << key_of_white(i);
        }
        if (a_ed < ACID_303A)
            m |= 1u << PUNCH_BLACK[a_voice[a_ed] % 11u];
        return m;
    }
    if (p >= 0) {
        if (p < ACID_303A) {
            for (i = 0; i < (uint32_t)ACID_NDRUM; i++)
                if (!acid_vmuted(p, (int)i))
                    m |= 1u << PUNCH_BLACK[i];
            m |= 1u << key_of_white(a_pgsnd[p]);
            if (!acid_muted(p))
                m |= 1u << key_of_white(15);
        } else if (!acid_muted(p)) {
            m |= 1u << key_of_white(0);
        }
        for (i = 0; i < 16u; i++)
            if (a_pgh[i])
                m |= 1u << key_of_white(i);
        return m;
    }
    for (i = 0; i < ACID_NPARTS; i++)
        if (!acid_muted((int)i) || ((a_qmute >> i) & 1u && blink))
            m |= 1u << key_of_white(i);
    for (i = 0; i < 12u; i++)
        if ((a_down >> i) & 1u)
            m |= 1u << key_of_white(4u + i);
    for (i = 0; i < 11u; i++)
        if (!acid_vmuted(0, (int)i))
            m |= 1u << PUNCH_BLACK[i];
    return m;
}
static void acid_btn_leds(uint8_t *nl)               /* the button held or locked lit (locked: blinking) */
{
    static const uint8_t B[8] = {B_SEQ, B_ARP, B_GLO, B_EDIT, B_FX, B_SCL, B_ENV, B_LFO};
    uint32_t i;
    for (i = 0; i < 8u; i++)
        if (a_hold(B[i]))
            led_put(nl, panel.btn[B[i]], a_lock != B[i] || ((fm1_ms / 300u) & 1u) || ((fm1_in.buttons >> panel.btn[B[i]]) & 1u));
}

/* ----------------------------------------------------------- screen --- */
static const char *const ACID_PART[ACID_NPARTS] = {"909", "808", "303 A", "303 B"};

UI_SMALL static void pg_draw(int p, uint32_t *head, uint32_t *tiles, uint32_t *foot, tile_t *tl, char (*v)[10], char *sub)
{
    const char *lab[4], *val[4] = {v[0], v[1], v[2], v[3]};
    int32_t ratio[4];
    int i;
    uint16_t col = TE_COL[p & 3];
    if (p < ACID_303A) {
        for (i = 0; i < ACID_NDRUM; i++) {
            int m = acid_vmuted(p, i);
            str_cpy(tl[i].lab, acid_dname(p, i), 8);
            tl[i].bg = m ? TE_G2 : col, tl[i].fg = m ? TE_G3 : C_BLACK;
            if (i == a_pgsnd[p])
                tl[i].top = C_WHITE;
        }
        str_cpy(tl[11].lab, "solo", 8);
        tl[11].bg = a_pgh[11] ? C_WHITE : TE_DIM[p & 3], tl[11].fg = a_pgh[11] ? C_BLACK : TE_G4;
        str_cpy(tl[12].lab, "all on", 8), tl[12].bg = TE_G1, tl[12].fg = TE_G4;
        str_cpy(tl[13].lab, "accent", 8);
        tl[13].bg = a_pgh[13] ? C_WHITE : TE_DIM[p & 3], tl[13].fg = a_pgh[13] ? C_BLACK : TE_G4;
        str_cpy(tl[14].lab, "clear", 8), tl[14].bg = TE_G1, tl[14].fg = TE_RED;
        str_cpy(tl[15].lab, acid_muted(p) ? "muted" : "mute", 8);
        tl[15].bg = acid_muted(p) ? TE_G2 : TE_DIM[p & 3], tl[15].fg = TE_G4;
        if ((a_qmute >> p) & 1u)
            tl[15].top = C_WHITE;
        str_cpy(sub, acid_dname(p, a_pgsnd[p]), 40);

    } else {
        static const char *const L[8] = {"mute", "new", "mutate", "wave", "oct-", "oct+", "-1", "+1"};
        int b = p - ACID_303A, tp = acid_transpose(b, acid_pat(p)), wi = a_pidx(AT_303, b, "Wave");
        for (i = 0; i < 8; i++) {
            str_cpy(tl[i].lab, L[i], 8);
            tl[i].bg = TE_G1, tl[i].fg = col;
        }
        if (acid_muted(p))
            str_cpy(tl[0].lab, "muted", 8), tl[0].bg = TE_G2, tl[0].fg = TE_G3;
        else
            tl[0].bg = col, tl[0].fg = C_BLACK;
        if ((a_qmute >> p) & 1u)
            tl[0].top = C_WHITE;
        if (wi >= 0)
            str_cpy(tl[3].lab, acid_param_get(AT_303, b, wi) ? "square" : "saw", 8);
        {
            static const char *const HL[8] = {"accent", "slide", "drive", "open", "oct up", "echo", "verb", "cut"};
            for (i = 0; i < 8; i++) {
                int on = a_pgh[8 + i] != 0;
                str_cpy(tl[8 + i].lab, HL[i], 8);
                tl[8 + i].bg = on ? C_WHITE : TE_DIM[p & 3], tl[8 + i].fg = on ? C_BLACK : TE_G4;
            }
        }
        sub[0] = 0;
        if (tp) {
            str_cpy(sub, tp > 0 ? "+" : "", 2);
            fmt_int(sub + str_len(sub), tp);
        }
    }
    for (i = 0; i < 4; i++) {
        int t, vv, pi;
        pg_par(p, (uint32_t)i, &t, &vv, &pi);
        if (pi < 0) {
            lab[i] = "", v[i][0] = 0, ratio[i] = -1;
            continue;
        }
        lab[i] = t == AT_MIX ? (pi == AM_DLY ? "Dly" : "Rev") : acid_param_name(t, vv, pi);
        acid_param_fmt(t, vv, pi, v[i]);
        ratio[i] = acid_param_get(t, vv, pi) * 1000 / (acid_param_max(t, vv, pi) ? acid_param_max(t, vv, pi) : 1);
    }
    if (a_lock == A_PGBTN[p])
        str_cpy(sub + str_len(sub), " LOCK", 6);
    layer_title(ACID_PART[p], sub, col, head);
    tiles_draw(tl, tiles);
    te_dials(184, (const char *const *)lab, val, ratio, 0x9A6Eu ^ (uint32_t)p * 31u ^ a_pgset * 7u ^ a_pgsnd[p & 1] * 131u, foot);
}

UI_SMALL static void ed_draw(uint32_t *head, uint32_t *tiles, uint32_t *foot, tile_t *tl, char (*v)[10], char *sub)
{
    const char *lab[4] = {"length", "swing", "", ""}, *val[4] = {v[0], v[1], v[2], v[3]};
    int32_t ratio[4] = {-1, -1, -1, -1};
    int i, pat = acid_pat(a_ed), len = ed_len(), pos = ed_pos(), drums = a_ed < ACID_303A;
    int kit = a_ed, b = a_ed - ACID_303A;
    uint16_t col = TE_COL[a_ed & 3];
    for (i = 0; i < 16; i++) {
        int st = a_bank * 16 + i;
        tile_t *x = &tl[i];
        if (st >= len) {
            x->bg = C_BLACK, x->fg = TE_G2;
            continue;
        }
        if (drums) {
            int on = acid_dhit(kit, pat, a_voice[kit], st);
            fmt_int(x->lab, st + 1);
            x->bg = on ? col : TE_G1, x->fg = on ? C_BLACK : TE_G3;
            if (acid_dacc(kit, pat, st))
                x->top = C_WHITE;
        } else {
            int g = acid_bgate(b, pat, st);
            if (g == AG_REST)
                str_cpy(x->lab, "-", 8), x->bg = TE_G1, x->fg = TE_G3;
            else {
                if (g == AG_TIE)
                    str_cpy(x->lab, "tie", 8);
                else
                    acid_note_txt(x->lab, acid_bnote(b, pat, st));
                x->bg = col, x->fg = C_BLACK;
            }
            if (acid_bacc(b, pat, st))
                x->top = C_WHITE;
            x->tag = (uint8_t)acid_bslide(b, pat, st);
        }
        if (st == pos && acid_playing())
            x->bg = C_WHITE, x->fg = C_BLACK;
        if (st == a_held)
            x->top = TE_RED;
    }
    str_cpy(sub, "edit ", 40);
    str_cpy(sub + str_len(sub), ACID_PART[a_ed], 8);
    if (drums) {
        str_cpy(sub + str_len(sub), " ", 2);
        str_cpy(sub + str_len(sub), acid_dname(kit, a_voice[kit]), 6);
    }
    if (len > 16) {
        str_cpy(sub + str_len(sub), " ", 2);
        fmt_int(sub + str_len(sub), a_bank * 16 + 1);
        str_cpy(sub + str_len(sub), "-", 2);
        fmt_int(sub + str_len(sub), a_bank * 16 + 16);
    }
    if (!drums && a_held >= 0) {
        static const char *const GN[3] = {"rest", "note", "tie"};
        lab[0] = "note", lab[1] = "gate", lab[2] = "accent", lab[3] = "slide";
        acid_note_txt(v[0], acid_bnote(b, pat, a_held));
        str_cpy(v[1], GN[acid_bgate(b, pat, a_held) % 3], 10);
        str_cpy(v[2], acid_bacc(b, pat, a_held) ? "on" : "off", 10);
        str_cpy(v[3], acid_bslide(b, pat, a_held) ? "on" : "off", 10);
    } else {
        static const char *const RT[4] = {"1/16", "1/16T", "1/32", "1/8T"}, *const DR[4] = {"fwd", "rev", "pong", "rnd"};
        int pl = acid_len(a_ed, pat);
        fmt_int(v[0], pl), ratio[0] = pl * 1000 / ACID_NSTEPS;
        fmt_int(v[1], 50 + acid_swing_get() / 4), ratio[1] = acid_swing_get() * 10;
        lab[2] = "rate", str_cpy(v[2], RT[acid_rate(a_ed, pat)], 10);
        if (!drums)
            lab[3] = "dir", str_cpy(v[3], DR[acid_dir(a_ed, pat)], 10);
        else {                                        /* the sound's own length */
            int vl = acid_vlen(a_ed, pat, a_voice[a_ed]);
            lab[3] = "snd len";
            if (vl)
                fmt_int(v[3], vl), ratio[3] = vl * 1000 / ACID_NSTEPS;
            else
                str_cpy(v[3], "kit", 10);
        }
    }
    if (a_lock == B_SEQ)
        str_cpy(sub + str_len(sub), " LOCK", 6);
    layer_title(acid_playing() ? "edit >" : "edit", sub, col, head);
    tiles_draw(tl, tiles);
    te_dials(184, (const char *const *)lab, val, ratio, 0xED17u ^ (uint32_t)a_ed * 31u ^ (uint32_t)(a_held >= 0), foot);
}

static void acid_draw(void)
{
    static uint32_t head, tiles, foot;
    static tile_t tl[16];
    static char v[4][10], sub[40];
    static const char *const HOLD[12] = {"no kick", "no snr", "no hats", "no 303", "oct up", "open", "echo",
                                         "verb", "accent", "slide", "drive", "drop"};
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
    if (a_editing() || a_held >= 0) {                 /* the step editor */
        ed_draw(&head, &tiles, &foot, tl, v, sub);
        return;
    }
    if (a_page_part() >= 0) {                         /* a part page */
        pg_draw(a_page_part(), &head, &tiles, &foot, tl, v, sub);
        return;
    }
    for (i = 0; i < ACID_NPARTS; i++) {               /* row 1: the parts, heard in their colour */
        int m = acid_muted(i) || (a_drop && i < 2);
        str_cpy(tl[i].lab, ACID_PART[i], 8);
        tl[i].bg = m ? TE_G2 : TE_COL[i];
        tl[i].fg = m ? TE_G3 : C_BLACK;
        if ((a_qmute >> i) & 1u)
            tl[i].top = C_WHITE;
    }
    for (i = 0; i < 12; i++) {                        /* rows 2..4: held (white while held) */
        int on = (a_down >> i) & 1u;
        str_cpy(tl[4 + i].lab, HOLD[i], 8);
        tl[4 + i].bg = on ? C_WHITE : i < 4 ? TE_G1 : i < 8 ? TE_DIM[0] : TE_DIM[2 + a_b];
        tl[4 + i].fg = on ? C_BLACK : i < 4 ? TE_COL[0] : TE_G4;
    }
    /* the sub line: the 303 picked, its transpose, the sounds muted */
    str_cpy(sub, a_b ? "B " : "A ", sizeof sub);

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
    if (a_lock != NB)
        str_cpy(sub + str_len(sub), " LOCK", 6);
    layer_title(acid_playing() ? "acid >" : "acid", sub, col, &head);
    tiles_draw(tl, &tiles);
    te_dials(184, (const char *const *)lab, val, ratio, 0xAC1Du ^ a_knobs() * 977u ^ a_b * 31u, &foot);
}
