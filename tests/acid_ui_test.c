/* SPDX-License-Identifier: GPL-3.0-only */
/* (MOSS v3) ACID mode on the real UI (tests/ui_pages_test.c's harness, MOSS_ACID 1, the ACID units linked):
 * the menu switches MOSS <-> ACID; PLAY plays the acid (sound out, MOSS's sequencer stopped); the PERFORM keys
 * (mutes at the bar, the drum sounds' mutes, new line, mutate, transpose, grooves at the bar, ACCENT / SLIDE /
 * DRIVE / DROP held); the knobs (filter always, ARP / GLO / EDIT held); FX held still punches in; then random
 * use: every draw on the screen.
 * Screens in DIR/acid-*.ppm.
 *   cc ... tests/acid_ui_test.c build/host/acid/*.o -lm (tests/run_tests.sh) */
#define MOSS_ACID 1
#define UI_PAGES_HARNESS_ONLY 1
#include "ui_pages_test.c"
#include "../firmware/src/ui_acid.c"
#include "../firmware/src/ui_midi.c"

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

    /* (MOSS) a knob turn also goes out as a relative CC on channel 16 (KNOB 1 = CC 20 .. PRESETS = CC 26) */
    usb.config = 1;
    {
        uint32_t w0 = mo_w, p;
        int found = 0;
        knob(EN_K2, 3);
        for (p = w0; p != mo_w; p++)
            if (midi_out_q[p % MQ] == (0x0Bu | 0xBFu << 8 | 21u << 16 | 3u << 24)) found = 1;
        check(found, "KNOB 2 right 3: CC 21 = 3 on channel 16");
        w0 = mo_w, found = 0;
        knob(EN_SELECT, -2);
        for (p = w0; p != mo_w; p++)
            if (midi_out_q[p % MQ] == (0x0Bu | 0xBFu << 8 | 24u << 16 | 126u << 24)) found = 1;
        check(found, "SELECT left 2: CC 24 = 126");
        mo_r = mo_w;
    }
    usb.config = 0;

    /* (MOSS) SAVE held + the top black key twice: CLEAR ALL steps, sounds kept */
    {
        static track_t was[NTRK], after[NTRK];
        int t, cleared = 1, changed = 0;
        for (t = 0; t < NTRK; t++)                   /* (something in every track's steps first) */
            memset(&trk[t].step[3], 0x5A, sizeof trk[t].step[3]);
        memcpy(was, trk, sizeof trk);
        hold(B_SAVE); frames(30);
        key(PUNCH_BLACK[10]);
        check(!memcmp(was[0].step, trk[0].step, sizeof trk[0].step), "SAVE + top black key once: armed only");
        key(PUNCH_BLACK[10]);
        let(B_SAVE); frames(2);
        memcpy(after, trk, sizeof trk);
        for (t = 0; t < NTRK; t++) {                 /* (cleared = clearing again in place changes nothing) */
            track_defaults_steps(&trk[t]);
            cleared &= !memcmp(after[t].step, trk[t].step, sizeof trk[t].step);
            changed |= memcmp(was[t].step, after[t].step, sizeof trk[t].step) != 0;
        }
        check(cleared && changed, "twice: every track's steps cleared");
        check(trk[0].engine == was[0].engine && !memcmp(was[1].p + P_E0, after[1].p + P_E0, 4), "the sounds kept");
        for (t = 0; t < NTRK; t++)                   /* (the rest of the test as before: its steps empty again) */
            track_defaults_steps(&trk[t]);
    }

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

    /* PLAY: groove 1 (CLASSIC) and 303 A's line; 303 B waits */
    check(acid_muted(ACID_303B) && !acid_muted(ACID_303A), "start: 303 A plays, 303 B muted (waiting)");
    tap(B_PLAY);
    check(acid_playing(), "PLAY: the acid plays");
    {
        double r = rms_blocks(1500);
        printf("ui:   (acid mix rms %.0f)\n", r);
        check(r > 1000.0, "the acid is heard through MOSS's master");
    }
    transport_req = 1; frames(2);
    check(!song.playing, "a MOSS start (MIDI START) in ACID mode: MOSS stays stopped");
    ppm("acid-perform");

    /* row 1: mutes at the bar */
    for (i = 0; i < 400 && acid_pos(ACID_909) != 4; i++) frame();
    key(white(3));
    check(acid_muted(ACID_303B) && a_qmute == 8u, "303 B's key: waits for the bar (white top)");
    ppm("acid-mute-waiting");
    for (i = 0; i < 400 && a_qmute; i++) frame();
    check(!acid_muted(ACID_303B), "at the bar: 303 B comes in");
    for (i = 0; i < 400 && acid_pos(ACID_909) != 4; i++) frame();
    key(white(0));
    for (i = 0; i < 400 && a_qmute; i++) frame();
    check(acid_muted(ACID_909), "909's key: muted at the bar");
    key(white(0));
    for (i = 0; i < 400 && a_qmute; i++) frame();
    check(!acid_muted(ACID_909), "again: back");

    /* black keys: the 909's sounds at once; SEL: the 808's */
    key(black(7));
    check(acid_vmuted(0, 7), "black key 8: the 909's CH muted at once");
    key(black(7));
    check(!acid_vmuted(0, 7), "again: back");
    hold(B_SCL); key(black(0)); let(B_SCL); frame();
    check(acid_vmuted(1, 0), "SEL held (the 808's page) + black key 1: the 808's BD");
    hold(B_SCL); key(black(0)); let(B_SCL); frame();

    /* rows 2 / 3: held, back on letting go */
    {
        int pat = acid_pat(ACID_303A), c0 = acid_param_get(AT_303, 0, 0), d0 = acid_param_get(AT_MIX, ACID_909, AM_DLY);
        fm1_in.notes |= 1u << white(4); frame();
        check(acid_vmuted(0, 0) && acid_vmuted(1, 0), "KICK OUT held: both kicks out");
        fm1_in.notes &= ~(1u << white(4)); frame();
        check(!acid_vmuted(0, 0) && !acid_vmuted(1, 0), "let go: back");
        key(black(7));                                 /* CH muted by hand first */
        fm1_in.notes |= 1u << white(6); frame();
        check(acid_vmuted(0, 8) && acid_vmuted(1, 10), "HATS OUT held: the hats out");
        fm1_in.notes &= ~(1u << white(6)); frame();
        check(acid_vmuted(0, 7) && !acid_vmuted(0, 8), "let go: OH back, CH stays as it was (muted by hand)");
        key(black(7));
        fm1_in.notes |= 1u << white(7); frame();
        check(acid_muted(ACID_303A) && acid_muted(ACID_303B), "303 OUT held: both 303s out");
        fm1_in.notes &= ~(1u << white(7)); frame();
        check(!acid_muted(ACID_303A) && !acid_muted(ACID_303B), "let go: back as they were");
        fm1_in.notes |= 1u << white(8); frame();
        check(acid_transpose(0, pat) == 12, "OCT UP held: +12");
        fm1_in.notes &= ~(1u << white(8)); frame();
        check(acid_transpose(0, pat) == 0, "let go: 0");
        fm1_in.notes |= 1u << white(9) | 1u << white(10); frame();
        check(acid_param_get(AT_303, 0, 0) > c0 && acid_param_get(AT_MIX, ACID_909, AM_DLY) == 110, "OPEN + ECHO held");
        ppm("acid-holds");
        fm1_in.notes &= ~(1u << white(9) | 1u << white(10)); frame();
        check(acid_param_get(AT_303, 0, 0) == c0 && acid_param_get(AT_MIX, ACID_909, AM_DLY) == d0, "let go: cutoff and sends back");
    }
    /* drum page: CLEAR (twice) the picked sound */
    hold(B_FX); frame();
    key(white(0));                                   /* the knobs (and CLEAR) on BD */
    {
        int pat = acid_pat(ACID_909), j, n = 0;
        key(white(14));
        check(acid_dhit(0, pat, 0, 0), "909 page, CLEAR once: armed only (AGAIN)");
        key(white(14));
        for (j = 0; j < 16; j++) n += acid_dhit(0, pat, 0, j);
        check(n == 0 && acid_dhit(0, pat, 7, 0) == acid_dhit(0, pat, 7, 0), "CLEAR again: BD's hits gone");
    }
    let(B_FX); frame();
    /* NEW / MUTATE: on the 303 pages */
    {
        uint32_t s0 = acid_seed(0);
        hold(B_ENV); key(white(1)); let(B_ENV); frame();
        check(acid_seed(0) != s0, "303 A page, key 2: a new line");
    }

    /* row 4: held */
    {
        int d0 = acid_param_get(AT_303, 0, P303_DRIVE);
        fm1_in.notes |= 1u << white(14); frame();
        check(acid_param_get(AT_303, 0, P303_DRIVE) == 100, "DRIVE held: the 303s driven");
        ppm("acid-drive-held");
        fm1_in.notes &= ~(1u << white(14)); frame();
        check(acid_param_get(AT_303, 0, P303_DRIVE) == d0, "let go: the drive as it was");
        fm1_in.notes |= 1u << white(15); frame();
        check(acid_muted(ACID_909) && acid_muted(ACID_808), "DROP held: the drums out");
        fm1_in.notes &= ~(1u << white(15)); frame();
        check(!acid_muted(ACID_909) && !acid_muted(ACID_808), "let go: back");
        fm1_in.notes |= 1u << white(12); frames(40); fm1_in.notes &= ~(1u << white(12)); frame();
        fm1_in.notes |= 1u << white(13); frames(40); fm1_in.notes &= ~(1u << white(13)); frame();
        check(a_down == 0, "ACCENT / SLIDE held and let go");
    }

    /* knobs: the 303's filter always; ARP / GLO / EDIT held */
    {
        int c0 = acid_param_get(AT_303, 0, 0), d0 = acid_gen_get(0, AG_DENS), l0 = acid_param_get(AT_MIX, ACID_808, AM_LEVEL);
        knob(EN_K1, -10);
        check(acid_param_get(AT_303, 0, 0) < c0, "KNOB 1: 303 A's CUTOFF");
        knob(EN_ALGO, 1);
        c0 = acid_param_get(AT_303, 1, 2);
        knob(EN_K3, 6);
        check(a_b == 1 && acid_param_get(AT_303, 1, 2) > c0, "ALGORITHM: 303 B; KNOB 3 its ENVMOD");
        knob(EN_ALGO, -1);
        hold(B_ARP); knob(EN_K1, -20); ppm("acid-arp-held"); let(B_ARP); frame();
        check(acid_gen_get(0, AG_DENS) < d0, "ARP held + KNOB 1: TB-3PO density");
        hold(B_GLO); knob(EN_K2, -8); let(B_GLO); frame();
        check(acid_param_get(AT_MIX, ACID_808, AM_LEVEL) < l0, "GLO held + KNOB 2: the 808's level");
        hold(B_EDIT); knob(EN_K3, 10); let(B_EDIT); frame();
        check(acid_param_get(AT_MIX, ACID_303A, AM_DLY) > 0, "EDIT held + KNOB 3: 303 A's delay send");
    }

    /* SEQ held: the step editor */
    hold(B_SEQ); frame();
    check(a_ed == ACID_303A, "SEQ held: the editor on 303 A");
    {
        int pat = acid_pat(ACID_303A), s;
        for (s = 0; s < 16 && acid_bgate(0, pat, s) != AG_REST; s++) ;
        check(s < 16, "303 A's line has a rest");
        key(white(s));
        check(acid_bgate(0, pat, s) == AG_NOTE, "303: a rest tapped: a note");
        fm1_in.notes |= 1u << white(s); frame();
        knob(EN_K1, 5); knob(EN_K2, 1); knob(EN_K3, 1); knob(EN_K4, 1);
        check(acid_bgate(0, pat, s) == AG_TIE && acid_bacc(0, pat, s) && acid_bslide(0, pat, s), "303: held + KNOB 2-4: tie, accent, slide");
        ppm("acid-edit-303");
        fm1_in.notes &= ~(1u << white(s)); frame();
        check(acid_bgate(0, pat, s) == AG_TIE, "303: let go after the knobs: kept");
        key(white(s));
        check(acid_bgate(0, pat, s) == AG_REST, "303: tapped again: a rest");
        hold(B_LFO); key(white(s)); let(B_LFO); frame();
        check(acid_bslide(0, pat, s) == 0, "303: LFO + key: slide off");
        knob(EN_K4, 1); knob(EN_K4, 1);
        check(acid_dir(ACID_303A, pat) == 2, "303: KNOB 4 two detents: direction ping-pong");
        knob(EN_K4, -1); knob(EN_K4, -1);
    }
    knob(EN_ALGO, -2);
    check(a_ed == ACID_909, "SEQ + ALGORITHM: the 909");
    {
        int pat = acid_pat(ACID_909), h, a;
        key(black(1));
        check(a_voice[0] == 1, "909: black key 2 picks SD");
        h = acid_dhit(0, pat, 1, 6);
        key(white(6));
        check(acid_dhit(0, pat, 1, 6) == !h, "909: white key 7 flips SD on step 7");
        a = acid_dacc(0, pat, 9);
        hold(B_ENV); key(white(9)); let(B_ENV); frame();
        check(acid_dacc(0, pat, 9) == !a, "909: ENV + key: accent");
        {
            uint32_t m = acid_keys_lit(), want = 0, j;
            for (j = 0; j < 16u; j++)
                if (acid_dhit(0, pat, 1, (int)j) && (int)j != acid_pos(ACID_909))
                    want |= 1u << white((int)j);
            check((m & want) == want && (m >> black(1) & 1u), "909 edit: SD's steps lit, its black key lit");
        }
        knob(EN_K1, -4);
        check(acid_len(ACID_909, pat) == 12, "KNOB 1: length 12");
        knob(EN_K1, 4);
        knob(EN_K3, 1);
        check(acid_rate(ACID_909, pat) == 1, "KNOB 3: the 909's rate 1/16T");
        knob(EN_K3, -1);
        ppm("acid-edit-909");
    }
    tap(B_HOME);
    let(B_SEQ); frames(3);
    check(a_editing() && a_lock == B_SEQ, "SEQ held + HOME: the editor locked open after SEQ is let go");
    ppm("acid-edit-locked");
    key(black(2));
    check(a_voice[0] == 2, "locked: the editor still takes the keys");
    tap(B_HOME);
    check(!a_editing(), "HOME again: unlocked, back to playing");
    hold(B_ARP); frame(); tap(B_HOME); let(B_ARP); frames(2);
    check(a_knobs() == AK_GEN, "ARP held + HOME: the TB-3PO knobs locked");
    tap(B_FX);
    check(a_lock == B_FX && a_page_part() == ACID_909, "locked, FX tapped: the lock moves to the 909's page");
    tap(B_SEQ);
    check(a_lock == B_SEQ && a_editing(), "SEQ tapped: on to the step editor, still locked");
    hold(B_ENV); key(white(0)); let(B_ENV); frame();
    check(a_lock == B_SEQ, "ENV + a key in the locked editor: an accent, the lock stays on SEQ");
    hold(B_ENV); key(white(0)); let(B_ENV); frame();   /* (the accent back) */
    tap(B_HOME);
    check(a_knobs() == AK_SOUND && a_lock == NB && !a_editing(), "HOME: unlocked");
    let(B_SEQ); frame();
    check(!a_editing(), "SEQ let go: back to playing");
    key(white(0));
    check(a_qmute == 1u, "(white key 1 is the 909's mute again)");
    for (i = 0; i < 400 && a_qmute; i++) frame();
    key(white(0));
    for (i = 0; i < 400 && a_qmute; i++) frame();

    /* the part pages: FX 909, SEL 808, ENV 303 A, LFO 303 B */
    hold(B_FX); frame();
    check(a_page_part() == ACID_909, "FX held: the 909's page");
    key(black(7));
    check(acid_vmuted(0, 7), "909 page: black key 8 mutes CH");
    key(white(1));
    check(a_pgsnd[0] == 1, "909 page: white key 2 puts the knobs on SD");
    {
        int ti = a_pidx(AT_909, 1, "Tune"), t0 = acid_param_get(AT_909, 1, ti);
        knob(EN_K1, 5);
        check(ti >= 0 && acid_param_get(AT_909, 1, ti) > t0, "909 page: KNOB 1 = SD's tune");
    }
    ppm("acid-page-909");
    key(white(12));
    check(!acid_vmuted(0, 7), "909 page: ALL ON");
    fm1_in.notes |= 1u << white(11); frame();
    check(!acid_vmuted(0, 1) && acid_vmuted(0, 0) && acid_vmuted(0, 7), "909 page, key 12 SOLO held: only SD");
    fm1_in.notes &= ~(1u << white(11)); frame();
    check(!acid_vmuted(0, 0) && !acid_vmuted(0, 7), "let go: all back");
    let(B_FX); frame();
    check(a_page_part() < 0, "FX let go: back");
    hold(B_LFO); frame();
    check(a_page_part() == ACID_303B, "LFO held: 303 B's page");
    {
        int c0 = acid_param_get(AT_303, 1, 0), wi = a_pidx(AT_303, 1, "Wave"), w0 = acid_param_get(AT_303, 1, wi);
        knob(EN_K1, 6);
        check(acid_param_get(AT_303, 1, 0) > c0, "303 B page: KNOB 1 = its cutoff (whatever 303 ALGORITHM picked)");
        key(white(3));
        check(acid_param_get(AT_303, 1, wi) == !w0, "303 B page: key 4 = WAVE");
        {
            int d0 = acid_param_get(AT_303, 1, P303_DRIVE), da = acid_param_get(AT_303, 0, P303_DRIVE);
            fm1_in.notes |= 1u << white(10) | 1u << white(15); frame();
            check(acid_param_get(AT_303, 1, P303_DRIVE) == 100 && acid_param_get(AT_303, 0, P303_DRIVE) == da &&
                  acid_muted(ACID_303B), "303 B page: DRIVE + CUT held: B only");
            ppm("acid-page-303b-holds");
            let(B_LFO); frame();
            fm1_in.notes &= ~(1u << white(10) | 1u << white(15)); frame();
            check(acid_param_get(AT_303, 1, P303_DRIVE) == d0 && !acid_muted(ACID_303B), "let go (after the page closed): back");
            hold(B_LFO); frame();
        }
        tap(B_OCTUP);
        check(a_pgset == 1, "OCT+: the other four knobs");
        ppm("acid-page-303b");
        tap(B_OCTUP);
    }
    let(B_LFO); frame();
    hold(B_ENV); frame(); tap(B_HOME); let(B_ENV); frames(2);
    check(a_page_part() == ACID_303A, "ENV held + HOME: 303 A's page locked");
    tap(B_HOME);
    check(a_page_part() < 0, "HOME: unlocked");

    /* REC held 2 s: clear (in the editor: that part; on the main screen: everything) */
    hold(B_SEQ); frame();
    knob(EN_ALGO, 3);
    hold(B_REC); frames(2);
    {
        uint32_t t0 = fm1_ms;
        while (fm1_ms - t0 < 2300u) frame();
    }
    let(B_REC); let(B_SEQ); frame();
    {
        int j, notes = 0, hits = 0;
        for (j = 0; j < 16; j++) notes += acid_bgate(1, acid_pat(ACID_303B), j) != AG_REST, hits += acid_dhit(0, acid_pat(ACID_909), 7, j);
        check(notes == 0 && hits > 0, "SEQ (303 B) + REC 2 s: 303 B cleared, the 909 kept");
    }
    hold(B_REC);
    {
        uint32_t t0 = fm1_ms;
        while (fm1_ms - t0 < 2300u) frame();
    }
    let(B_REC); frame();
    {
        int j, any = 0, q;
        for (q = 0; q < 2; q++)
            for (j = 0; j < 16; j++) any += acid_dhit(q, acid_pat(q), 7, j) + acid_dhit(q, acid_pat(q), 0, j);
        for (j = 0; j < 16; j++) any += acid_bgate(0, acid_pat(ACID_303A), j) != AG_REST;
        check(!any, "main screen + REC 2 s: everything cleared");
    }

    /* polymeter: the 909 on 12 steps, 303 A on 16: they drift apart */
    acid_len_set(ACID_909, acid_pat(ACID_909), 12);
    {
        int diverged = 0;
        for (i = 0; i < 600; i++) {
            frame();
            if (acid_pos(ACID_909) != acid_pos(ACID_303A) % 12) diverged = 1;
        }
        check(diverged && acid_playing(), "lengths 12 and 16 run each on its own (polymeter)");
    }
    acid_len_set(ACID_909, acid_pat(ACID_909), 16);

    /* a drum sound with its own length: the 909's CH on 3 steps inside the kit's 16 */
    hold(B_SEQ); frame();
    knob(EN_ALGO, -3);
    key(black(7));                                   /* CH */
    for (i = 0; i < 3; i++) knob(EN_K4, 1);
    check(acid_vlen(ACID_909, acid_pat(ACID_909), 7) == 3 && acid_len(ACID_909, acid_pat(ACID_909)) == 16,
          "909 edit, CH picked, KNOB 4 3 detents: CH's own length 3, the kit still 16");
    ppm("acid-edit-snd-len");
    let(B_SEQ); frame();
    {
        int ok = 1, seen = 0;
        for (i = 0; i < 300; i++) {
            int vp, kp;
            frame();
            vp = acid_vpos(ACID_909, 7), kp = acid_pos(ACID_909);
            if (vp < 0) continue;
            ok &= vp < 3;
            seen |= kp > 3;
        }
        check(ok && seen, "playing: CH loops its 3 steps while the kit goes round its 16");
    }
    acid_vlen_set(ACID_909, acid_pat(ACID_909), 7, 0);

    /* SAVE + top black key twice: every part empty */
    hold(B_SEQ); knob(EN_ALGO, -3); key(black(0)); key(white(0)); let(B_SEQ); frame();
    check(acid_dhit(0, acid_pat(ACID_909), 0, 0), "(a 909 kick written)");
    hold(B_SAVE); frame();
    key(black(10));
    check(acid_dhit(0, acid_pat(ACID_909), 0, 0), "ACID: SAVE + top black key once: armed only");
    key(black(10));
    let(B_SAVE); frame();
    check(!acid_dhit(0, acid_pat(ACID_909), 0, 0), "twice: all cleared");

    /* random use: every draw stays on the screen (lcd_blit asserts), nothing stuck */
    {
        uint32_t seed = 12345, n;
        static const uint8_t BTNS[] = {B_PLAY, B_SCL, B_OCTUP, B_OCTDN, B_ENV, B_LFO, B_SAVE, B_REC};
        for (n = 0; n < 6000; n++) {
            uint32_t r = (seed = seed * 1664525u + 1013904223u) >> 8;
            switch (r % 7u) {
            case 0: fm1_in.notes ^= 1u << (r >> 3) % 27u; frame(); break;
            case 1: tap(BTNS[(r >> 3) % sizeof BTNS]); break;
            case 2: knob(EN_K1 + (r >> 3) % 4u, (int32_t)((r >> 6) % 9u) - 4); break;
            case 3: knob(EN_ALGO, (r >> 3) & 1u ? 1 : -1); break;
            case 4: if (!((r >> 3) % 8u)) tap(B_HOME); else frame(); break;
            case 5: { static const uint8_t H[4] = {B_ARP, B_FX, B_SEQ, B_LFO}; fm1_in.buttons ^= BT(H[(r >> 3) & 3u]); frame(); break; }
            default: frame(); break;
            }
        }
        fm1_in.notes = 0; fm1_in.buttons = 0; frames(5);
        check(acid_on && !song.playing, "6000 random steps: still ACID, MOSS never started");
    }

    /* back to MOSS */
    ui.menu = 1; ui.menu_sel = MI_ACID; ui.force = 1; frame();
    knob(EN_K3, -1);
    check(!acid_on && !midi_on && !acid_playing(), "menu > MODE, left from ACID: MOSS, the acid stopped");
    frames(3);
    ppm("acid-back-to-moss");
    transport_req = 1; frames(3);
    check(song.playing, "MOSS plays again");
    /* MIDI mode: a controller; nothing sounds, MOSS's song untouched */
    transport_req = 2; frames(3);
    {
        static track_t trk_was[NTRK];
        static int16_t g_was[G_COUNT];
        uint32_t w0, p;
        int note = 0, cc = 0, btn = 0;
        memcpy(trk_was, trk, sizeof trk);
        memcpy(g_was, song.g, sizeof g_was);
        transport_req = 1; frames(3);
        ui.menu = 1; ui.menu_sel = MI_ACID; ui.force = 1; frame();
        knob(EN_K3, -1);                             /* (KNOB 3 is the SEQ section's third row) */
        check(midi_on && !acid_on && !ui.menu, "menu > SEQ > MODE, left from MOSS: MIDI mode");
        frames(3);
        check(!song.playing, "MIDI mode: MOSS stopped");
        usb.config = 1;
        w0 = mo_w;
        key(white(0));
        tap(B_OCTUP);
        key(0);
        knob(EN_K2, 5);
        tap(B_GLO);
        for (p = w0; p != mo_w; p++) {
            uint32_t q = midi_out_q[p % MQ];
            if (q == (0x09u | 0x90u << 8 | 53u << 16 | 100u << 24)) note |= 1;
            if (q == (0x09u | 0x90u << 8 | 65u << 16 | 100u << 24)) note |= 2;
            if (q == (0x0Bu | 0xBFu << 8 | 21u << 16 | 69u << 24)) cc = 1;
            if (q == (0x0Bu | 0xBFu << 8 | 35u << 16 | 127u << 24)) btn |= 1;
            if (q == (0x0Bu | 0xBFu << 8 | 35u << 16 | 0u << 24)) btn |= 2;
        }
        mo_r = mo_w;
        usb.config = 0;
        check(note == 3, "a key: note F3 on channel 1; OCT+ then: F4");
        check(cc, "KNOB 2 right 5 from the middle: CC 21 = 69 (absolute)");
        check(btn == 3, "GLO: CC 35 = 127 pressed, 0 let go");
        check(rms_blocks(300) < 50.0, "MIDI mode: silent");
        fm1_in.notes = 1u << white(3) | 1u << 6; frames(4); ppm("midi-mode"); fm1_in.notes = 0; frames(2);
        ui.menu = 1; ui.menu_sel = MI_ACID; ui.force = 1; frame();
        tap(B_OCTUP);
        check(!midi_on && !acid_on, "MODE again (OCT+): MOSS");
        {
            int same = 1, t, gi;
            for (t = 0; t < NTRK; t++)
                same &= !memcmp(trk_was[t].p, trk[t].p, sizeof trk[t].p) &&
                        !memcmp(trk_was[t].step, trk[t].step, sizeof trk[t].step) &&
                        !memcmp(trk_was[t].dstep, trk[t].dstep, sizeof trk[t].dstep);
            for (gi = 0; gi < G_COUNT; gi++)
                if (g_was[gi] != song.g[gi]) { printf("ui:   (g[%d] %d -> %d)\n", gi, g_was[gi], song.g[gi]); same = 0; }
            check(same, "MOSS's sounds, steps and song settings exactly as before MIDI mode");
        }
        midi_oct = 0;
    }
    printf("acid ui: %s\n", fails ? "FAIL" : "PASS");
    return fails != 0;
}
