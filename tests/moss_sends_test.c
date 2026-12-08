/* SPDX-License-Identifier: GPL-3.0-only */
/* MOSS v1: each drum sound's own delay and reverb sends (drums.c drum_sdly / drum_srev).
 * 0 = KIT (the default: the kit's DLY / REV send, so a project from SLOOP sounds the same); 1 .. DRUM_SEND_MAX = the
 * sound's own send 0 .. 100 %, whatever the kit's send is: with the kit's DLY at 0 (SLOOP's default) one sound
 * alone can echo. Checked on a sampled kit and a synthesised kit. */
#define main hostsim_main
#include "hostsim.c"
#undef main
#include <assert.h>

#define KICK 36u                                    /* lane 0 */
#define RIM 37u                                     /* lane 7, the side stick */

/* the energy each bus gets from one hit of note on kit, over 1 s */
static void hit(uint32_t kit, uint32_t note, uint64_t *e_dry, uint64_t *e_rev, uint64_t *e_dly)
{
    uint32_t j, k;
    memset(&drums, 0, sizeof drums);
    drums.set = -2;
    TDRUM->p[P_E0] = (int16_t)kit;
    *e_dry = *e_rev = *e_dly = 0;
    drum_on(note, 110);
    for (j = 0; j < FS / CTL; j++) {
        int32_t l[CTL] = {0}, r[CTL] = {0}, rev[CTL] = {0}, dly[CTL] = {0};
        drums_render(l, r, rev, dly, CTL);
        for (k = 0; k < CTL; k++) {
            *e_dry += (uint64_t)(l[k] < 0 ? -l[k] : l[k]);
            *e_rev += (uint64_t)(rev[k] < 0 ? -rev[k] : rev[k]);
            *e_dly += (uint64_t)(dly[k] < 0 ? -dly[k] : dly[k]);
        }
    }
}

/* equal within 1 % (a synthesised kit's noise differs from hit to hit) */
static int near(uint64_t a, uint64_t b) { return a * 100u <= b * 101u && b * 100u <= a * 101u; }

static void shares(uint8_t dly, uint8_t rev)
{
    uint32_t l;
    for (l = 0; l < DRUM_LANES; l++)
        drum_sdly[l] = dly, drum_srev[l] = rev;
}

int main(void)
{
    static const uint32_t KITS[2] = {0u, 6u};       /* the sampled ACOUSTIC kit, a synthesised kit */
    uint32_t i;
    host_tracks_init();
    for (i = 0; i < DRUM_LANES; i++)
        assert(drum_sdly[i] == DRUM_SEND_KIT && drum_srev[i] == DRUM_SEND_KIT);   /* the default: as SLOOP */
    for (i = 0; i < 2u; i++) {
        uint32_t kit = KITS[i];
        uint64_t d0, r0, y0, d1, r1, y1, d2, r2, y2, d3, r3, y3, d4, r4, y4;

        song.g[G_DRDLY] = 0, song.g[G_DRREV] = 0;   /* the kit dry (SLOOP's DLY default) */
        shares(DRUM_SEND_KIT, DRUM_SEND_KIT);
        hit(kit, KICK, &d0, &r0, &y0);
        assert(d0 > 10000u && r0 == 0u && y0 == 0u);   /* KIT follows the kit: nothing */

        drum_sdly[lane_of_note(RIM)] = DRUM_SEND_MAX;  /* the rim's own delay, full: the bug, fixed */
        hit(kit, KICK, &d1, &r1, &y1);
        assert(y1 == 0u && near(d1, d0));           /* the kick: still no echo */
        hit(kit, RIM, &d2, &r2, &y2);
        assert(d2 > 1000u && y2 > 100u && r2 == 0u);  /* the rim alone echoes */

        song.g[G_DRDLY] = 127;                      /* the kit's send full: KIT sounds take it, own ones keep theirs */
        drum_sdly[lane_of_note(RIM)] = 1;           /* the rim at 0 %: dry, whatever the kit */
        hit(kit, KICK, &d3, &r3, &y3);
        assert(y3 > 100u);
        hit(kit, RIM, &d4, &r4, &y4);
        assert(y4 == 0u);

        shares(8, DRUM_SEND_KIT);                   /* 50 % own delay on every sound vs the kit full */
        { uint64_t d5, r5, y5;
          hit(kit, KICK, &d5, &r5, &y5);
          assert(near(d5, d3));                     /* the dry sound never changes */
          assert(y5 * 10u > y3 * 3u && y5 * 10u < y3 * 7u);
          printf("kit %u: rim own %llu, kick under kit-full %llu, kick at 50%% %llu\n", kit,
                 (unsigned long long)y2, (unsigned long long)y3, (unsigned long long)y5); }
        shares(DRUM_SEND_KIT, DRUM_SEND_KIT);
    }
    puts("moss sends: KIT as SLOOP, a sound's own send works with the kit's at 0, 0 % keeps it dry, 50 % about half PASS");
    return 0;
}
