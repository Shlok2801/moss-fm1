/* SPDX-License-Identifier: GPL-3.0-only */
/* (MOSS v3) ACID mode: X0X's 909, 808 and two 303s (firmware/src/acid) played from the FM-1's panel, X0X's way.
 * A live instrument: nothing here is saved (power off and the acid patterns are gone; MOSS's song is untouched).
 * Menu (HOME held) > SEQ > ACID MODE switches between MOSS and ACID.
 *
 *   ALGORITHM   the part: 909, 808, 303 A, 303 B        SELECT   tempo (MOSS's)    PRESETS  the DJ filter (MOSS's)
 *   PLAY        start / stop                            FX held  MOSS's punch-in effects over the acid
 *   STEP page (the default)
 *     drums     white keys: the 16 steps of the sound picked; black keys: pick a sound (and hear it)
 *               ENV + white: accent on the step; LFO + black: that sound muted / back
 *               knobs: the sound's parameters (EDIT: the next four), SEL: the kit's instead
 *     303       white keys: a step on / off; hold a step: knobs = NOTE, GATE, ACCENT, SLIDE
 *               ENV + white: accent, LFO + white: slide; knobs: CUTOFF RESO ENVMOD DECAY (EDIT: the next four)
 *     OCT- OCT+ the 16 steps shown (1-16, 17-32 ...) when the pattern is longer
 *   HOME tap    PATTERN page: white keys pick the pattern (SEL held: every part), at the bar when playing;
 *               SAVE + white: this pattern copied there; REC + white: that pattern cleared;
 *               black keys 1..4: the parts muted / back; knobs LENGTH SWING TRANSPOSE
 *   GLO         MIXER page: knobs LEVEL REV DLY PAN of the part; white keys 1..4 pick the part
 *   ARP         TB-3PO page (303s): OCT+ a new line, OCT- mutate; knobs DENSITY ACCENT SLIDE OCTAVES
 *               (EDIT: ROOT SCALE OCTAVE MUTATE); turning one makes the line again from its seed
 *   SEQ         KEYS page (303s): the 27 keys play the 303 (OCT-/OCT+ the octave, ENV accent, LFO slide);
 *               stopped, with REC lit: each key written on the step shown and on to the next
 *   Tap the page's button again (or HOME) for the STEP page. */

static int acid_core1_job_ok;
int acid_core1_run(void (*fn)(uint32_t), uint32_t arg)   /* (acid.h) the 808 on the second core, as X0X */
{
    acid_core1_job_ok = cpu1_on() ? cpu1_run(fn, arg) : 0;
    return acid_core1_job_ok;
}
int acid_core1_wait(void) { return acid_core1_job_ok ? cpu1_wait() : 1; }

enum { AP_STEP, AP_PAT, AP_MIX, AP_GEN, AP_KEYS };
static uint8_t a_part = ACID_303A, a_page, a_bank, a_rec, a_oct = 2, a_gpage;
static uint8_t a_voice[2], a_kitp[2], a_pp[ACID_NPARTS];
static int8_t a_held = -1, a_keyb = -1;       /* the 303 step held (white key), the key playing in KEYS */
static uint8_t a_held_turned, a_wstep;          /* a knob turned while it was held; KEYS: the step written next */
static uint8_t a_note[2] = {36, 36};            /* the 303's last note (a new step takes it) */

static int a_is303(void) { return a_part >= ACID_303A; }
static int a_b(void) { return a_part - ACID_303A; }
static int a_kit(void) { return a_part == ACID_808; }
static int a_btn(uint32_t b) { return (fm1_in.buttons >> panel.btn[b]) & 1u; }
static int a_white(uint32_t k) { return (int)punch_key(k); }
static int a_black(uint32_t k)
{
    uint32_t i;
    for (i = 0; i < 11u; i++)
        if (PUNCH_BLACK[i] == k)
            return (int)i;
    return -1;
}

UI_SMALL static void acid_note_txt(char *b, int n)
{
    static const char NM[12][3] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    str_cpy(b, NM[n % 12], 3);
    fmt_int(b + str_len(b), n / 12 - 1);
}

/* the knobs' target: a sound's parameters (target, voice, first index) */
UI_SMALL static void a_target(int *t, int *v)
{
    if (a_is303())
        *t = AT_303, *v = a_b();
    else
        *t = a_kit() ? AT_808 : AT_909, *v = a_kitp[a_kit()] ? ACID_KIT : a_voice[a_kit()];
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
        a_page = AP_STEP;
    } else {
        acid_play(0);
        if (a_keyb >= 0)
            acid_bass_off(a_b());
        a_keyb = -1;
    }
    acid_on = (uint8_t)on;
    lcd_fill(0, 0, 240, 240, C_BLACK);
    ui.force = 1;
}

/* ------------------------------------------------------------- keys --- */
UI_SMALL static void acid_key(uint32_t k, uint32_t down)
{
    int w = a_white(k), bl = a_black(k), pat = acid_pat(a_part), b = a_b();
    if (a_page == AP_KEYS && a_is303()) {             /* the keyboard: from F, a_oct octaves up */
        int n = 12 * (a_oct + 1) + 5 + (int)k;
        if (down) {
            acid_bass_on(b, n, a_btn(B_ENV), a_btn(B_LFO) || a_keyb >= 0);
            a_keyb = (int8_t)k;
            a_note[b] = (uint8_t)n;
            if (a_rec && !acid_playing()) {           /* step entry */
                acid_bset(b, pat, a_wstep, n, AG_NOTE, a_btn(B_ENV), a_btn(B_LFO));
                a_wstep = (uint8_t)((a_wstep + 1) % acid_len(a_part, pat));
            }
        } else if (a_keyb == (int)k) {
            acid_bass_off(b);
            a_keyb = -1;
        }
        return;
    }
    if (a_page == AP_PAT) {
        if (!down)
            return;
        if (w >= 0) {
            if (a_btn(B_SAVE)) {
                acid_copy(pat, w);
                ui_message("COPIED");
            } else if (a_btn(B_REC)) {
                acid_clear(-1, w);
                ui_message("CLEARED");
            } else {
                acid_cue(a_btn(B_SCL) ? -1 : a_part, w);
            }
        } else if (bl >= 0 && bl < ACID_NPARTS) {
            acid_mute(bl, !acid_muted(bl));
        }
        return;
    }
    if (a_page == AP_MIX) {
        if (down && w >= 0 && w < ACID_NPARTS)
            a_part = (uint8_t)w;
        else if (down && bl >= 0 && bl < ACID_NPARTS)
            acid_mute(bl, !acid_muted(bl));
        return;
    }
    /* STEP (and TB-3PO: its steps as STEP's) */
    if (!a_is303()) {
        int kit = a_kit();
        if (!down)
            return;
        if (bl >= 0) {
            if (a_btn(B_LFO)) {
                acid_vmute(kit, bl, !acid_vmuted(kit, bl));
            } else {
                a_voice[kit] = (uint8_t)bl;
                a_kitp[kit] = 0;
                acid_drum_hit(kit, bl, a_btn(B_ENV));
            }
        } else if (w >= 0) {
            int s = a_bank * 16 + w;
            if (s >= acid_len(a_part, pat))
                return;
            if (a_btn(B_ENV))
                acid_daccflip(kit, pat, s);
            else
                acid_dflip(kit, pat, a_voice[kit], s);
        }
        return;
    }
    if (w < 0) {                                      /* 303: a black key plays the note it is, a semitone over */
        if (down) {
            acid_bass_on(b, 12 * (a_oct + 1) + 5 + (int)k, a_btn(B_ENV), 0);
            a_keyb = (int8_t)k;
        } else if (a_keyb == (int)k) {
            acid_bass_off(b);
            a_keyb = -1;
        }
        return;
    }
    {
        int s = a_bank * 16 + w, g, n, ac, sl;
        if (s >= acid_len(a_part, pat))
            return;
        g = acid_bgate(b, pat, s), n = acid_bnote(b, pat, s), ac = acid_bacc(b, pat, s), sl = acid_bslide(b, pat, s);
        if (down) {
            if (a_btn(B_ENV))
                acid_bset(b, pat, s, n, g, !ac, sl);
            else if (a_btn(B_LFO))
                acid_bset(b, pat, s, n, g, ac, !sl);
            else {
                a_held = (int8_t)s;
                a_held_turned = 0;
            }
        } else if (a_held == s) {                     /* let go: a tap turns it on / off; a hold that turned a
                                                       * knob leaves it as the knobs set it */
            if (!a_held_turned)
                acid_bset(b, pat, s, g == AG_REST ? a_note[b] : n, g == AG_REST ? AG_NOTE : AG_REST, ac, sl);
            a_held = -1;
        }
    }
}

/* ----------------------------------------------------------- knobs --- */
UI_SMALL static void acid_knob(uint32_t k, int32_t s)
{
    int pat = acid_pat(a_part), t, v, i;
    ui.hot_col = (uint8_t)k;
    ui.hot_t = 40;
    switch (a_page) {
    case AP_PAT:
        if (k == 0u)
            acid_len_set(a_part, pat, (int)clamp(acid_len(a_part, pat) + s, 1, ACID_NSTEPS));
        else if (k == 1u)
            acid_swing((int)clamp(acid_swing_get() + s, 0, 100));
        else if (k == 2u && a_is303())
            acid_transpose_set(a_b(), pat, (int)clamp(acid_transpose(a_b(), pat) + s, -24, 24));
        return;
    case AP_MIX:
        acid_param_set(AT_MIX, a_part, (int)k, acid_param_get(AT_MIX, a_part, (int)k) + (int)accel(EN_K1 + k, s, 127));
        return;
    case AP_GEN:
        if (a_is303()) {
            static const uint8_t G[2][4] = {{AG_DENS, AG_ACC, AG_SLIDE, AG_OCTS}, {AG_ROOT, AG_SCALE, AG_BASEOCT, AG_MUTBARS}};
            int g = G[a_gpage & 1][k], x = acid_gen_get(a_b(), g);
            acid_gen_set(a_b(), g, x + (g <= AG_SLIDE ? (int)accel(EN_K1 + k, s, 100) : (int)s));
            if (acid_gen_get(a_b(), g) != x && g != AG_MUTBARS)
                acid_regen(a_b());
        }
        return;
    default:
        break;
    }
    if (a_is303() && a_held >= 0) {                   /* a step held: its note, gate, accent, slide */
        int b = a_b(), st = a_held, n = acid_bnote(b, pat, st), g = acid_bgate(b, pat, st);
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
        return;
    }
    a_target(&t, &v);
    i = a_pp[a_part] * 4 + (int)k;
    if (i < acid_nparams(t, v)) {
        int mx = acid_param_max(t, v, i);
        acid_param_set(t, v, i, acid_param_get(t, v, i) + (mx > 12 ? (int)accel(EN_K1 + k, s, mx) : (int)s));
    }
}

UI_SMALL static void acid_page(uint32_t p)          /* a page's button: to it, or back to STEP */
{
    a_page = (uint8_t)(a_page == p ? AP_STEP : p);
    a_held = -1;
    if (a_keyb >= 0)
        acid_bass_off(a_b());
    a_keyb = -1;
    ui.force = 1;
}

static void acid_input(uint32_t pressed, uint32_t home)
{
    uint32_t k;
    int32_t s;
    while (lk_r != lk_w) {                            /* the keys (seq.c key_down / key_up, KB_ACID) */
        uint32_t e = lk_q[lk_r % LKQ];
        lk_r++;
        if ((e >> 8) == KB_ACID)
            acid_key(e & 31u, (e >> 7) & 1u);
    }
    if (home == BT_TAP)
        acid_page(AP_PAT);
    for (k = 0; k < NB; k++) {
        if (!((pressed >> panel.btn[k]) & 1u))
            continue;
        switch (k) {
        case B_PLAY:
            acid_play(!acid_playing());
            break;
        case B_GLO:
            acid_page(AP_MIX);
            break;
        case B_ARP:
            acid_page(AP_GEN);
            break;
        case B_SEQ:
            acid_page(AP_KEYS);
            break;
        case B_REC:
            if (a_page == AP_KEYS) {
                a_rec = (uint8_t)!a_rec;
                a_wstep = (uint8_t)(a_bank * 16u);
            }
            break;
        case B_SCL:                                   /* drums: the knobs on the kit / on the sound */
            if (a_page == AP_STEP && !a_is303())
                a_kitp[a_kit()] = (uint8_t)!a_kitp[a_kit()];
            break;
        case B_EDIT: {                                /* the knobs' next four */
            int t, v, n;
            if (a_page == AP_GEN) {
                a_gpage = (uint8_t)!a_gpage;
                break;
            }
            a_target(&t, &v);
            n = (acid_nparams(t, v) + 3) / 4;
            a_pp[a_part] = (uint8_t)((a_pp[a_part] + 1u) % (uint32_t)(n ? n : 1));
            break;
        }
        case B_OCTUP:
        case B_OCTDN: {
            int up = k == B_OCTUP;
            if (a_page == AP_GEN && a_is303()) {
                if (up)
                    acid_gen(a_b());
                else
                    acid_mutate(a_b());
                ui_message(up ? "NEW LINE" : "MUTATED");
            } else if (a_page == AP_KEYS) {
                a_oct = (uint8_t)clamp(a_oct + (up ? 1 : -1), 0, 5);
            } else {
                int nb = (acid_len(a_part, acid_pat(a_part)) + 15) / 16;
                a_bank = (uint8_t)clamp(a_bank + (up ? 1 : -1), 0, nb - 1);
            }
            break;
        }
        default:
            break;
        }
        ui.force = 1;
    }
    if ((s = panel_enc(EN_SELECT)) != 0) {
        song.g[G_BPM] = (int16_t)clamp(song.g[G_BPM] + accel(EN_SELECT, s, 200), GP[G_BPM].min, GP[G_BPM].max);
        ui.bpm_t = 40;
    }
    if ((s = panel_enc(EN_ALGO)) != 0) {
        a_part = (uint8_t)clamp(a_part + s, 0, ACID_NPARTS - 1);
        a_held = -1;
        if (a_bank * 16 >= acid_len(a_part, acid_pat(a_part)))
            a_bank = 0;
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
static uint16_t a_col(int part) { return TE_COL[part & 3]; }

static void acid_draw(void)
{
    static uint32_t head, tiles, foot;
    static tile_t tl[16];
    static char v[4][10], sub[32];
    static const char *lab[4];
    const char *val[4] = {v[0], v[1], v[2], v[3]};
    int32_t ratio[4];
    int i, pat = acid_pat(a_part), len = acid_len(a_part, pat), pos = acid_pos(a_part), t, tv;
    uint16_t col = a_col(a_part);
    if (!acid_shown_last) {
        lcd_fill(0, 0, 240, 240, C_BLACK);
        acid_shown_last = 1;
        ui.force = 1;
    }
    memset(tl, 0, sizeof tl);
    /* the title: the part, its pattern (cued), the page */
    str_cpy(sub, ACID_PART[a_part], sizeof sub);
    str_cpy(sub + str_len(sub), " P", 4);
    fmt_int(sub + str_len(sub), pat + 1);
    if (acid_cued(a_part) >= 0) {
        str_cpy(sub + str_len(sub), ">", 2);
        fmt_int(sub + str_len(sub), acid_cued(a_part) + 1);
    }
    {
        static const char *const PG[5] = {"", " pattern", " mixer", " tb-3po", " keys"};
        str_cpy(sub + str_len(sub), a_page == AP_KEYS && a_rec ? " keys rec" : PG[a_page], 12);
    }
    if (a_page == AP_STEP && !a_is303()) {
        str_cpy(sub + str_len(sub), " ", 2);
        str_cpy(sub + str_len(sub), a_kitp[a_kit()] ? "KIT" : acid_dname(a_kit(), a_voice[a_kit()]), 6);
    }
    if (len > 16 && (a_page == AP_STEP || a_page == AP_GEN || a_page == AP_KEYS)) {
        str_cpy(sub + str_len(sub), " ", 2);
        fmt_int(sub + str_len(sub), a_bank * 16 + 1);
        str_cpy(sub + str_len(sub), "-", 2);
        fmt_int(sub + str_len(sub), a_bank * 16 + 16);
    }
    /* the tiles */
    if (a_page == AP_PAT) {
        int cue = acid_cued(a_part);
        for (i = 0; i < 16; i++) {
            fmt_int(tl[i].lab, i + 1);
            tl[i].bg = i == pat ? col : TE_G1;
            tl[i].fg = i == pat ? C_BLACK : TE_G4;
            if (i == cue)
                tl[i].top = C_WHITE;
        }
    } else if (a_page == AP_MIX) {
        for (i = 0; i < ACID_NPARTS; i++) {
            int m = acid_muted(i);
            str_cpy(tl[i].lab, ACID_PART[i], 8);
            tl[i].bg = m ? TE_G2 : i == a_part ? C_WHITE : a_col(i);
            tl[i].fg = m ? TE_G3 : C_BLACK;
        }
        for (i = ACID_NPARTS; i < 16; i++)
            tl[i].bg = C_BLACK, tl[i].fg = C_BLACK;
    } else {
        for (i = 0; i < 16; i++) {
            int s = a_bank * 16 + i;
            tile_t *x = &tl[i];
            if (s >= len) {
                x->bg = C_BLACK, x->fg = TE_G2;
                continue;
            }
            if (a_is303()) {
                int b = a_b(), g = acid_bgate(b, pat, s);
                if (g == AG_REST)
                    str_cpy(x->lab, "-", 8), x->bg = TE_G1, x->fg = TE_G3;
                else {
                    acid_note_txt(x->lab, acid_bnote(b, pat, s));
                    if (g == AG_TIE)
                        str_cpy(x->lab, "tie", 8);
                    x->bg = col, x->fg = C_BLACK;
                }
                if (acid_bacc(b, pat, s))
                    x->top = C_WHITE;
                x->tag = (uint8_t)acid_bslide(b, pat, s);
                if (a_page == AP_KEYS && a_rec && s == a_wstep)
                    x->top = TE_RED;
            } else {
                int kit = a_kit(), on = acid_dhit(kit, pat, a_voice[kit], s);
                fmt_int(x->lab, s + 1);
                x->bg = on ? col : TE_G1;
                x->fg = on ? C_BLACK : TE_G3;
                if (acid_dacc(kit, pat, s))
                    x->top = C_WHITE;
            }
            if (s == pos)
                x->bg = C_WHITE, x->fg = C_BLACK;
            if (s == a_held)
                x->top = TE_RED;
        }
    }
    /* the knobs */
    for (i = 0; i < 4; i++)
        v[i][0] = 0, ratio[i] = -1, lab[i] = "";
    switch (a_page) {
    case AP_PAT: {
        static const char *const L[4] = {"length", "swing", "transp", ""};
        for (i = 0; i < 4; i++)
            lab[i] = L[i];
        fmt_int(v[0], len), ratio[0] = len * 1000 / ACID_NSTEPS;
        fmt_int(v[1], 50 + acid_swing_get() / 4), ratio[1] = acid_swing_get() * 10;
        if (a_is303())
            fmt_int(v[2], acid_transpose(a_b(), pat)), ratio[2] = (acid_transpose(a_b(), pat) + 24) * 1000 / 48;
        else
            lab[2] = "";
        break;
    }
    case AP_GEN:
        if (a_is303()) {
            static const char *const L[2][4] = {{"density", "accent", "slide", "octaves"}, {"root", "scale", "octave", "mutate"}};
            static const uint8_t G[2][4] = {{AG_DENS, AG_ACC, AG_SLIDE, AG_OCTS}, {AG_ROOT, AG_SCALE, AG_BASEOCT, AG_MUTBARS}};
            for (i = 0; i < 4; i++) {
                int g = G[a_gpage & 1][i], x = acid_gen_get(a_b(), g);
                lab[i] = L[a_gpage & 1][i];
                if (g == AG_ROOT)
                    acid_note_txt(v[i], x + 12), v[i][str_len(v[i]) - 1] = 0;
                else if (g == AG_SCALE)
                    str_cpy(v[i], acid_scale_name(x), 8);
                else if (g == AG_MUTBARS && !x)
                    str_cpy(v[i], "off", 8);
                else
                    fmt_int(v[i], x);
                ratio[i] = g <= AG_SLIDE ? x * 10 : -1;
            }
        } else {
            str_cpy(v[0], "303 only", 10);
        }
        break;
    case AP_KEYS:
        lab[0] = "octave";
        fmt_int(v[0], a_oct + 1);
        break;
    default:
        if (a_is303() && a_held >= 0 && a_page == AP_STEP) {
            int b = a_b(), g = acid_bgate(b, pat, a_held);
            static const char *const L[4] = {"note", "gate", "accent", "slide"};
            static const char *const GN[3] = {"rest", "note", "tie"};
            for (i = 0; i < 4; i++)
                lab[i] = L[i];
            acid_note_txt(v[0], acid_bnote(b, pat, a_held));
            str_cpy(v[1], GN[g % 3], 10);
            str_cpy(v[2], acid_bacc(b, pat, a_held) ? "on" : "off", 10);
            str_cpy(v[3], acid_bslide(b, pat, a_held) ? "on" : "off", 10);
            break;
        }
        if (a_page == AP_MIX) {
            for (i = 0; i < 4; i++) {
                lab[i] = acid_param_name(AT_MIX, a_part, i);
                acid_param_fmt(AT_MIX, a_part, i, v[i]);
                ratio[i] = acid_param_get(AT_MIX, a_part, i) * 1000 / 127;
            }
            break;
        }
        a_target(&t, &tv);
        for (i = 0; i < 4; i++) {
            int pi = a_pp[a_part] * 4 + i;
            if (pi >= acid_nparams(t, tv))
                continue;
            lab[i] = acid_param_name(t, tv, pi);
            acid_param_fmt(t, tv, pi, v[i]);
            ratio[i] = acid_param_get(t, tv, pi) * 1000 / (acid_param_max(t, tv, pi) ? acid_param_max(t, tv, pi) : 1);
        }
        break;
    }
    layer_title(acid_playing() ? "acid >" : "acid", sub, col, &head);
    tiles_draw(tl, &tiles);
    te_dials(184, (const char *const *)lab, val, ratio, 0xAC1Du ^ (uint32_t)a_page * 977u ^ (uint32_t)a_part * 31u ^ (uint32_t)a_pp[a_part], &foot);
}
