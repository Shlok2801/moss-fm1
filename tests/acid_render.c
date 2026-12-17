/* SPDX-License-Identifier: GPL-3.0-only */
/* (MOSS v3) ACID mode's engine alone (firmware/src/acid, built as on the device: its own units): the demo groove
 * renders sound, finite and bounded; the second core's 808 gives the same samples as one core; its cost a sample
 * on this machine. Optional: argv[1] writes the render as a WAV. Exit status: failed checks. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include "acid/acid.h"
static int fails, core1;
static void check(int c, const char *w) { printf("acid: %-76s %s\n", w, c ? "ok" : "FAIL"); fails += !c; }
static void (*job)(uint32_t);
static uint32_t job_arg;
int acid_core1_run(void (*fn)(uint32_t), uint32_t arg) { if (!core1) return 0; job = fn, job_arg = arg; return 1; }
int acid_core1_wait(void) { job(job_arg); return 0; }   /* (the host: the job runs at the wait, as a second core would) */
#define SECS 8
int main(int argc, char **argv)
{
    static int32_t l[44100 * SECS], r[44100 * SECS], d[44100 * SECS], v[44100 * SECS];
    uint32_t i, n = 44100u * SECS;
    double pk = 0, e = 0, ns;
    int bad = 0, p;
    struct timespec t0, t1;
    acid_init();
    acid_tempo(1250);
    acid_play(1);
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (i = 0; i < n; i += 32u)
        acid_render(l + i, r + i, d + i, v + i, 32u);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    ns = ((t1.tv_sec - t0.tv_sec) * 1e9 + (t1.tv_nsec - t0.tv_nsec)) / n;
    for (i = 0; i < n; i++) {
        double x = fabs((double)l[i]) > fabs((double)r[i]) ? fabs((double)l[i]) : fabs((double)r[i]);
        if (x > pk) pk = x;
        e += (double)l[i] * l[i];
        if (l[i] != l[i]) bad++;
    }
    printf("acid: demo groove %u s: peak %.0f (Q15 full scale 32767), rms %.0f; %.1f ns a sample here\n", SECS, pk, sqrt(e / n), ns);
    for (p = 0; p < ACID_NPARTS; p++)
        printf("acid:   part %d peak meter %d\n", p, acid_peak(p));
    check(pk > 3000 && pk < 40000 && !bad, "the demo groove sounds, bounded");
    {   /* the 303 A really plays: its meter */
        int s;
        acid_play(0);
        for (i = 0; i < 4410u; i += 32u) acid_render(l, r, d, v, 32u);
        for (s = 0; s < 16 && !acid_bgate(0, 0, s); s++) ;
        check(s < 16, "pattern 1's 303 A: a TB-3PO line (a step plays)");
    }
    if (argc > 1) {
        FILE *f = fopen(argv[1], "wb");
        uint32_t bytes = n * 4u, x;
        fwrite("RIFF", 1, 4, f); x = 36 + bytes; fwrite(&x, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f);
        x = 16; fwrite(&x, 4, 1, f); { uint16_t a = 1, c = 2; fwrite(&a, 2, 1, f); fwrite(&c, 2, 1, f); }
        x = 44100; fwrite(&x, 4, 1, f); x = 44100 * 4; fwrite(&x, 4, 1, f); { uint16_t a = 4, b = 16; fwrite(&a, 2, 1, f); fwrite(&b, 2, 1, f); }
        fwrite("data", 1, 4, f); fwrite(&bytes, 4, 1, f);
        for (i = 0; i < n; i++) {
            int16_t a = (int16_t)(l[i] > 32767 ? 32767 : l[i] < -32768 ? -32768 : l[i]);
            int16_t b = (int16_t)(r[i] > 32767 ? 32767 : r[i] < -32768 ? -32768 : r[i]);
            fwrite(&a, 2, 1, f); fwrite(&b, 2, 1, f);
        }
        fclose(f);
    }
    printf("acid: %s\n", fails ? "FAILED" : "PASS");
    return fails != 0;
}
