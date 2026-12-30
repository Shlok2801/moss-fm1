/* SPDX-License-Identifier: GPL-3.0-only */
/* (MOSS v3) ACID mode: X0X's instrument inside MOSS. Two TB-303s (Open303 with the Devilfish ranges), the 909 and
 * the 808 (9W9, 8W8), TB-3PO and X0X's sequencer, ported from X0X (github.com/charlesvestal/fm1-x0x, Charles
 * Vestal, GPL-3.0-only; see firmware/src/acid/README). acid_engine.c and the X0X files beside it are built as their
 * own units with the FPU (tools/build.py ACID_UNITS); MOSS (felucca.c, no FPU) reaches them only through these
 * calls, whole numbers only. The render runs in the audio ISR; everything else from the main loop, reaching the
 * ISR through a command queue (parameters, triggers) or single-byte / aligned-word writes (steps, as X0X's own
 * pattern edits). Nothing here is saved: ACID mode is a live instrument (power off: its patterns are gone). */
#pragma once
#include <stdint.h>

/* parts, in X0X's order (sequencer tracks) */
enum { ACID_909, ACID_808, ACID_303A, ACID_303B, ACID_NPARTS };
#define ACID_NPAT 16                  /* patterns, each holding every part (pattern.h NPAT) */
#define ACID_NSTEPS 64
#define ACID_NDRUM 11                 /* drum tracks a machine: the 11 black keys */

/* parameter targets (acid_param_*) */
enum { AT_909, AT_808, AT_303, AT_MIX, AT_N };
#define ACID_KIT 11                   /* AT_909 / AT_808 voice: the whole kit */
/* AT_MIX, per part: */
enum { AM_LEVEL, AM_REV, AM_DLY, AM_PAN, AM_N };

/* 303 step gate (pattern.h G_*) and flags */
enum { AG_REST, AG_NOTE, AG_TIE };

void acid_init(void);
/* ISR: n stereo frames (n <= 32), added to the mix in MOSS's scale (Q15 full scale), and the delay and reverb
 * sends (fx.c's buses) */
void acid_render(int32_t *l, int32_t *r, int32_t *dly, int32_t *rev, uint32_t n);
/* the second core, for the render (the 808 there, as X0X does): MOSS's cpu1_run / cpu1_wait, wrapped
 * (felucca.c side, ui_acid.c); 0 when there is no second core */
int acid_core1_run(void (*fn)(uint32_t), uint32_t arg);
int acid_core1_wait(void);

/* transport and time */
void acid_play(int on);
int acid_playing(void);
void acid_tempo(uint32_t bpm_x10);            /* 40.0 .. 250.0 */
void acid_swing(int pct);                     /* 0..100 (the pattern's; 0 = straight, 100 = 75 %) */
int acid_swing_get(void);
int acid_pos(int part);                       /* the step playing (playhead), -1 stopped */

/* patterns */
int acid_pat(int part);                       /* the pattern the part plays */
int acid_cued(int part);                      /* its cued pattern, -1 none */
void acid_cue(int part, int pat);             /* part < 0: every part (at the end of the bar; now when stopped) */
void acid_clear(int part, int pat);           /* part < 0: the whole pattern */
void acid_copy(int from, int to);             /* a whole pattern */
int acid_len(int part, int pat);              /* 1..64 */
void acid_len_set(int part, int pat, int len);

/* drum steps (kit: 0 = 909, 1 = 808) */
int acid_dhit(int kit, int pat, int voice, int step);
void acid_dflip(int kit, int pat, int voice, int step);
int acid_dacc(int kit, int pat, int step);    /* the kit's total-accent row */
void acid_daccflip(int kit, int pat, int step);
const char *acid_dname(int kit, int voice);   /* "BD", "SD" ... */

/* 303 steps (b: 0 = A, 1 = B) */
int acid_bnote(int b, int pat, int step);
int acid_bgate(int b, int pat, int step);     /* AG_* */
int acid_bacc(int b, int pat, int step);
int acid_bslide(int b, int pat, int step);
void acid_bset(int b, int pat, int step, int note, int gate, int acc, int slide);
int acid_transpose(int b, int pat);           /* -24..24 */
void acid_transpose_set(int b, int pat, int st);

/* TB-3PO: a new line, or a mutation of the one there (the part's playing pattern) */
void acid_gen(int b);
void acid_mutate(int b);
void acid_regen(int b);
/* (MOSS) PERFORM: the grooves (the drum parts of patterns 1..ACID_NGROOVES), the ACCENT / SLIDE keys held */
#define ACID_NGROOVES 8
const char *acid_groove_name(int g);
enum { AH_ACC, AH_SLIDE };
void acid_hold(int what, int on);
void acid_hold_b(int b, int what, int on);   /* one 303 only */
void acid_hold_kit(int kit, int on);
/* (MOSS) a part's step length: 0 1/16, 1 1/16 triplet, 2 1/32, 3 1/8 triplet; a 303's direction: 0 forward,
 * 1 reverse, 2 ping-pong, 3 random */
int acid_vlen(int kit, int pat, int v);       /* (MOSS) a drum sound's own length, 0 = the kit's */
void acid_vlen_set(int kit, int pat, int v, int len);
int acid_vpos(int kit, int v);                /* the step that sound plays now, -1 stopped */
int acid_rate(int part, int pat);
void acid_rate_set(int part, int pat, int r);
int acid_dir(int part, int pat);
void acid_dir_set(int part, int pat, int d);         /* every hit of a kit accented while on */                       /* the line again from its seed (after acid_gen_set) */
enum { AG_DENS, AG_ACC, AG_SLIDE, AG_OCTS, AG_ROOT, AG_SCALE, AG_BASEOCT, AG_MUTBARS, AG_N };
int acid_gen_get(int b, int k);
void acid_gen_set(int b, int k, int v);
const char *acid_scale_name(int s);
int acid_nscales(void);
uint32_t acid_seed(int b);

/* sound: parameters as X0X's pots (0..max) */
int acid_nparams(int target, int voice);
const char *acid_param_name(int target, int voice, int i);
int acid_param_max(int target, int voice, int i);
int acid_param_get(int target, int voice, int i);
void acid_param_set(int target, int voice, int i, int v);    /* queued to the ISR */
void acid_param_fmt(int target, int voice, int i, char *buf); /* its value as text (<= 7 chars) */

/* play now (keys) */
void acid_drum_hit(int kit, int voice, int accent);
void acid_bass_on(int b, int note, int accent, int slide);
void acid_bass_off(int b);

/* mutes: a part, or one drum track */
int acid_muted(int part);
void acid_mute(int part, int on);
int acid_vmuted(int kit, int voice);
void acid_vmute(int kit, int voice, int on);

/* meters for the screen (0..255, decaying in the UI) */
int acid_peak(int part);
int acid_hit(int kit, int voice);
