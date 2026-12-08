/* SPDX-License-Identifier: GPL-3.0-only */
/* MOSS v1: each drum sound's own share of the kit's delay and reverb sends (drums.c drum_sdly / drum_srev).
 * The shares default to full, so a project from SLOOP sounds the same; a sound at 0 sends nothing, and a
 * sound at half sends about half. Checked on a synthesised kit and a sampled kit. */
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
        assert(drum_sdly[i] == DRUM_SEND_MAX && drum_srev[i] == DRUM_SEND_MAX);   /* the default: as SLOOP */
    song.g[G_DRDLY] = 127;
    song.g[G_DRREV] = 127;
    for (i = 0; i < 2u; i++) {
        uint32_t kit = KITS[i];
        uint64_t d0, r0, y0, d1, r1, y1, d2, r2, y2, d3, r3, y3;

        shares(DRUM_SEND_MAX, DRUM_SEND_MAX);       /* full: kick and rim both reach both buses */
        hit(kit, KICK, &d0, &r0, &y0);
        assert(d0 > 10000u && r0 > 1000u && y0 > 1000u);

        shares(0, DRUM_SEND_MAX);                   /* delay only on the rim */
        drum_sdly[lane_of_note(RIM)] = DRUM_SEND_MAX;
        hit(kit, KICK, &d1, &r1, &y1);
        assert(y1 == 0u);                           /* the kick: no echo */
        assert(near(d1, d0) && near(r1, r0));       /* its dry sound and reverb unchanged */
        hit(kit, RIM, &d2, &r2, &y2);
        assert(d2 > 1000u && y2 > 100u);            /* the rim: echoes */

        shares(7, 0);                               /* half the delay, no reverb, on every sound */
        hit(kit, KICK, &d3, &r3, &y3);
        assert(r3 == 0u);
        assert(near(d3, d0));                       /* the dry sound never changes */
        assert(y3 * 10u > y0 * 3u && y3 * 10u < y0 * 7u);   /* 7/15 of the send: between 30 and 70 % */
        printf("kit %u: kick dly full %llu, rim-only kick %llu / rim %llu, half %llu\n", kit,
               (unsigned long long)y0, (unsigned long long)y1, (unsigned long long)y2, (unsigned long long)y3);
    }
    shares(DRUM_SEND_MAX, DRUM_SEND_MAX);
    puts("moss sends: default as SLOOP, a sound at 0 sends nothing, the rest unchanged, a half share about half PASS");
    return 0;
}
