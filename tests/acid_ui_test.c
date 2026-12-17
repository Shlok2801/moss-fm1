/* SPDX-License-Identifier: GPL-3.0-only */
/* (MOSS v3) ACID mode on the real UI (tests/ui_pages_test.c's harness, MOSS_ACID 1, the ACID units linked):
 * the menu switches MOSS <-> ACID; PLAY plays the acid (sound out, MOSS's sequencer stopped); ALGORITHM picks
 * the part; the drum steps, sounds, accents, mutes; the 303's steps (tap, hold + knobs, accent, slide); the
 * PATTERN page (cue, copy, clear, length, swing); the MIXER; TB-3PO (new line, mutate, knobs regenerate);
 * KEYS (play, step entry); FX held still punches in; then random use: every draw on the screen.
 * Screens in DIR/acid-*.ppm.
 *   cc ... tests/acid_ui_test.c build/host/acid/*.o -lm (tests/run_tests.sh) */
#define MOSS_ACID 1
#define UI_PAGES_HARNESS_ONLY 1
#include "ui_pages_test.c"
#include "../firmware/src/ui_acid.c"

static double rms_blocks(uint32_t nb)                /* the mix out, nb blocks */
{
    static int32_t o[CTL * 2];
    double e = 0;
    uint32_t b, i;
    for (b = 0; b < nb; b++) {
        mix_block(o, CTL);
        for (i = 0; i < CTL * 2u; i++)
            e += (double)o[i] * o[i];
    }
    return sqrt(e / (nb * CTL * 2.0));
}
static void knob(uint32_t e, int32_t v) { encs[panel.enc[e]] = v; frame(); }
static void hold(uint32_t b) { fm1_in.buttons |= BT(b); }
static void let(uint32_t b) { fm1_in.buttons &= ~BT(b); }
static uint32_t white(int w) { return punch_key_of_fx((uint32_t)w); }   /* white key w (0..15) -> key */
static uint32_t black(int b) { return PUNCH_BLACK[b]; }

int main(int argc, char **argv)
{
    uint32_t i;
    outdir = argc > 1 ? argv[1] : "build/host";
    panel = PANEL_DEFAULT;
    layers_init();
    settings.palette = 4;
    palette_set(4);
    host_tracks_init();
    for (i = 0; i < NPART; i++) { set_engine_of(&trk[i], TRK_DEF[i][0]); apply_preset_to(&trk[i], TRK_DEF[i][1]); trk[i].engine = trk[i].eng_req; }
    TDRUM->p[P_E0] = DRUM_DEFAULT_KIT;
    acid_init();
    go_home(); ui.force = 1; frame();

    /* MOSS playing, then the menu's ACID MODE: MOSS stops, the screen is ACID's */
    transport_req = 1; frames(3);
    check(song.playing, "MOSS plays first");
    ui.menu = 1; ui.menu_sel = MI_ACID; ui.force = 1; frame(); ppm("acid-menu");
    tap(B_OCTUP);
    check(acid_on && !ui.menu, "menu > SEQ > ACID MODE, OCT+: ACID mode, the menu closed");
    frames(3);
    check(!song.playing, "ACID mode: MOSS's sequencer stopped");
    check(rms_blocks(400) < 50.0, "ACID mode, stopped: silence (MOSS's tracks not rendered)");
    ppm("acid-303-step");

    /* PLAY: the demo pattern (909 groove, TB-3PO line on 303 A) */
    tap(B_PLAY);
    check(acid_playing(), "PLAY: the acid plays");
    {
        double r = rms_blocks(1500);
        printf("ui:   (acid mix rms %.0f)\n", r);
        check(r > 1000.0, "the acid is heard through MOSS's master");
    }
    transport_req = 1; frames(2);
    check(!song.playing, "a MOSS start (MIDI START) in ACID mode: MOSS stays stopped");

    /* the 303 A steps: tap a rest -> a note; hold + knobs; ENV / LFO + key */
    {
        int pat = acid_pat(ACID_303A), s;
        for (s = 0; s < 16 && acid_bgate(0, pat, s) != AG_REST; s++) ;
        check(s < 16, "the demo line has a rest");
        key(white(s));
        check(acid_bgate(0, pat, s) == AG_NOTE, "303: a white key tapped on a rest: a note");
        key(white(s));
        check(acid_bgate(0, pat, s) == AG_REST, "303: tapped again: a rest");
        fm1_in.notes |= 1u << white(s); frame();
        knob(EN_K1, 3);
        check(acid_bgate(0, pat, s) == AG_NOTE && acid_bnote(0, pat, s) == a_note[0], "303: a step held + KNOB 1: its note (and on)");
        {
            int n0 = acid_bnote(0, pat, s);
            knob(EN_K1, 2);
            check(acid_bnote(0, pat, s) == n0 + 2, "303: KNOB 1 again: two semitones up");
        }
        knob(EN_K2, 1);
        check(acid_bgate(0, pat, s) == AG_TIE, "303: KNOB 2: NOTE -> TIE");
        knob(EN_K3, 1); knob(EN_K4, 1);
        check(acid_bacc(0, pat, s) && acid_bslide(0, pat, s), "303: KNOB 3 / 4: accent, slide on");
        ppm("acid-303-held");
        fm1_in.notes &= ~(1u << white(s)); frame();
        check(acid_bgate(0, pat, s) == AG_TIE, "303: let go after a knob: the step stays as the knobs set it");
        hold(B_ENV); key(white(s)); let(B_ENV); frame();
        check(!acid_bacc(0, pat, s), "303: ENV + key: accent off");
        hold(B_LFO); key(white(s)); let(B_LFO); frame();
        check(!acid_bslide(0, pat, s), "303: LFO + key: slide off");
    }
    {   /* the 303's sound knobs: CUTOFF first; EDIT: the next four */
        int c0 = acid_param_get(AT_303, 0, 0);
        knob(EN_K1, -10);
        check(acid_param_get(AT_303, 0, 0) < c0, "303: KNOB 1 (no step held): CUTOFF");
        tap(B_EDIT);
        check(a_pp[ACID_303A] == 1, "303: EDIT: the knobs' second page");
        tap(B_EDIT); tap(B_EDIT);
        check(a_pp[ACID_303A] == 0, "303: EDIT round: the first page again");
    }

    /* the 909: ALGORITHM back two parts; a black key picks a sound; white keys its steps */
    knob(EN_ALGO, -2);
    check(a_part == ACID_909, "ALGORITHM: the part (303 A -> 909)");
    {
        int pat = acid_pat(ACID_909), h, a, l0;
        key(black(1));
        check(a_voice[0] == 1, "909: black key 2: SD picked");
        h = acid_dhit(0, pat, 1, 3);
        key(white(3));
        check(acid_dhit(0, pat, 1, 3) == !h, "909: white key 4: SD's step 4 flipped");
        a = acid_dacc(0, pat, 5);
        hold(B_ENV); key(white(5)); let(B_ENV); frame();
        check(acid_dacc(0, pat, 5) == !a, "909: ENV + white key: the step's accent");
        l0 = acid_param_get(AT_909, 1, 0);
        knob(EN_K1, 4);
        check(acid_param_get(AT_909, 1, 0) > l0, "909: KNOB 1: SD's first parameter");
        tap(B_SCL);
        {
            int a0 = acid_param_get(AT_909, ACID_KIT, 0);
            knob(EN_K1, 5);
            check(acid_param_get(AT_909, ACID_KIT, 0) > a0, "909: SEL: the knobs on the kit (ACCENT)");
        }
        tap(B_SCL);
        hold(B_LFO); key(black(7)); let(B_LFO); frame();
        check(acid_vmuted(0, 7), "909: LFO + black key: CH muted");
        hold(B_LFO); key(black(7)); let(B_LFO); frame();
        check(!acid_vmuted(0, 7), "909: again: CH back");
        ppm("acid-909-step");
    }
    knob(EN_ALGO, 1);
    check(a_part == ACID_808, "ALGORITHM: 808");
    key(black(0)); key(white(0)); key(white(8));
    check(acid_dhit(1, acid_pat(ACID_808), 0, 0) && acid_dhit(1, acid_pat(ACID_808), 0, 8), "808: BD on steps 1 and 9");
    ppm("acid-808-step");

    /* PATTERN page (HOME tapped) */
    tap(B_HOME);
    check(a_page == AP_PAT, "HOME tapped: the PATTERN page");
    for (i = 0; i < 400 && acid_pos(ACID_808) != 4; i++) frame();   /* (mid-bar: the cue has to wait) */
    key(white(2));
    check(acid_cued(ACID_808) == 2, "PATTERN: white key 3: pattern 3 cued (playing: at the bar)");
    ppm("acid-pattern");
    for (i = 0; i < 400 && acid_cued(ACID_808) >= 0; i++) frame();
    check(acid_pat(ACID_808) == 2 && acid_pat(ACID_909) == 0, "the cue taken at the bar, the 808 only");
    hold(B_SCL); key(white(0)); let(B_SCL); frame();
    for (i = 0; i < 400 && acid_cued(ACID_808) >= 0; i++) frame();
    check(acid_pat(ACID_808) == 0 && acid_pat(ACID_303A) == 0, "SEL + white key 1: every part to pattern 1");
    hold(B_SAVE); key(white(5)); let(B_SAVE); frame();
    check(acid_dhit(1, 5, 0, 8) == acid_dhit(1, 0, 0, 8) && acid_bnote(0, 5, 0) == acid_bnote(0, 0, 0), "SAVE + white key 6: pattern 1 copied to 6");
    hold(B_REC); key(white(5)); let(B_REC); frame();
    check(!acid_dhit(1, 5, 0, 8), "REC + white key 6: pattern 6 cleared");
    key(black(2));
    check(acid_muted(ACID_303A), "PATTERN: black key 3: 303 A muted");
    key(black(2));
    check(!acid_muted(ACID_303A), "again: back");
    {
        int l = acid_len(ACID_808, 0);
        knob(EN_K1, -4);
        check(acid_len(ACID_808, 0) == l - 4, "PATTERN: KNOB 1: the part's length");
        knob(EN_K1, 4);
        knob(EN_K2, 10);
        check(acid_swing_get() > 20, "PATTERN: KNOB 2: swing");
    }
    tap(B_HOME);
    check(a_page == AP_STEP, "HOME again: the STEP page");

    /* MIXER */
    tap(B_GLO);
    key(white(2));
    check(a_page == AP_MIX && a_part == ACID_303A, "GLO: the MIXER; white key 3: 303 A");
    {
        int r0 = acid_param_get(AT_MIX, ACID_303A, AM_REV);
        knob(EN_K2, 20);
        check(acid_param_get(AT_MIX, ACID_303A, AM_REV) > r0, "MIXER: KNOB 2: 303 A's reverb send");
    }
    ppm("acid-mixer");
    tap(B_GLO);

    /* TB-3PO */
    tap(B_ARP);
    {
        uint32_t s0 = acid_seed(0);
        int d0 = acid_gen_get(0, AG_DENS);
        tap(B_OCTUP);
        check(acid_seed(0) != s0, "TB-3PO: OCT+: a new line (a new seed)");
        knob(EN_K1, -20);
        check(acid_gen_get(0, AG_DENS) < d0, "TB-3PO: KNOB 1: density");
        tap(B_OCTDN);
        tap(B_EDIT);
        knob(EN_K2, 1);
        check(a_gpage == 1 && acid_gen_get(0, AG_SCALE) == 1, "TB-3PO: EDIT, KNOB 2: the scale");
        ppm("acid-tb3po");
    }
    tap(B_ARP);

    /* KEYS: play the 303; stopped + REC: step entry */
    tap(B_SEQ);
    check(a_page == AP_KEYS, "SEQ: KEYS");
    tap(B_PLAY);
    check(!acid_playing(), "PLAY: stopped");
    tap(B_REC);
    {
        int pat = acid_pat(ACID_303A), n;
        key(0); key(3); key(7);
        n = 12 * (a_oct + 1) + 5;
        check(acid_bnote(0, pat, 0) == n && acid_bnote(0, pat, 1) == n + 3 && acid_bnote(0, pat, 2) == n + 7 &&
              acid_bgate(0, pat, 2) == AG_NOTE, "KEYS + REC, stopped: three keys written on steps 1..3");
        ppm("acid-keys");
    }
    tap(B_REC);
    tap(B_SEQ);

    /* FX held: MOSS's punch-in over the acid */
    tap(B_PLAY);
    hold(B_FX); fm1_in.notes |= 1u << white(0); frames(3);
    check(punch.req == 0 || punch.cur == 0, "FX held + key: the punch-in effect (not an acid step)");
    fm1_in.notes &= ~(1u << white(0)); let(B_FX); frames(3);

    /* random use: every draw stays on the screen (lcd_blit asserts), nothing stuck */
    {
        uint32_t seed = 12345, n;
        static const uint8_t BTNS[] = {B_PLAY, B_GLO, B_ARP, B_SEQ, B_REC, B_EDIT, B_SCL, B_OCTUP, B_OCTDN, B_ENV, B_LFO, B_SAVE};
        for (n = 0; n < 6000; n++) {
            uint32_t r = (seed = seed * 1664525u + 1013904223u) >> 8;
            switch (r % 7u) {
            case 0: fm1_in.notes ^= 1u << (r >> 3) % 27u; frame(); break;
            case 1: tap(BTNS[(r >> 3) % sizeof BTNS]); break;
            case 2: knob(EN_K1 + (r >> 3) % 4u, (int32_t)((r >> 6) % 9u) - 4); break;
            case 3: knob(EN_ALGO, (r >> 3) & 1u ? 1 : -1); break;
            case 4: if (!((r >> 3) % 8u)) tap(B_HOME); else frame(); break;
            case 5: fm1_in.buttons ^= BT((r >> 3) & 1u ? B_ENV : B_LFO); frame(); break;
            default: frame(); break;
            }
        }
        fm1_in.notes = 0; fm1_in.buttons = 0; frames(5);
        check(acid_on && !song.playing, "6000 random steps: still ACID, MOSS never started");
    }

    /* back to MOSS */
    ui.menu = 1; ui.menu_sel = MI_ACID; ui.force = 1; frame();
    tap(B_OCTUP);
    check(!acid_on && !acid_playing(), "menu > ACID MODE again: MOSS, the acid stopped");
    frames(3);
    ppm("acid-back-to-moss");
    transport_req = 1; frames(3);
    check(song.playing, "MOSS plays again");
    printf("acid ui: %s\n", fails ? "FAIL" : "PASS");
    return fails != 0;
}
