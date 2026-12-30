/* SPDX-License-Identifier: GPL-3.0-only */
/* (MOSS v3) ACID mode's engine: X0X's 909, 808, two 303s, its sequencer and TB-3PO, played into MOSS's mix (acid.h).
 * After X0X's app/engine.c (Charles Vestal, GPL-3.0-only): the sequencer drives the parts through a sink, sample
 * accurate (seq_until_event / seq_advance); the main loop reaches the ISR only through a command queue. What is
 * left out: the break, X0X's own delay / reverb / master (MOSS's fx.c buses, DUST, punch-ins, DJ filter and master
 * take the sends and the mix), motion lanes, song mode, MIDI and saving. The 808 renders on the second core when
 * there is one (X0X: core2_job), the 909 and the 303s on this one, mixed in one order: the same sums either way. */
#include "acid.h"
#include "drum909.h"
#include "drum808.h"
#include "bass303.h"
#include "sequencer.h"
#include "tb3po.h"
#include "fastmath.h"

#define BLK 32u                                   /* MOSS's block (CTL) */
#define OUT_GAIN 13000.0f                         /* float full scale -> MOSS's Q15 mix (tests/acid_test.c: the
                                                   * 909's kick as loud as MOSS's 909 kit's) */

static pattern_t pats[NPAT];
static seq_t seq;
static drum909_t d909;
static drum808_t d808;
static bass303_t b303[NBASS];

/* the sound's pots as the main loop last set them (the ISR's copy is in the engines) */
static uint8_t pot909[DR_KIT + 1][DR_MAX_PARAMS + 1];
static uint8_t pot808[D8_KIT + 1][16];
static uint8_t pot303[NBASS][BASS303_NPARAMS];
static uint8_t potmix[ACID_NPARTS][AM_N];
static float mix_g[ACID_NPARTS][4];               /* the ISR's: L, R, rev, dly gains a part, gliding */
static float mix_t[ACID_NPARTS][4];               /* their targets */

/* ---------------------------------------------------------------- command queue (main loop -> ISR) --- */
enum { C_P909, C_P808, C_P303, C_MIX, C_DRUM, C_BON, C_BOFF, C_GEN };
#define CQ 64u
static volatile uint32_t cq[CQ];
static volatile uint32_t cq_w, cq_r;
static void cq_put(uint32_t c, uint32_t a, uint32_t b, uint32_t v)
{
    uint32_t w = cq_w;
    if (w - cq_r >= CQ)
        return;                                   /* full: dropped (a knob's next detent sends it again) */
    cq[w % CQ] = c | a << 4 | b << 12 | v << 20;
    cq_w = w + 1u;
}
static void mix_target(int p)
{
    float l, r, lv = (float)potmix[p][AM_LEVEL] / 127.0f;
    lv *= lv;                                     /* (a level pot: the square, ~dB-like) */
    x0x_pan_gains(potmix[p][AM_PAN], &l, &r);
    mix_t[p][0] = lv * l;
    mix_t[p][1] = lv * r;
    mix_t[p][2] = lv * (float)potmix[p][AM_REV] / 127.0f;
    mix_t[p][3] = lv * (float)potmix[p][AM_DLY] / 127.0f;
}
static void cq_run(void)
{
    while (cq_r != cq_w) {
        uint32_t x = cq[cq_r % CQ], c = x & 15u, a = (x >> 4) & 255u, b = (x >> 12) & 255u, v = x >> 20;
        cq_r++;
        switch (c) {
        case C_P909: drum909_set(&d909, (int)a, (int)b, (int)v); break;
        case C_P808: drum808_set(&d808, (int)a, (int)b, (int)v); break;
        case C_P303: bass303_set(&b303[a & 1u], (int)b, (int)v); break;
        case C_MIX: mix_target((int)(a % ACID_NPARTS)); break;
        case C_DRUM:
            if (a == 0u)
                drum909_trigger(&d909, (int)b, v ? 1.0f : 88.0f / 127.0f);
            else
                drum808_trigger(&d808, (int)b, v ? 1.0f : D8_VEL_NORMAL);
            break;
        case C_BON: bass303_note_on(&b303[a & 1u], (int)b, (int)(v & 1u), (int)(v >> 1 & 1u)); break;
        case C_BOFF: bass303_note_off(&b303[a & 1u]); break;
        default: break;
        }
    }
}

/* ---------------------------------------------------------------- sequencer sink (ISR) --- */
static volatile uint8_t hit_v[NKIT][NDRUM];       /* each drum track's last hit, 255 = accented (the UI decays it) */
static volatile uint8_t hold_dacc;               /* (MOSS) a drum page's ACCENT held: that kit's hits accented */
static int s_drum(void *x, int kit, int v, float vel)
{
    (void)x;
    if ((hold_dacc >> (kit & 1)) & 1u)
        vel = 1.0f;
    if ((unsigned)kit < NKIT && (unsigned)v < NDRUM)
        hit_v[kit][v] = (uint8_t)(vel >= 0.999f ? 255 : (int)(vel * 255.0f));
    if (kit == 0)
        drum909_trigger(&d909, v, vel);
    else                                          /* the 808's unaccented hit sits at D8_VEL_NORMAL (X0X) */
        drum808_trigger(&d808, v, vel >= 0.999f ? 1.0f : vel * (D8_VEL_NORMAL / (88.0f / 127.0f)));
    return 1;
}
static volatile uint8_t hold_acc, hold_slide;    /* (MOSS) PERFORM's ACCENT / SLIDE keys held: every note so */
static void s_bon(void *x, int p, int note, int acc, int sl)
{
    (void)x;
    bass303_note_on(&b303[p & 1], note, acc || (hold_acc >> (p & 1) & 1u), sl || (hold_slide >> (p & 1) & 1u));
}
static void s_boff(void *x, int p)
{
    (void)x;
    bass303_note_off(&b303[p & 1]);
}
static void s_brk(void *x, int s16, int bar, float spb, int en) { (void)x, (void)s16, (void)bar, (void)spb, (void)en; }
static const seq_sink_t SINK = {s_drum, s_bon, s_boff, s_brk, 0, 0, 0, 0};

/* ---------------------------------------------------------------- render (ISR) --- */
static float dry_l[BLK], dry_r[BLK], rv[BLK], dl[BLK], b0[BLK], b1[BLK];
static float t0[BLK], t1[BLK], t2[BLK], tr[BLK];   /* the 808's (the second core's) */
static volatile uint8_t peak[ACID_NPARTS];
static uint8_t d808_on;
static void core1_808(uint32_t n)
{
    uint32_t i;
    d808_on = (uint8_t)drum808_active(&d808);
    if (d808_on) {
        for (i = 0; i < n; i++)
            t0[i] = t1[i] = t2[i] = tr[i] = 0.0f;
        drum808_render_st(&d808, t0, tr, t1, t2, (int)n);
    } else
        drum808_pan_settle(&d808);
}
static void add_part(int p, const float *sl, const float *sr, const float *srev, const float *sdly, uint32_t n)
{
    uint32_t i, k;
    float g[4], d[4], pk = 0.0f;
    for (k = 0; k < 4u; k++) {                    /* a glide over the block toward the targets (~3 ms) */
        float e = (mix_t[p][k] - mix_g[p][k]) * 0.07f;
        if (fm_fabsf(mix_t[p][k] - mix_g[p][k]) < 1e-5f)
            e = mix_t[p][k] - mix_g[p][k];
        g[k] = mix_g[p][k];
        d[k] = e / (float)n;
        mix_g[p][k] += e;
    }
    for (i = 0; i < n; i++) {
        float a = sl[i], b = sr[i];
        dry_l[i] += a * g[0];
        dry_r[i] += b * g[1];
        rv[i] += (srev ? srev[i] : (a + b) * 0.5f) * g[2];
        dl[i] += (sdly ? sdly[i] : (a + b) * 0.5f) * g[3];
        if (fm_fabsf(a) > pk)
            pk = fm_fabsf(a);
        for (k = 0; k < 4u; k++)
            g[k] += d[k];
    }
    k = (uint32_t)(pk * g[0] * 255.0f);
    if (k > peak[p])
        peak[p] = (uint8_t)(k > 255u ? 255u : k);
}
static void render_sub(uint32_t n)
{
    uint32_t i;
    int on2 = acid_core1_run(core1_808, n);
    for (i = 0; i < n; i++)
        dry_l[i] = dry_r[i] = rv[i] = dl[i] = b0[i] = b1[i] = 0.0f;
    if (drum909_active(&d909)) {
        static float l[BLK], r[BLK], vr[BLK], vd[BLK];
        for (i = 0; i < n; i++)
            l[i] = r[i] = vr[i] = vd[i] = 0.0f;
        drum909_render_st(&d909, l, r, vr, vd, (int)n);
        add_part(ACID_909, l, r, 0, 0, n);        /* the part's sends: the whole kit (X0X's kit send) */
        {
            float gr = mix_g[ACID_909][0] > 0.0f ? 1.0f : 0.0f;   /* the voices' own sends (their REV / DLY pots) */
            for (i = 0; i < n; i++)
                rv[i] += vr[i] * gr, dl[i] += vd[i] * gr;
        }
    } else
        drum909_pan_settle(&d909);
    bass303_render(&b303[0], b0, (int)n);
    bass303_render(&b303[1], b1, (int)n);
    if (!on2 || acid_core1_wait())
        core1_808(n);                             /* one core (or the second did not finish): here */
    if (d808_on) {
        add_part(ACID_808, t0, tr, 0, 0, n);
        for (i = 0; i < n; i++)
            rv[i] += t1[i] * (mix_g[ACID_808][0] > 0.0f), dl[i] += t2[i] * (mix_g[ACID_808][0] > 0.0f);
    }
    if (!b303[0].idle)
        add_part(ACID_303A, b0, b0, 0, 0, n);
    if (!b303[1].idle)
        add_part(ACID_303B, b1, b1, 0, 0, n);
}
static int32_t q15(float x)
{
    x *= OUT_GAIN;
    return x > 2.0e9f ? 2000000000 : x < -2.0e9f ? -2000000000 : (int32_t)x;
}
void acid_render(int32_t *l, int32_t *r, int32_t *dly, int32_t *rev, uint32_t n)
{
    uint32_t done = 0, i;
    if (n > BLK)
        n = BLK;
    cq_run();
    while (done < n) {
        uint32_t k = seq_until_event(&seq, n - done);
        if (k > n - done)
            k = n - done;
        render_sub(k);
        for (i = 0; i < k; i++) {
            l[done + i] += q15(dry_l[i]);
            r[done + i] += q15(dry_r[i]);
            rev[done + i] += q15(rv[i]);
            dly[done + i] += q15(dl[i]);
        }
        seq_advance(&seq, k, &SINK);
        done += k;
    }
}

/* ---------------------------------------------------------------- set up --- */
/* (MOSS) the grooves: the drum parts of patterns 1..8, played as they are (no step editing in ACID mode). Rows:
 * kit (0 909, 1 808), sound (or -1: the kit's accent row), 16 steps 'x' */
typedef struct { int8_t kit, v; char s[17]; } grow_t;
static const char *const GROOVE_NAME[ACID_NGROOVES] = {"CLASSIC", "MINIMAL", "HATS", "ELECTRO", "CHICAGO", "BROKEN",
                                                       "BREAK", "ROLLING"};
static const grow_t G0[] = {{0, DR_BD, "x...x...x...x..."}, {0, DR_CP, "....x.......x..."}, {0, DR_CH, "x...x...x...x..."},
                            {0, DR_OH, "..x...x...x...x."}, {0, -1, "x...x...x...x..."}, {-1, 0, ""}};
static const grow_t G1[] = {{0, DR_BD, "x...x...x...x..."}, {0, DR_OH, "..x...x...x...x."}, {0, DR_RS, "...x.....x....x."},
                            {0, -1, "x.......x......."}, {-1, 0, ""}};
static const grow_t G2[] = {{0, DR_BD, "x...x...x...x..."}, {0, DR_CH, "xxxxxxxxxxxxxxxx"}, {0, DR_CP, "....x.......x..."},
                            {0, -1, "..x...x...x...x."}, {-1, 0, ""}};
static const grow_t G3[] = {{1, D8_BD, "x.....x...x....."}, {1, D8_CP, "....x.......x..."}, {1, D8_CH, "x.x.x.x.x.x.x.x."},
                            {1, D8_CB, ".......x......x."}, {1, -1, "x...........x..."}, {-1, 0, ""}};
static const grow_t G4[] = {{0, DR_BD, "x...x...x...x..."}, {0, DR_CH, "x.x.x.x.x.x.x.x."}, {1, D8_CB, "..x..x....x..x.."},
                            {1, D8_CP, "....x.......x..."}, {0, -1, "x...x...x...x..."}, {-1, 0, ""}};
static const grow_t G5[] = {{0, DR_BD, "x..x......x....."}, {0, DR_SD, "....x.......x..."}, {0, DR_CH, "xxxxxxxxxxxxxxxx"},
                            {0, DR_OH, "......x........."}, {0, -1, "x...x...x...x..."}, {-1, 0, ""}};
static const grow_t G6[] = {{0, DR_CH, "x.x.x.x.x.x.x.x."}, {0, DR_CP, "....x.......x..."}, {0, DR_RD, "x...x...x...x..."},
                            {-1, 0, ""}};
static const grow_t G7[] = {{0, DR_BD, "x...x...x...x..."}, {0, DR_LT, "......x.......x."}, {0, DR_MT, "...x.......x...."},
                            {0, DR_OH, "..x...x...x...x."}, {0, DR_RD, "x.x.x.x.x.x.x.x."}, {0, -1, "x...x...x...x..."},
                            {-1, 0, ""}};
static const grow_t *const GROOVES[ACID_NGROOVES] = {G0, G1, G2, G3, G4, G5, G6, G7};
const char *acid_groove_name(int g) { return GROOVE_NAME[(unsigned)g % ACID_NGROOVES]; }

static void demo_pattern(void)
{
    /* the grooves in patterns 1..8 (drums); pattern 1's 303s: two TB-3PO lines (seeds fixed), B an octave up and
     * sparser */
    int g, s, k;
    for (g = 0; g < ACID_NGROOVES; g++) {
        pattern_t *p = &pats[g];
        const grow_t *r;
        for (k = 0; k < NKIT; k++) {                /* (pattern_init's rate kept) */
            int v, w;
            for (w = 0; w < NSW; w++) {
                for (v = 0; v < NDRUM; v++)
                    p->drum[k].hit[v][w] = 0;
                p->drum[k].accent[w] = 0;
            }
            p->drum[k].len = 16;
        }
        for (r = GROOVES[g]; r->kit >= 0; r++)
            for (s = 0; s < 16; s++)
                if (r->s[s] == 'x')
                    sm_set(r->v < 0 ? p->drum[r->kit].accent : p->drum[r->kit].hit[r->v], s);
        p->swing = 20;
    }
    pats[0].bass[0].gen.seed = 0xB5CDu;
    tb3po_generate(&pats[0].bass[0]);
    pats[0].bass[1].gen.seed = 0x51D3u;
    pats[0].bass[1].gen.base_oct = (uint8_t)(pats[0].bass[1].gen.base_oct + 1u);
    pats[0].bass[1].gen.density = 45;
    tb3po_generate(&pats[0].bass[1]);
}
void acid_hold_b(int b, int what, int on)          /* one 303 (b 0 / 1); hold_acc / hold_slide: a bit each */
{
    volatile uint8_t *h = what == AH_ACC ? &hold_acc : &hold_slide;
    uint8_t bit = (uint8_t)(1u << (b & 1));
    *h = (uint8_t)(on ? *h | bit : *h & ~bit);
}
void acid_hold_kit(int kit, int on)
{
    uint8_t bit = (uint8_t)(1u << (kit & 1));
    hold_dacc = (uint8_t)(on ? hold_dacc | bit : hold_dacc & ~bit);
}
void acid_hold(int what, int on)                  /* both 303s */
{
    acid_hold_b(0, what, on);
    acid_hold_b(1, what, on);
}
void acid_init(void)
{
    int i, v, k;
    for (i = 0; i < NPAT; i++)
        pattern_init(&pats[i], tb3po_new_seed(0x9E3779B1u * (uint32_t)(i + 1)), tb3po_new_seed(0x85EBCA6Bu * (uint32_t)(i + 1)));
    demo_pattern();
    seq_init(&seq, pats);
    seq.send_clock = 0;
    seq.send_notes = 0;
    seq.mute = 1u << MUTE_BRK;                    /* (no break in MOSS's ACID) */
    drum909_init(&d909);
    drum808_init(&d808);
    for (k = 0; k < NBASS; k++)
        bass303_init(&b303[k]);
    for (v = 0; v <= DR_KIT; v++)
        for (i = 0; i < drum909_nparams(v) && i <= DR_MAX_PARAMS; i++)
            pot909[v][i] = (uint8_t)drum909_get(&d909, v, i);
    for (v = 0; v <= D8_KIT; v++)
        for (i = 0; i < drum808_nparams(v) && i < 16; i++)
            pot808[v][i] = (uint8_t)drum808_get(&d808, v, i);
    for (k = 0; k < NBASS; k++)
        for (i = 0; i < BASS303_NPARAMS; i++)
            pot303[k][i] = (uint8_t)bass303_get(&b303[k], i);
    for (k = 0; k < ACID_NPARTS; k++) {
        potmix[k][AM_LEVEL] = k == ACID_303B ? 96 : 110;
        potmix[k][AM_PAN] = 64;
        potmix[k][AM_REV] = 0;
        potmix[k][AM_DLY] = k == ACID_303A ? 24 : 0;
        mix_target(k);
        for (i = 0; i < 4; i++)
            mix_g[k][i] = mix_t[k][i];
    }
    acid_mute(ACID_303B, 1);                      /* (MOSS) 303 B waits: a mute key brings it in */
}

/* ---------------------------------------------------------------- transport and patterns --- */
void acid_play(int on)
{
    if (on)
        seq_start(&seq);
    else
        seq_stop(&seq);
}
int acid_playing(void)                            /* (a start / stop asked for counts: the render takes it at its next
                                                   * block, which in MOSS mode never comes until ACID again) */
{
    return seq.req_stop ? 0 : seq.req_start ? 1 : seq.playing;
}
void acid_tempo(uint32_t bpm_x10)
{
    float b = (float)bpm_x10 / 10.0f;
    seq.bpm = b < 40.0f ? 40.0f : b > 250.0f ? 250.0f : b;
}
void acid_swing(int pct)
{
    int i;
    for (i = 0; i < NPAT; i++)
        pats[i].swing = (uint8_t)(pct < 0 ? 0 : pct > 100 ? 100 : pct);
}
int acid_swing_get(void) { return pats[seq.ppat[TRK_DRUM]].swing; }
int acid_pos(int part) { return seq.playing && (unsigned)part < ACID_NPARTS ? seq.t[part].pos : -1; }
/* (MOSS) a drum sound's own length (0: the kit's) and the step it plays */
int acid_vlen(int kit, int pat, int v)
{
    return (unsigned)pat < NPAT && (unsigned)kit < NKIT && (unsigned)v < NDRUM ? pats[pat].drum[kit].vlen[v] : 0;
}
void acid_vlen_set(int kit, int pat, int v, int len)
{
    if ((unsigned)pat < NPAT && (unsigned)kit < NKIT && (unsigned)v < NDRUM)
        pats[pat].drum[kit].vlen[v] = (uint8_t)(len < 0 ? 0 : len > NSTEPS ? NSTEPS : len);
}
int acid_vpos(int kit, int v)
{
    int l = acid_vlen(kit, seq.ppat[kit], v);
    if (!seq.playing || (unsigned)kit >= NKIT)
        return -1;
    return l ? (int)(seq.t[kit].steps % (uint32_t)l) : seq.t[kit].pos;
}
int acid_pat(int part) { return (unsigned)part < ACID_NPARTS ? seq.ppat[part] : 0; }
int acid_cued(int part) { return (unsigned)part < ACID_NPARTS ? seq_cue_of(&seq, part) : -1; }
void acid_cue(int part, int pat)
{
    int t;
    if ((unsigned)pat >= NPAT)
        return;
    if (!seq.playing) {                           /* stopped: the pattern changes now */
        for (t = 0; t < NTRACKS; t++)
            if (part < 0 || t == part)
                seq.ppat[t] = (uint8_t)pat;
        return;
    }
    if (part < 0)
        seq_cue(&seq, pat);
    else
        seq_cue_part(&seq, part, pat);
}
void acid_clear(int part, int pat)
{
    pattern_t *p;
    int v, s;
    if ((unsigned)pat >= NPAT)
        return;
    p = &pats[pat];
    if (part < 0) {
        uint8_t sw = p->swing;
        pattern_init(p, tb3po_new_seed((uint32_t)pat * 7919u + 1u), tb3po_new_seed((uint32_t)pat * 104729u + 3u));
        p->swing = sw;
        return;
    }
    if (part < NKIT) {
        for (v = 0; v < NDRUM; v++)
            for (s = 0; s < NSW; s++)
                p->drum[part].hit[v][s] = 0;
        for (s = 0; s < NSW; s++)
            p->drum[part].accent[s] = 0;
        for (v = 0; v < NDRUM; v++)
            p->drum[part].vlen[v] = 0;
    } else if (part < NKIT + NBASS) {
        bpart_t *b = &p->bass[part - NKIT];
        for (s = 0; s < NSTEPS; s++)
            b->step[s].flags = G_REST;
    }
}
void acid_copy(int from, int to)
{
    if ((unsigned)from < NPAT && (unsigned)to < NPAT && from != to)
        pats[to] = pats[from];
}
/* (MOSS) each part's step length (16ths, 16th triplets, 32nds, 8th triplets) and the 303s' direction */
static uint8_t *part_field(int part, int pat, int dir)
{
    if ((unsigned)pat >= NPAT || part < 0)
        return 0;
    if (part < NKIT)
        return dir ? 0 : &pats[pat].drum[part].rate;
    if (part < NKIT + NBASS)
        return dir ? &pats[pat].bass[part - NKIT].dir : &pats[pat].bass[part - NKIT].rate;
    return 0;
}
int acid_rate(int part, int pat) { uint8_t *f = part_field(part, pat, 0); return f ? *f & 3 : 0; }
void acid_rate_set(int part, int pat, int r) { uint8_t *f = part_field(part, pat, 0); if (f) *f = (uint8_t)(r & 3); }
int acid_dir(int part, int pat) { uint8_t *f = part_field(part, pat, 1); return f ? *f & 3 : 0; }
void acid_dir_set(int part, int pat, int d) { uint8_t *f = part_field(part, pat, 1); if (f) *f = (uint8_t)(d & 3); }
int acid_len(int part, int pat)
{
    if ((unsigned)pat >= NPAT)
        return 16;
    return part < NKIT ? pats[pat].drum[part].len : part < NKIT + NBASS ? pats[pat].bass[part - NKIT].len : 16;
}
void acid_len_set(int part, int pat, int len)
{
    uint8_t l = (uint8_t)(len < 1 ? 1 : len > NSTEPS ? NSTEPS : len);
    if ((unsigned)pat >= NPAT)
        return;
    if (part >= 0 && part < NKIT)
        pats[pat].drum[part].len = l;
    else if (part >= NKIT && part < NKIT + NBASS)
        pats[pat].bass[part - NKIT].len = l;
}

/* ---------------------------------------------------------------- steps --- */
static dpart_t *dp(int kit, int pat) { return &pats[(unsigned)pat % NPAT].drum[kit & 1]; }
static bpart_t *bp(int b, int pat) { return &pats[(unsigned)pat % NPAT].bass[b & 1]; }
int acid_dhit(int kit, int pat, int voice, int step)
{
    return (unsigned)voice < NDRUM && (unsigned)step < NSTEPS ? sm_get(dp(kit, pat)->hit[voice], step) : 0;
}
void acid_dflip(int kit, int pat, int voice, int step)
{
    if ((unsigned)voice < NDRUM && (unsigned)step < NSTEPS)
        sm_flip(dp(kit, pat)->hit[voice], step);
}
int acid_dacc(int kit, int pat, int step) { return (unsigned)step < NSTEPS ? sm_get(dp(kit, pat)->accent, step) : 0; }
void acid_daccflip(int kit, int pat, int step)
{
    if ((unsigned)step < NSTEPS)
        sm_flip(dp(kit, pat)->accent, step);
}
const char *acid_dname(int kit, int voice)
{
    static const char *const N9[NDRUM] = {"BD", "SD", "LT", "MT", "HT", "RS", "CP", "CH", "OH", "CR", "RD"};
    static const char *const N8[NDRUM] = {"BD", "SD", "LT", "MT", "HT", "RS", "CP", "CB", "CY", "OH", "CH"};
    return (unsigned)voice < NDRUM ? (kit ? N8 : N9)[voice] : "KIT";
}
int acid_bnote(int b, int pat, int step) { return (unsigned)step < NSTEPS ? bp(b, pat)->step[step].note : 0; }
int acid_bgate(int b, int pat, int step) { return (unsigned)step < NSTEPS ? bstep_gate(&bp(b, pat)->step[step]) : 0; }
int acid_bacc(int b, int pat, int step) { return (unsigned)step < NSTEPS && (bp(b, pat)->step[step].flags & BS_ACCENT); }
int acid_bslide(int b, int pat, int step) { return (unsigned)step < NSTEPS && (bp(b, pat)->step[step].flags & BS_SLIDE); }
void acid_bset(int b, int pat, int step, int note, int gate, int acc, int slide)
{
    bstep_t *s;
    if ((unsigned)step >= NSTEPS)
        return;
    s = &bp(b, pat)->step[step];
    s->note = (uint8_t)(note < 0 ? 0 : note > 127 ? 127 : note);
    s->flags = (uint8_t)((gate & BS_GATE_MASK) | (acc ? BS_ACCENT : 0) | (slide ? BS_SLIDE : 0));   /* one byte: the
                                                   * ISR sees the old or the new flags, never half */
}
int acid_transpose(int b, int pat) { return (int)bp(b, pat)->transpose - 24; }
void acid_transpose_set(int b, int pat, int st)
{
    bp(b, pat)->transpose = (uint8_t)((st < -24 ? -24 : st > 24 ? 24 : st) + 24);
}

/* ---------------------------------------------------------------- TB-3PO --- */
static uint32_t mut_rng[NBASS];
static uint32_t gen_entropy = 0x6D2B79F5u;
void acid_gen(int b)
{
    bpart_t *x = bp(b, seq.ppat[TRK_BASS0 + (b & 1)]);
    gen_entropy = gen_entropy * 1664525u + 1013904223u + (uint32_t)seq.t[0].to_next;
    x->gen.seed = tb3po_new_seed(gen_entropy);
    tb3po_generate(x);
    mut_rng[b & 1] = 0;
}
void acid_regen(int b) { tb3po_generate(bp(b, seq.ppat[TRK_BASS0 + (b & 1)])); }   /* the same seed, the knobs' new
                                                   * values: TB-3PO's knobs heard as they turn */
void acid_mutate(int b) { tb3po_mutate(bp(b, seq.ppat[TRK_BASS0 + (b & 1)]), &mut_rng[b & 1]); }
int acid_gen_get(int b, int k)
{
    const tb3po_cfg_t *g = &bp(b, seq.ppat[TRK_BASS0 + (b & 1)])->gen;
    switch (k) {
    case AG_DENS: return g->density;
    case AG_ACC: return g->accent;
    case AG_SLIDE: return g->slide;
    case AG_OCTS: return g->oct_range;
    case AG_ROOT: return g->root;
    case AG_SCALE: return g->scale;
    case AG_BASEOCT: return g->base_oct;
    case AG_MUTBARS: return g->mutate_bars;
    default: return 0;
    }
}
void acid_gen_set(int b, int k, int v)
{
    tb3po_cfg_t *g = &bp(b, seq.ppat[TRK_BASS0 + (b & 1)])->gen;
#define CL(lo, hi) (uint8_t)(v < (lo) ? (lo) : v > (hi) ? (hi) : v)
    switch (k) {
    case AG_DENS: g->density = CL(0, 100); break;
    case AG_ACC: g->accent = CL(0, 100); break;
    case AG_SLIDE: g->slide = CL(0, 100); break;
    case AG_OCTS: g->oct_range = CL(1, 3); break;
    case AG_ROOT: g->root = CL(0, 11); break;
    case AG_SCALE: g->scale = CL(0, TB3PO_NSCALES - 1); break;
    case AG_BASEOCT: g->base_oct = CL(0, 5); break;
    case AG_MUTBARS: g->mutate_bars = CL(0, 16); break;
    default: break;
    }
#undef CL
}
const char *acid_scale_name(int s) { return TB3PO_SCALE_NAMES[(unsigned)s % TB3PO_NSCALES]; }
int acid_nscales(void) { return TB3PO_NSCALES; }
uint32_t acid_seed(int b) { return bp(b, seq.ppat[TRK_BASS0 + (b & 1)])->gen.seed; }

/* ---------------------------------------------------------------- sound --- */
static const x0x_param_t MIXP[AM_N] = {{"LEVEL", 127, 110, 0}, {"REV", 127, 0, 0}, {"DLY", 127, 0, 0}, {"PAN", 127, 64, 0}};
static const x0x_param_t *pdesc(int t, int v, int i)
{
    switch (t) {
    case AT_909: return drum909_param(v, i);
    case AT_808: return drum808_param(v, i);
    case AT_303: return bass303_param(i);
    case AT_MIX: return (unsigned)i < AM_N ? &MIXP[i] : 0;
    default: return 0;
    }
}
int acid_nparams(int t, int v)
{
    switch (t) {
    case AT_909: return drum909_nparams(v) > DR_MAX_PARAMS + 1 ? DR_MAX_PARAMS + 1 : drum909_nparams(v);
    case AT_808: return drum808_nparams(v) > 16 ? 16 : drum808_nparams(v);
    case AT_303: return BASS303_NPARAMS;
    case AT_MIX: return AM_N;
    default: return 0;
    }
}
const char *acid_param_name(int t, int v, int i)
{
    const x0x_param_t *d = pdesc(t, v, i);
    return d ? d->name : "";
}
int acid_param_max(int t, int v, int i)
{
    const x0x_param_t *d = pdesc(t, v, i);
    return d ? d->max : 0;
}
int acid_param_get(int t, int v, int i)
{
    if (i < 0 || i >= acid_nparams(t, v))
        return 0;
    switch (t) {
    case AT_909: return pot909[v % (DR_KIT + 1)][i];
    case AT_808: return pot808[v % (D8_KIT + 1)][i];
    case AT_303: return pot303[v & 1][i];
    case AT_MIX: return potmix[(unsigned)v % ACID_NPARTS][i];
    default: return 0;
    }
}
void acid_param_set(int t, int v, int i, int val)
{
    int mx = acid_param_max(t, v, i);
    if (i < 0 || i >= acid_nparams(t, v))
        return;
    val = val < 0 ? 0 : val > mx ? mx : val;
    switch (t) {
    case AT_909:
        pot909[v % (DR_KIT + 1)][i] = (uint8_t)val;
        cq_put(C_P909, (uint32_t)v, (uint32_t)i, (uint32_t)val);
        break;
    case AT_808:
        pot808[v % (D8_KIT + 1)][i] = (uint8_t)val;
        cq_put(C_P808, (uint32_t)v, (uint32_t)i, (uint32_t)val);
        break;
    case AT_303:
        pot303[v & 1][i] = (uint8_t)val;
        cq_put(C_P303, (uint32_t)(v & 1), (uint32_t)i, (uint32_t)val);
        break;
    case AT_MIX:
        potmix[(unsigned)v % ACID_NPARTS][i] = (uint8_t)val;
        cq_put(C_MIX, (uint32_t)v % ACID_NPARTS, 0, 0);
        break;
    default: break;
    }
}
void acid_param_fmt(int t, int v, int i, char *buf)
{
    const x0x_param_t *d = pdesc(t, v, i);
    int x = acid_param_get(t, v, i), n = 0, k;
    if (d && d->names) {
        const char *s = d->names[x <= d->max ? x : 0];
        for (k = 0; s[k] && k < 7; k++)
            buf[k] = s[k];
        buf[k] = 0;
        return;
    }
    if (t == AT_MIX && i == AM_PAN) {
        if (x == 64) {
            buf[0] = 'C', buf[1] = 0;
            return;
        }
        buf[n++] = x < 64 ? 'L' : 'R';
        x = x < 64 ? 64 - x : x - 64;
    }
    if (x >= 100)
        buf[n++] = (char)('0' + x / 100);
    if (x >= 10)
        buf[n++] = (char)('0' + x / 10 % 10);
    buf[n++] = (char)('0' + x % 10);
    buf[n] = 0;
}

/* ---------------------------------------------------------------- keys, mutes, meters --- */
void acid_drum_hit(int kit, int voice, int accent)
{
    if ((unsigned)voice < NDRUM) {
        hit_v[kit & 1][voice] = (uint8_t)(accent ? 255 : 176);
        cq_put(C_DRUM, (uint32_t)(kit & 1), (uint32_t)voice, accent ? 1u : 0u);
    }
}
void acid_bass_on(int b, int note, int accent, int slide)
{
    cq_put(C_BON, (uint32_t)(b & 1), (uint32_t)(note & 127), (uint32_t)((accent ? 1 : 0) | (slide ? 2 : 0)));
}
void acid_bass_off(int b) { cq_put(C_BOFF, (uint32_t)(b & 1), 0, 0); }
int acid_muted(int part) { return (unsigned)part < ACID_NPARTS && seq_part_muted(&seq, part); }
void acid_mute(int part, int on)
{
    uint32_t m;
    if ((unsigned)part >= ACID_NPARTS)
        return;
    m = seq_part_mask(part);
    seq.mute = on ? seq.mute | m : seq.mute & ~m;  /* (one aligned word: the ISR reads old or new) */
    if (on && part >= ACID_303A)
        acid_bass_off(part - ACID_303A);
}
int acid_vmuted(int kit, int voice) { return (unsigned)voice < NDRUM && (seq.vmute >> ((kit & 1) * NDRUM + voice) & 1u); }
void acid_vmute(int kit, int voice, int on)
{
    uint32_t m;
    if ((unsigned)voice >= NDRUM)
        return;
    m = 1u << ((kit & 1) * NDRUM + voice);
    seq.vmute = on ? seq.vmute | m : seq.vmute & ~m;
}
int acid_peak(int part)
{
    int p = (unsigned)part < ACID_NPARTS ? peak[part] : 0;
    if ((unsigned)part < ACID_NPARTS)
        peak[part] = 0;                           /* (read and cleared: the UI holds and decays it) */
    return p;
}
int acid_hit(int kit, int voice)
{
    int h = (unsigned)voice < NDRUM ? hit_v[kit & 1][voice] : 0;
    if ((unsigned)voice < NDRUM)
        hit_v[kit & 1][voice] = 0;
    return h;
}
