/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 TzR Flows (Tzuri Mesika)
 *
 * LOOP.Y Flow: the colours and the anti-aliased shapes of its screens (1.0.9: out of tzr_loopy_screen.h, for the
 * drum screen and the MIDI monitor in ui.c too). Needs the canvas of gfx.c (CV_MAX). */
#pragma once
#ifdef CV_MAX
#define TZR_BG RGB(7, 8, 11)
#define TZR_LINE RGB(29, 33, 43)
#define TZR_DIM RGB(42, 46, 56)
#define TZR_TXT RGB(244, 241, 234)
#define TZR_GREY RGB(163, 166, 178)
#define TZR_MUTED RGB(106, 111, 125)
#define TZR_REC RGB(255, 59, 78)
#define TZR_CORAL RGB(255, 93, 108)
#define TZR_BAND RGB(18, 22, 33)
#define TZR_BAND_LINE RGB(42, 48, 64)
#define TZR_BLUE RGB(61, 165, 255)
#define TZR_VIOLET RGB(139, 108, 255)
#define TZR_TEAL RGB(46, 216, 182)

#define TZR_PI2 6.2831853f

/* colour a over b, t of 256 */
static inline uint16_t tzr_mix(uint16_t a, uint16_t b, uint32_t t)
{
    uint32_t u = 256u - t;
    uint32_t r = ((uint32_t)(a >> 11) * t + (uint32_t)(b >> 11) * u) >> 8;
    uint32_t g = ((uint32_t)((a >> 5) & 63u) * t + (uint32_t)((b >> 5) & 63u) * u) >> 8;
    uint32_t bl = ((uint32_t)(a & 31u) * t + (uint32_t)(b & 31u) * u) >> 8;
    return (uint16_t)(r << 11 | g << 5 | bl);
}
/* blend colour c over the canvas pixel x, y with alpha a (0-256) */
static void tzr_px(int32_t x, int32_t y, uint16_t c, uint32_t a)
{
    uint16_t *q;
    if (!a)
        return;
    y += cv_oy;
    if ((uint32_t)x >= cv_w || y < cv_y0 || y >= cv_y1)
        return;
    q = &cv_px[(uint32_t)y * cv_w + (uint32_t)x];
    *q = swap16(a >= 256u ? c : tzr_mix(c, swap16(*q), a));
}
static inline uint32_t tzr_cov(float c, uint32_t alpha)
{
    if (c <= 0.0f)
        return 0u;
    return c >= 1.0f ? alpha : (uint32_t)(c * (float)alpha);
}
/* an anti-aliased disc */
static void tzr_disc(float cx, float cy, float r, uint16_t c, uint32_t alpha)
{
    int32_t x, y, x0 = (int32_t)(cx - r) - 1, x1 = (int32_t)(cx + r) + 2, y0 = (int32_t)(cy - r) - 1, y1 = (int32_t)(cy + r) + 2;
    for (y = y0; y < y1; y++)
        for (x = x0; x < x1; x++) {
            float dx = (float)x + 0.5f - cx, dy = (float)y + 0.5f - cy;
            tzr_px(x, y, c, tzr_cov(r + 0.5f - fm_sqrtf(dx * dx + dy * dy), alpha));
        }
}
/* clockwise from 12 o'clock, 0-4 (a quarter turn each), not linear in the angle but in its order */
static inline float tzr_turn4(float dx, float dy)
{
    float u = dx, v = -dy;                   /* east, north */
    if (u >= 0.0f && v > 0.0f)
        return u / (u + v);
    if (u > 0.0f && v <= 0.0f)
        return 1.0f + -v / (u - v);
    if (u <= 0.0f && v < 0.0f)
        return 2.0f + -u / (-u - v);
    if (u < 0.0f)
        return 3.0f + v / (v - u);
    return 0.0f;
}
/* an anti-aliased ring of radius r and width w. frac below 1: only the arc from 12 o'clock clockwise.
 * dashes: that many dashes (0: solid). */
static void tzr_ring(float cx, float cy, float r, float w, uint16_t c, uint32_t alpha, float frac, uint32_t dashes)
{
    float ro = r + w * 0.5f, ri = r - w * 0.5f, ex = 0.0f, ey = 0.0f;
    int32_t x, y, x0 = (int32_t)(cx - ro) - 1, x1 = (int32_t)(cx + ro) + 2, y0 = (int32_t)(cy - ro) - 1, y1 = (int32_t)(cy + ro) + 2;
    uint8_t arc = (uint8_t)(frac < 0.999f);
    if (frac <= 0.0f)
        return;
    if (arc) {
        ex = fm_sinf(frac * TZR_PI2);
        ey = -fm_cosf(frac * TZR_PI2);
    }
    for (y = y0; y < y1; y++)
        for (x = x0; x < x1; x++) {
            float dx = (float)x + 0.5f - cx, dy = (float)y + 0.5f - cy, d = fm_sqrtf(dx * dx + dy * dy);
            float cov = ro + 0.5f - d < d - ri + 0.5f ? ro + 0.5f - d : d - ri + 0.5f;
            if (cov <= 0.0f)
                continue;
            if (arc) {
                /* in the arc [0, frac): before the end, and after 12 o'clock (in the first half turn) */
                uint8_t in = frac <= 0.5f ? (uint8_t)(dx >= 0.0f && dx * ey - dy * ex > 0.0f)
                                          : (uint8_t)!(ex * dy - ey * dx >= 0.0f && dx < 0.0f);
                if (!in)
                    continue;
            }
            if (dashes && ((uint32_t)(tzr_turn4(dx, dy) * (float)dashes * 0.5f) & 1u))
                continue;
            tzr_px(x, y, c, tzr_cov(cov, alpha));
        }
}
#endif
