/* SPDX-License-Identifier: GPL-3.0-only */
/* (MOSS v3) MIDI mode: the FM-1 as a plain USB MIDI controller. Nothing sounds, nothing in MOSS's song or ACID
 * changes; the screen shows what goes out. Menu (HOME held) > SEQ > KNOB 3 (MODE): MOSS, ACID, MIDI.
 *
 *   keys        notes on channel 1, velocity 100 (key 1 = F3 at octave 0); OCT- / OCT+: the octave (-3..+3)
 *   knobs       absolute CCs 0..127 on channel 16: KNOB 1..4 = CC 20..23, SELECT 24, ALGORITHM 25, PRESETS 26
 *   buttons     CCs on channel 16, 127 pressed / 0 let go: FX 30, SEL 31, ENV 32, LFO 33, EDIT 34, GLO 35,
 *               HOME 36 (a tap; held: the menu), SAVE 37, ARP 38, SEQ 39, PLAY 40, REC 41 */

static uint8_t midi_bar[27], midi_btn_was_ok;
static uint32_t midi_btn_was;
static char midi_last[24];                        /* the last message, for the screen */

static void midi_send_cc(uint32_t cc, uint32_t v)   /* (main loop: the ring's writer is the audio ISR otherwise) */
{
    fm1_irq_off();
    midi_out_event(0x0Bu | (0xB0u | 15u) << 8 | cc << 16 | v << 24);
    fm1_irq_on();
}

UI_SMALL static void midi_mode_set(int on)
{
    uint32_t i;
    if (on == (int)midi_on)
        return;
    if (on) {
        static uint8_t knobs_set;
        if (song.playing)
            transport_req = 2;
        panic_req = (uint8_t)((1u << NTRK) - 1u);   /* MOSS's notes end */
        layer_unlock();
        perf_on = 0;
        vis_on = 0;
        if (!knobs_set) {                          /* the knobs start in the middle */
            for (i = 0; i < NE; i++)
                knob_abs[i] = 64;
            knobs_set = 1;
        }
        midi_btn_was_ok = 0;
        str_cpy(midi_last, "play the keys", sizeof midi_last);
    } else {
        fm1_irq_off();                             /* every note off on channel 1 (CC 123) */
        midi_out_event(0x0Bu | (0xB0u | MIDI_CH) << 8 | 123u << 16);
        fm1_irq_on();
    }
    midi_on = (uint8_t)on;
    lcd_fill(0, 0, 240, 240, C_BLACK);
    ui.force = 1;
}

/* the mode: 0 MOSS, 1 ACID, 2 MIDI (the menu's MODE) */
static int fm1_mode(void) { return acid_on ? 1 : midi_on ? 2 : 0; }
UI_SMALL static void fm1_mode_set(int m)
{
    int cur = fm1_mode();
    if (m == cur)
        return;
    if (cur == 1)
        acid_mode_set(0);
    else if (cur == 2)
        midi_mode_set(0);
    if (m == 1)
        acid_mode_set(1);
    else if (m == 2)
        midi_mode_set(1);
}

static void midi_note_txt(char *b, uint32_t n)
{
    static const char NM[12][3] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    str_cpy(b, NM[n % 12u], 3);
    fmt_int(b + str_len(b), (int32_t)(n / 12u) - 1);
}

static void midi_input(uint32_t pressed, uint32_t home)
{
    uint32_t k, now = fm1_in.buttons;
    int32_t s;
    while (lk_r != lk_w) {                            /* the keys (seq.c key_down: already sent) */
        uint32_t e = lk_q[lk_r % LKQ];
        lk_r++;
        if ((e >> 8) == KB_MIDI && ((e >> 7) & 1u)) {
            uint32_t key = e & 31u, n = 53u + key + (uint32_t)(12 * midi_oct);
            midi_bar[key % 27u] = 255;
            str_cpy(midi_last, "note ", sizeof midi_last);
            midi_note_txt(midi_last + str_len(midi_last), n);
        }
    }
    if (!midi_btn_was_ok)                             /* (entering: what is held now is not a press) */
        midi_btn_was = now, midi_btn_was_ok = 1;
    for (k = 0; k < NB; k++) {
        uint32_t b = 1u << panel.btn[k], d = (now & b) != 0u, w = (midi_btn_was & b) != 0u;
        if (k == B_OCTDN || k == B_OCTUP) {
            if (d && !w) {
                midi_oct = (int8_t)clamp(midi_oct + (k == B_OCTUP ? 1 : -1), -3, 3);
                str_cpy(midi_last, "octave ", sizeof midi_last);
                fmt_int(midi_last + str_len(midi_last), midi_oct);
                ui.force = 1;
            }
            continue;
        }
        if (k == B_HOME) {                            /* HOME: a tap (its hold is the menu) */
            if (home == BT_TAP) {
                midi_send_cc(36u, 127u);
                midi_send_cc(36u, 0u);
                str_cpy(midi_last, "HOME  cc 36", sizeof midi_last);
            }
            continue;
        }
        if (d != w) {
            midi_send_cc(30u + k, d ? 127u : 0u);
            if (d) {
                str_cpy(midi_last, B_NAME[k], sizeof midi_last);
                str_cpy(midi_last + str_len(midi_last), "  cc ", 6);
                fmt_int(midi_last + str_len(midi_last), (int32_t)(30u + k));
            }
        }
    }
    midi_btn_was = now;
    (void)pressed;
    for (k = 0; k < NE; k++)                          /* the knobs (panel_enc sends their CC) */
        if ((s = panel_enc(k)) != 0) {
            uint32_t cc = k >= EN_K1 ? 20u + k - EN_K1 : 24u + k;
            str_cpy(midi_last, "cc ", sizeof midi_last);
            fmt_int(midi_last + str_len(midi_last), (int32_t)cc);
            str_cpy(midi_last + str_len(midi_last), " = ", 4);
            fmt_int(midi_last + str_len(midi_last), knob_abs[k]);
        }
}

/* the screen: the title with the last message, 27 bars that jump when their key is played and fall back (white
 * keys tall, black keys short, as the keyboard), the four knobs' values */
static void midi_draw(void)
{
    static uint32_t head, foot, last_ms;
    static uint8_t drawn[27];
    static char v[4][6], sub[32];
    static const char *const lab[4] = {"cc 20", "cc 21", "cc 22", "cc 23"};
    const char *val[4] = {v[0], v[1], v[2], v[3]};
    int32_t ratio[4];
    uint32_t i, dt = fm1_ms - last_ms, fall;
    if (!midi_shown_last) {
        lcd_fill(0, 0, 240, 240, C_BLACK);
        memset(drawn, 0, sizeof drawn);
        midi_shown_last = 1;
        ui.force = 1;
    }
    last_ms = fm1_ms;
    fall = dt > 200u ? 255u : dt * 3u;               /* about 1 s from full to nothing */
    for (i = 0; i < 27u; i++) {
        uint32_t x = i * 240u / 27u, w = (i + 1u) * 240u / 27u - x - 1u, black = 0, top = 44, bot = 178, h, y;
        uint32_t pc = (53u + i) % 12u;
        uint16_t col;
        black = ((0x54Au >> pc) & 1u) != 0u;          /* C# D# F# G# A# */
        if ((fm1_in.notes >> i) & 1u)
            midi_bar[i] = 255;                        /* held: stays up */
        else
            midi_bar[i] = (uint8_t)(midi_bar[i] > fall ? midi_bar[i] - fall : 0u);
        h = (uint32_t)midi_bar[i] * (bot - top) / 255u;
        if (black)
            h = h * 2u / 3u;
        if ((uint8_t)h == drawn[i] && !ui.force)
            continue;
        drawn[i] = (uint8_t)h;
        y = bot - h;
        col = black ? TE_COL[1] : TE_COL[3];
        if ((fm1_in.notes >> i) & 1u)
            col = C_WHITE;
        lcd_fill(x, top, w, y - top, C_BLACK);
        if (h)
            lcd_fill(x, y, w, h, col);
        lcd_fill(x, bot, w, 4, black ? TE_G2 : TE_G3);   /* the keyboard's line, always */
    }
    for (i = 0; i < 4u; i++) {
        fmt_int(v[i], knob_abs[EN_K1 + i]);
        ratio[i] = (int32_t)knob_abs[EN_K1 + i] * 1000 / 127;
    }
    str_cpy(sub, midi_last, sizeof sub);
    str_cpy(sub + str_len(sub), midi_oct ? "  oct " : "", 7);
    if (midi_oct)
        fmt_int(sub + str_len(sub), midi_oct);
    layer_title("midi", sub, TE_COL[3], &head);
    te_dials(184, lab, val, ratio, 0x313Du, &foot);
}
