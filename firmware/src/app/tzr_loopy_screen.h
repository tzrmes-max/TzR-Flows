/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 TzR Flows (Tzuri Mesika)
 *
 * LOOP.Y Flow: the Loopy screen. In clip mode the main area (240 x 138, between the header and the KEYS panel)
 * shows Loopy's 8 x 5 clips as rings, the two rows that are on the pads in a band, and a status strip on top:
 * LOOPY or REC, the loop's progress and the bar or the beats left. A knob or fader move puts its CC and value
 * in the strip for a moment; a KNOB BANK or FADER BANK tap shows the whole CC map instead of the clips.
 *
 * main_fm1.c fills a tzr_loopy_t from its clip state (smk_clip_lcd_draw) and calls tzr_loopy_draw. The cell
 * rule (tzr_cell_state) is plain and also builds where there is no canvas: there tzr_loopy_draw does nothing
 * (the host tests of the clip code cut main_fm1.c out without gfx.c).
 *
 * Cells, from what Loopy sends (APC40 mkII velocity = colour, channel = steady, pulse or blink):
 *   no colour            a small dot (no clip there)
 *   the darkest shade    an idle ring in the colour's full shade, dim (an empty slot or a clip that does not
 *                        play: Loopy sends both alike, BEHAVIOR.md LIM-03). 1.0.19: with a centre dot when the
 *                        keyboard saw the clip play or record (TZR_CELL_HAS_CLIP): a clip with a recording
 *   white or dark grey   (velocity 3 or 1) the same: the white group's darkest shade in Loopy's rule is white
 *                        (1.0.8: a white column showed as playing, and no recording was a first loop)
 *   red and blinking     recording: a red ring that fills with the loop, a red centre
 *   red, steady          recording too (1.0.19): Loopy sends a clip that records as steady red (the owner's take of
 *                        22.12.2026), but not in a column whose own colour is red: there red also plays
 *   blinking             queued: a dashed ring that blinks with the beat
 *   any other colour     playing: a full ring, a centre dot and a dot that goes round with the loop
 * Blinking is Loopy's own flash (SMK_APC40_CELL_QUEUED) or an APC40 blink channel (smk_apc40_is_queued). */
#pragma once
#include <stdint.h>

enum { TZR_CELL_NONE, TZR_CELL_IDLE, TZR_CELL_PLAY, TZR_CELL_QUEUED, TZR_CELL_REC };
/* 1.0.19: a flag for tzr_cell_state, next to SMK_APC40_CELL_QUEUED: the cell's own colour (from its idle shade, which
 * Loopy sends for a clip that does not play) is red (main_fm1.c tzr_home_red) */
#define TZR_CELL_HOME_RED 0x80u
/* 1.0.19: the cell holds a clip, seen playing or recording (main_fm1.c tzr_has_clip): a clip that does not play shows
 * its centre dot */
#define TZR_CELL_HAS_CLIP 0x40u
enum { TZR_TOAST_NONE, TZR_TOAST_KNOB, TZR_TOAST_FADER, TZR_TOAST_MAP };

typedef struct {
    uint8_t vel[40], ch[40], flags[40], in_view[40];   /* APC40 notes 0-39: note 0 is Loopy's bottom row */
    uint8_t blink;                       /* 1: the lit half of a blink (beat phase, or 250 ms without clock) */
    uint8_t clock;                       /* 1: Loopy's MIDI clock came in the last 500 ms */
    uint8_t rec;                         /* 1: a clip records */
    uint8_t toast, t_idx, t_cc, t_val, t_bank;   /* TZR_TOAST_*: which control, its CC, value and bank */
    uint8_t knob_bank, fader_bank, keys_ch;      /* for the CC map; keys_ch 1-16 */
    uint8_t knob_val[8], fader_val[4];
    uint32_t pos, len;                   /* MIDI clock pulses into the loop and the loop's length (0: unknown) */
    uint32_t since;                      /* pulses since the loop started (MIDI Start or the first recording) */
} tzr_loopy_t;

/* Red: Loopy's recording colour. The red end of the APC40 palette: red at least 3 times green and blue. */
static inline uint8_t tzr_red565(uint16_t c)
{
    uint32_t r = (uint32_t)(c >> 11) << 3, g = (uint32_t)((c >> 5) & 63u) << 2, b = (uint32_t)(c & 31u) << 3;
    return (uint8_t)(r >= 64u && g * 3u <= r && b * 3u <= r);
}
/* LOOP.Y Flow 1.0.8: Loopy's idle shade of the white group (velocities 0-3: black, dark grey, grey, white). Loopy
 * sends the group's last shade for an idle cell (v % 4 == 3), and in this group that is white: a white clip that
 * does not play came as white and showed as playing. Dark grey (1) is idle too; grey (2) plays. */
static inline uint8_t tzr_white_idle(uint32_t v) { return (uint8_t)(v == 1u || v == 3u); }
/* the full shade of an idle cell's colour: v - 2, and white for the white group */
static inline uint8_t tzr_idle_full(uint32_t v) { return (uint8_t)(v < 7u ? 3u : v - 2u); }
/* the state of a cell from its colour (velocity v, APC40_LCD565[v] passed as c565), channel and flags */
static inline uint8_t tzr_cell_state(uint8_t v, uint16_t c565, uint8_t ch, uint8_t flags)
{
    uint8_t blinking = (uint8_t)((flags & SMK_APC40_CELL_QUEUED) || smk_apc40_is_queued(ch));
    if (!v)
        return TZR_CELL_NONE;
    if (blinking)
        return tzr_red565(c565) ? TZR_CELL_REC : TZR_CELL_QUEUED;
    if (smk_clip_idle_shade(v) || tzr_white_idle(v))
        return TZR_CELL_IDLE;
    if (tzr_red565(c565) && !(flags & TZR_CELL_HOME_RED))
        return TZR_CELL_REC;                    /* 1.0.19: Loopy's recording, steady red */
    return TZR_CELL_PLAY;
}
/* the screen row (0 = top, Loopy's row 1) of an APC40 note, and the note of a screen row and column */
static inline uint8_t tzr_note_at(uint8_t row, uint8_t col) { return (uint8_t)((4u - row) * 8u + col); }

#ifdef CV_MAX   /* the canvas (gfx.c) and the shapes and text of ui.c are here */
#include "tzr_draw.h"
#include "tzr_knob_sens.h"          /* LOOP.Y Flow 1.0.12: TZR_KNOB_CC0, the knob banks' CCs */

static const uint8_t TZR_ROW_Y[5] = {31, 54, 77, 100, 123};
#define TZR_COL_X(j) (36 + 26 * (int32_t)(j))

static inline float tzr_frac(uint32_t a, uint32_t b) { return b ? (float)(a % b) / (float)b : 0.0f; }

/* the strip: REC or LOOPY, the loop's progress (1.0.8: a segment for each bar), the bar or the beats left */
static void tzr_loopy_strip(const tzr_loopy_t *s)
{
    char t[20], *q;
    uint16_t c = s->rec ? TZR_REC : TZR_CORAL;
    if (s->rec) {
        tzr_disc(10.0f, 9.0f, 4.0f, TZR_REC, s->blink ? 256u : 70u);
        cv_text(19, vc(&FONT_B, 0, 18), &FONT_B, "REC", TZR_REC);
    } else {
        cv_text(6, vc(&FONT_B, 0, 18), &FONT_B, "LOOPY", TZR_TXT);
    }
    if (!s->clock) {                              /* no clock: Loopy sends it while it plays (to a ticked port) */
        text_r(235, vc(&FONT_S, 0, 18), &FONT_S, "NO CLOCK", TZR_MUTED);
        return;
    }
    if (s->len) {                                 /* the loop: a segment for each bar; the one that plays fills,
                                                   * the bars before it stay lit (more than 16: 16 equal parts) */
        uint32_t bars = s->len / 96u, n = bars < 1u ? 1u : bars > 16u ? 16u : bars, seg = s->len / n;
        uint32_t p = s->pos % s->len, cur = p / seg, gap = n > 8u ? 1u : 3u, b;
        for (b = 0; b < n; b++) {
            int32_t x = 68 + (int32_t)((104u + gap) * b / n);
            int32_t w = 68 + (int32_t)((104u + gap) * (b + 1u) / n) - (int32_t)gap - x;
            rbox(x, 7, w, 4, 2, b < cur ? dim(c, 9) : TZR_LINE);
            if (b == cur) {
                int32_t f = w * (int32_t)(p - cur * seg) / (int32_t)seg;
                rbox(x, 7, f < 4 ? 4 : f, 4, 2, c);
            }
        }
        if (s->rec) {                             /* the beats until the loop ends */
            uint32_t left = (s->len - s->pos % s->len + 23u) / 24u;
            q = put_s(t, "END ");
            put_i(q, (int)left);
        } else {
            q = put_s(t, "BAR ");
            q = put_i(q, (int)((s->pos % s->len) / 96u + 1u));
            q = put_s(q, "/");
            put_i(q, (int)bars);
        }
    } else {                                      /* no loop length yet: the beats of the bar */
        uint32_t k, beat = (s->since % 96u) / 24u;
        for (k = 0; k < 4u; k++)
            rbox(68 + (int32_t)k * 27, 7, 23, 4, 2, k == beat ? c : TZR_LINE);
        q = put_s(t, "BAR ");
        put_i(q, (int)(s->since / 96u + 1u));
    }
    {
        const felucca_font_t *f = tw(&FONT_S, t) > 60 ? &FONT_XS : &FONT_S;
        text_r(235, vc(f, 0, 18), f, t, s->rec ? TZR_REC : TZR_GREY);
    }
}
/* a knob or fader just moved: which, its CC and value */
static void tzr_loopy_toast(const tzr_loopy_t *s)
{
    char t[12], *q;
    uint16_t c = s->toast == TZR_TOAST_FADER ? TZR_TEAL : s->t_bank ? TZR_VIOLET : TZR_BLUE;
    t[0] = s->toast == TZR_TOAST_FADER ? 'F' : 'K';
    t[1] = (char)('1' + (s->t_idx & 7u));
    t[2] = 0;
    rbox(4, 2, 26, 14, 4, c);
    text_c(17, vc(&FONT_XS, 2, 14), &FONT_XS, t, TZR_BG);
    q = put_s(t, "CC ");
    put_i(q, s->t_cc);
    cv_text(36, vc(&FONT_B, 0, 18), &FONT_B, t, TZR_TXT);
    rbox(104, 7, 96, 4, 2, TZR_LINE);
    if (s->t_val)
        rbox(104, 7, 96 * (int32_t)s->t_val / 127 < 4 ? 4 : 96 * (int32_t)s->t_val / 127, 4, 2, c);
    put_i(t, s->t_val);
    text_r(235, vc(&FONT_B, 0, 18), &FONT_B, t, TZR_TXT);
}
/* one cell: a ring as the state says */
static void tzr_loopy_cell(const tzr_loopy_t *s, uint8_t n, float cx, float cy)
{
    uint8_t v = s->vel[n] & 127u;
    uint8_t st = tzr_cell_state(v, APC40_LCD565[v], s->ch[n], s->flags[n]);
    float f = s->len ? tzr_frac(s->pos, s->len) : tzr_frac(s->since, 96u);
    uint16_t c;
    switch (st) {
    case TZR_CELL_NONE:
        tzr_disc(cx, cy, 1.6f, TZR_DIM, 256u);
        break;
    case TZR_CELL_IDLE:                           /* the full shade of the colour, dim */
        tzr_ring(cx, cy, 9.0f, 2.0f, APC40_LCD565[tzr_idle_full(v)], 110u, 1.0f, 0u);
        if (s->flags[n] & TZR_CELL_HAS_CLIP)      /* 1.0.19: a clip with a recording that does not play */
            tzr_disc(cx, cy, 3.0f, APC40_LCD565[tzr_idle_full(v)], 200u);
        break;
    case TZR_CELL_QUEUED:
        tzr_ring(cx, cy, 9.0f, 2.5f, APC40_LCD565[v], s->blink ? 256u : 90u, 1.0f, 8u);
        if (s->flags[n] & TZR_CELL_HAS_CLIP)      /* 1.0.19: it waits, and it holds a recording */
            tzr_disc(cx, cy, 3.0f, APC40_LCD565[v], 200u);
        break;
    case TZR_CELL_REC:
        if (s->blink)
            tzr_ring(cx, cy, 12.5f, 1.0f, TZR_REC, 110u, 1.0f, 0u);
        tzr_ring(cx, cy, 9.0f, 3.0f, TZR_REC, 80u, 1.0f, 0u);
        if (s->clock)
            tzr_ring(cx, cy, 9.0f, 3.0f, TZR_REC, 256u, f > 0.02f ? f : 0.02f, 0u);
        tzr_disc(cx, cy, 3.5f, TZR_REC, 256u);
        break;
    default:                                      /* playing */
        c = APC40_LCD565[v];
        tzr_ring(cx, cy, 9.0f, 3.0f, c, 256u, 1.0f, 0u);
        tzr_disc(cx, cy, 3.0f, c, 256u);
        if (s->clock)
            tzr_disc(cx + 9.0f * fm_sinf(f * TZR_PI2), cy - 9.0f * fm_cosf(f * TZR_PI2), 2.2f, TZR_TXT, 256u);
        break;
    }
}
/* Loopy's 8 x 5 clips; the rows that are on the pads in a band */
static void tzr_loopy_grid(const tzr_loopy_t *s)
{
    uint8_t i, j, top = 255u, bot = 0u;
    char t[2] = {0, 0};
    for (i = 0; i < 5u; i++)
        for (j = 0; j < 8u; j++)
            if (s->in_view[tzr_note_at(i, j)]) {
                if (top == 255u)
                    top = i;
                bot = i;
            }
    if (top != 255u) {
        int32_t y = TZR_ROW_Y[top] - 12, h = TZR_ROW_Y[bot] - TZR_ROW_Y[top] + 24;
        rbox(3, y, 234, h, 7, TZR_BAND);
        rframe(3, y, 234, h, 7, TZR_BAND_LINE);
    }
    for (i = 0; i < 5u; i++) {
        t[0] = (char)('1' + i);
        text_c(13, vc(&FONT_T, TZR_ROW_Y[i] - 6, 12), &FONT_T, t, top != 255u && i >= top && i <= bot ? TZR_TXT : TZR_MUTED);
        for (j = 0; j < 8u; j++)
            tzr_loopy_cell(s, tzr_note_at(i, j), (float)TZR_COL_X(j) + 0.5f, (float)TZR_ROW_Y[i] + 0.5f);
    }
}
/* the CC map: the knobs and faders of the banks now, and the keys' channel */
static void tzr_loopy_map(const tzr_loopy_t *s)
{
    char t[24], *q;
    uint32_t k;
    uint16_t kc = s->knob_bank ? TZR_VIOLET : TZR_BLUE;
    cv_text(6, vc(&FONT_XS, 21, 14), &FONT_XS, s->knob_bank ? "KNOBS B" : "KNOBS A", kc);
    text_r(235, vc(&FONT_T, 22, 12), &FONT_T, "CH 16", TZR_GREY);
    for (k = 0; k < 8u; k++) {
        int32_t x = 4 + (int32_t)(k % 4u) * 59, y = 37 + (int32_t)(k / 4u) * 21;
        rframe(x, y, 55, 18, 4, TZR_BAND_LINE);
        t[0] = 'K';
        t[1] = (char)('1' + k);
        t[2] = 0;
        cv_text(x + 5, vc(&FONT_T, y + 1, 14), &FONT_T, t, TZR_MUTED);
        put_s(put_i(t, (int)TZR_KNOB_CC0(s->knob_bank) + (int)k), "");
        text_r(x + 50, vc(&FONT_S, y + 1, 14), &FONT_S, t, TZR_TXT);
        cv_rect(x + 4, y + 15, 47 * (int32_t)s->knob_val[k] / 127, 1, kc);
    }
    cv_text(6, vc(&FONT_XS, 80, 14), &FONT_XS, s->fader_bank ? "FADERS B" : "FADERS A", TZR_TEAL);
    text_r(235, vc(&FONT_T, 81, 12), &FONT_T, "CH 16", TZR_GREY);
    for (k = 0; k < 4u; k++) {
        int32_t x = 4 + (int32_t)k * 59, y = 96;
        rframe(x, y, 55, 18, 4, TZR_BAND_LINE);
        t[0] = 'F';
        t[1] = (char)('1' + k);
        t[2] = 0;
        cv_text(x + 5, vc(&FONT_T, y + 1, 14), &FONT_T, t, TZR_MUTED);
        put_i(t, (s->fader_bank ? 28 : 24) + (int)k);
        text_r(x + 50, vc(&FONT_S, y + 1, 14), &FONT_S, t, TZR_TXT);
        cv_rect(x + 4, y + 15, 47 * (int32_t)s->fader_val[k] / 127, 1, TZR_TEAL);
    }
    q = put_s(t, "KEYS CH ");
    put_i(q, s->keys_ch);
    cv_text(6, vc(&FONT_T, 121, 14), &FONT_T, t, TZR_GREY);
    text_r(235, vc(&FONT_T, 121, 14), &FONT_T, "PADS: CLIPS", TZR_GREY);
}
static void tzr_loopy_draw(const tzr_loopy_t *s)
{
    cv_rect(0, 0, 240, 138, TZR_BG);
    if (s->toast == TZR_TOAST_KNOB || s->toast == TZR_TOAST_FADER)
        tzr_loopy_toast(s);
    else
        tzr_loopy_strip(s);
    cv_rect(0, 18, 240, 1, TZR_LINE);
    if (s->toast == TZR_TOAST_MAP)
        tzr_loopy_map(s);
    else
        tzr_loopy_grid(s);
}
#else
static void tzr_loopy_draw(const tzr_loopy_t *s) { (void)s; }
#endif
