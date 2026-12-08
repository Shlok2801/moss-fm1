/* SPDX-License-Identifier: GPL-3.0-only */
/* SLOOP boot splash: the logo (tools/gen_logo.py -> sloop_logo.h: 16 colours, RLE runs of
 * (run - 1) << 4 | colour), drawn into the canvas in bands of at most 120 rows. */
#ifndef UI_SMALL                 /* (2.7) compiled for size: not the audio path (gfx.c UI_SMALL); the host tests: nothing */
#define UI_SMALL
#endif
#ifndef FELUCCA_LOGO_TEXT       /* (2.7) 1: the boot logo as text, "S" and "LOOP" in the four track colours (4.6 KB of flash
                                 * less: tools/build.py builds so by itself when the flash is full) */
#define FELUCCA_LOGO_TEXT 0
#endif
#if FELUCCA_LOGO_TEXT
UI_SMALL static void sloop_logo_draw(uint32_t y0)
{
    static const char L[5] = {'S', 'L', 'O', 'O', 'P'};
    uint32_t i, w = text_w(&FONT_L, "SLOOP"), k = w * 3u <= 232u ? 3u : 2u, h = 32u, off, y, x;
    int32_t px = 0;
    char c[2] = {0, 0};
    cv_begin(240, h * k, C_BLACK);
    for (i = 0; i < 5u; i++) {                          /* small, at the top left: S white, L O O P the tracks' colours */
        c[0] = L[i];
        px = cv_text(px, 0, &FONT_L, c, i ? TE_COL_DEF[i - 1u] : C_WHITE);
    }
    off = (240u - w * k) / 2u;
    for (y = h * k; y-- > 0;)                           /* then k times as big, in place (from the end: nothing read is
                                                         * overwritten before) */
        for (x = w * k; x-- > 0;)
            cv_px[y * 240u + off + x] = cv_px[(y / k) * 240u + x / k];
    for (y = 0; y < h * k; y++)                         /* (the small one's left-over columns) */
        for (x = 0; x < off; x++)
            cv_px[y * 240u + x] = swap16(C_BLACK);
    cv_blit(0, y0 + 60u);
}
#else
#include "sloop_logo.h"
UI_SMALL static void sloop_logo_draw(uint32_t y0)
{
    uint32_t r0;
    for (r0 = 0; r0 < SLOOP_SPLASH_H; r0 += 120u) {
        uint32_t rows = SLOOP_SPLASH_H - r0 > 120u ? 120u : SLOOP_SPLASH_H - r0;
        uint32_t lo = r0 * SLOOP_SPLASH_W, hi = (r0 + rows) * SLOOP_SPLASH_W, pos = 0, i;
        cv_begin(SLOOP_SPLASH_W, rows, C_BLACK);
        for (i = 0; i < sizeof SLOOP_SPLASH_RLE && pos < hi; i++) {
            uint32_t run = (SLOOP_SPLASH_RLE[i] >> 4) + 1u, c = SLOOP_SPLASH_RLE[i] & 15u, p;
            if (c && pos + run > lo)
                for (p = pos < lo ? lo : pos; p < pos + run && p < hi; p++)
                    cv_px[p - lo] = swap16(SLOOP_SPLASH_PAL[c]);
            pos += run;
        }
        cv_blit((240u - SLOOP_SPLASH_W) / 2u, y0 + r0);
    }
}
#endif

/* ---- MOSS: the boot animation. "MOSS" grows out of the ground, column by column at its own pace, with a lit edge
 * where it grows; a row of tufts sprouts under it; then the version fades in. moss_splash_frame(f, n) draws frame f
 * of n (n - 1: the last, still); main.c plays it during the boot's wait, sloop_splash() shows the last frame. */
#define MOSS_W 3u                                  /* the wordmark: FONT_L x MOSS_W */
#define MOSS_Y 44u                                 /* its band: 96 rows from here */
static uint8_t moss_mask[32][12];                  /* "MOSS" in FONT_L, 1 bit a pixel (up to 96 columns) */
static uint32_t moss_mw;                           /* its width in FONT_L pixels */
UI_SMALL static uint32_t moss_hash(uint32_t x) { x ^= x >> 16; x *= 0x7FEB352Du; x ^= x >> 15; x *= 0x846CA68Bu; return x ^ (x >> 16); }
UI_SMALL static uint16_t moss_mix(uint32_t a, uint32_t b, uint32_t t, uint32_t n)   /* RGB565: a .. b at t / n */
{
    int32_t ra = (int32_t)(a >> 11), ga = (int32_t)((a >> 5) & 63u), ba = (int32_t)(a & 31u);
    int32_t rb = (int32_t)(b >> 11), gb = (int32_t)((b >> 5) & 63u), bb = (int32_t)(b & 31u), k = (int32_t)t, m = (int32_t)n;
    return (uint16_t)((uint32_t)(ra + (rb - ra) * k / m) << 11 | (uint32_t)(ga + (gb - ga) * k / m) << 5 | (uint32_t)(ba + (bb - ba) * k / m));
}
UI_SMALL static void moss_mask_make(void)
{
    uint32_t x, y;
    if (moss_mw)
        return;
    moss_mw = (uint32_t)text_w(&FONT_L, "MOSS");
    if (moss_mw > 96u)
        moss_mw = 96u;
    cv_begin(240, 32, C_BLACK);
    cv_text(0, 0, &FONT_L, "MOSS", C_WHITE);
    for (y = 0; y < 32u; y++)
        for (x = 0; x < moss_mw; x++)
            if (cv_px[y * 240u + x] != swap16(C_BLACK))
                moss_mask[y][x >> 3] |= (uint8_t)(1u << (x & 7u));
}
UI_SMALL static void moss_splash_frame(uint32_t f, uint32_t n)
{
    static const uint16_t ROOT = RGB(18, 70, 34), TIP = RGB(150, 245, 110), EDGE = RGB(225, 255, 200);
    uint32_t w, off, x, y, grow = n * 13u / 20u, g = f >= grow ? 96u : 96u - (96u - 96u * f / grow) * (96u - 96u * f / grow) / 96u;
    moss_mask_make();                              /* (g: the height grown so far, 0 .. 96, easing out) */
    w = moss_mw * MOSS_W;
    off = (240u - w) / 2u;
    cv_begin(240, 96, C_BLACK);
    for (x = 0; x < w; x++) {                      /* the wordmark: each column grows up to its own height */
        uint32_t c = x / MOSS_W, j = moss_hash(c * 7u + 3u) % 18u, top = g + j >= 96u + 18u ? 0u : 96u + 18u - g - j;
        for (y = top < 96u ? top : 96u; y < 96u; y++)
            if ((moss_mask[y / MOSS_W][c >> 3] >> (c & 7u)) & 1u) {
                uint16_t col = moss_mix(ROOT, TIP, 95u - y, 95u);   /* dark at the root, bright at the top */
                if (f < grow && y < top + 4u)
                    col = EDGE;                    /* the growing edge */
                cv_px[y * 240u + off + x] = swap16(col);
            }
    }
    for (x = 0; f < grow && x < 14u; x++) {        /* spores rising while it grows */
        uint32_t h = moss_hash(x * 131u + 9u), sx = 20u + h % 200u, sy = (h >> 8) % 96u;
        int32_t yy = (int32_t)sy - (int32_t)(f * (2u + (h >> 20) % 3u));
        if (yy > 0 && yy < 95)
            cv_rect((int32_t)sx, yy, 2, 2, moss_mix(TIP, C_BLACK, (h >> 12) % 3u, 4u));
    }
    cv_blit(0, MOSS_Y);
    cv_begin(240, 28, C_BLACK);                    /* the tufts: a ground line of moss under the word */
    for (x = 0; x < 47u; x++) {
        uint32_t h = moss_hash(x * 977u + 1u), tx = 4u + x * 5u + h % 3u, th = 6u + h % 18u, d = (x * 3u) % 9u,
                 at = f > d ? (f - d) * 3u : 0u;
        if (at > th) at = th;
        if (at)
            cv_rect((int32_t)tx, 26 - (int32_t)at, 2, (int32_t)at, moss_mix(ROOT, TIP, at, 24u));
        if (at >= th && th > 12u)
            cv_rect((int32_t)tx - 1, 26 - (int32_t)th, 4, 2, TIP);   /* a tall one's head */
    }
    cv_rect(0, 26, 240, 2, ROOT);
    cv_blit(0, MOSS_Y + 100u);
    if (f + 1u >= n - n / 4u || f + 1u == n) {     /* the version, fading in over the last quarter */
        uint32_t t = f + 1u >= n ? 4u : 4u - (n - 1u - f) * 4u / (n / 4u + 1u);
        const char *v = FELUCCA_VERSION;
        cv_begin(240, 36, C_BLACK);
        cv_text(120 - text_w(&FONT_S, v) / 2, 0, &FONT_S, v, moss_mix(C_BLACK, RGB(196, 220, 200), t, 4u));
        cv_text(120 - text_w(&FONT_S, "sloop / felucca") / 2, 18, &FONT_S, "sloop / felucca", moss_mix(C_BLACK, RGB(90, 110, 96), t, 4u));
        cv_blit(0, 196);
    }
}

/* the boot screen: the logo, the version, where it comes from */
UI_SMALL static void sloop_splash(void)
{
    lcd_fill(0, 0, 240, 240, C_BLACK);
    moss_splash_frame(23u, 24u);                   /* (MOSS) the animation's last frame */
}
