/* SPDX-License-Identifier: GPL-3.0-only */
/* LOOP.Y Flow: the Loopy screen's recording and loop length on the real clip code of main_fm1.c (cut out by
 * tests/host/tzr_loopy_rec_test.sh): a red, blinking cell is a recording; a first recording (no clip playing)
 * sets the loop's length in whole bars and its start; a later one does not; MIDI Start restarts the loop. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define X0X_BLE 0
#define SMK_BIG
static volatile uint32_t fm1_ms;
static void midi_out_event(uint32_t p) { (void)p; }
static void lcd_sync(void) {}
static void fm1_padled_send(const void *p, uint32_t n) { (void)p; (void)n; }
static void fm1_lcd_wait(void) {}
static void fm1_padled_done(void) {}
static uint8_t smk_pad_grid = 1;
#define SMK_PAD_OF_WHITE(w) (smk_pad_grid ? (w) : (w) < 8u ? (w) + 8u : (w) - 8u)
/* LCD canvas stubs (smk_clip_lcd_draw) */
#define C_BLACK 0
#define C_WHITE 0xFFFF
#define C_DIM 0x4208
static void cv_begin(uint32_t w, uint32_t h, uint16_t c) { (void)w; (void)h; (void)c; }
static void cv_band(int32_t a, int32_t b) { (void)a; (void)b; }
static void cv_rect(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c) { (void)x; (void)y; (void)w; (void)h; (void)c; }
#include "padled.inc"
#include "app/smk_apc40.h"
#include "app/apc40_lcd565.h"     /* smk_clip_lcd_draw reads APC40_LCD565 (CLP-05) */
#include "app/apc40_lcd_idle.h"   /* and APC40_LCD_IDLE565 through smk_clip_lcd565 (CLP-05) */
#include "app/smk_clip_colour.h"
static uint32_t irq_save(void) { return 0u; }
static void irq_restore(uint32_t f) { (void)f; }
#include "apc_a.inc"
static volatile uint8_t ck_start_req;
void smk_ck_midi_stop(void) {}
static unsigned inlog_src3;         /* smk_inlog (in #if BOARD_SMK37, not cut out): count source 3 */
void smk_inlog(uint32_t src, uint32_t pkt) { (void)pkt; inlog_src3 += src == 3u; }
#include "apc_b.inc"
#include "apc_c.inc"
/* The clip keys pages (clip-keys-a65, main_fm1.c ck_page_on, ck_page_draw): the merged
 * smk_clip_lcd_draw calls them. The real ones are static and are not cut out: no page shows.
 * Without clip keys nothing calls them (the test builds with -w). */
static uint32_t ck_page_on(void) { return 0u; }
static void ck_page_draw(void) {}


static int failures;
static void check(int ok, const char *what) { printf("%s %s\n", ok ? "PASS" : "FAIL", what); failures += !ok; }
static uint32_t clock_ms;
/* ms of time at 120 BPM (a pulse each 20 or 21 ms): the USB tick each ms, Loopy's clock pulses */
static void run(uint32_t ms)
{
    while (ms--) {
        fm1_ms++;
        smk_apc_usb_tick();
        if (++clock_ms >= 21u) { clock_ms = 0u; smk_apc_clock_tick(); }
    }
}
static void cell(uint8_t n, uint8_t v, uint8_t ch) { apc_led_velocity[n] = v; apc_led_channel[n] = ch; apc_cell_flags[n] = 0u; }
int main(void)
{
    uint32_t t0, len, n;
    smk_apc_clock_start();
    run(500u);
    check(!tzr_rec && !tzr_loop_len, "nothing records: no recording, no loop length");
    /* a first recording: Loopy's row 1, column 1 (note 32) red on a blink channel, for 2 bars */
    cell(32u, 5u, 12u);
    run(20u);
    t0 = tzr_rec_t0;
    check(tzr_rec == 1u && tzr_rec_first == 1u && tzr_anchor == t0, "red and blinking: a first recording, the loop starts");
    run(2u * 96u * 21u - 20u);
    cell(32u, 96u, 0u);                                       /* it plays */
    run(400u);
    len = tzr_loop_len;
    check(!tzr_rec, "the clip plays: the recording ended (200 ms later)");
    check(len == 2u * 96u, "the first loop measured 2 bars");
    check(tzr_anchor == t0, "the loop starts where the first recording began");
    /* a second recording while a clip plays: the length stays */
    cell(33u, 5u, 12u);
    run(96u * 21u);
    check(tzr_rec == 1u && tzr_rec_first == 0u, "a recording beside a playing clip is not a first loop");
    cell(33u, 96u, 0u);
    run(400u);
    check(tzr_loop_len == len && tzr_anchor == t0, "it leaves the loop length and start alone");
    /* blinking but not red: queued, not recording */
    cell(34u, 37u, 12u);
    run(200u);
    check(!tzr_rec, "a blinking teal clip (queued) is not a recording");
    /* all clips empty or stopped: a new first recording measures again (1 bar) */
    cell(32u, 43u, 0u); cell(33u, 43u, 0u); cell(34u, 43u, 0u);
    cell(8u, 72u, 13u);                                       /* red (72) on a blink channel */
    run(20u);
    t0 = tzr_rec_t0;
    run(96u * 21u + 100u);
    cell(8u, 96u, 0u);
    run(400u);
    check(tzr_loop_len == 96u && tzr_anchor == t0, "a new first loop: 1 bar, the loop starts again");
    /* MIDI Start: the loop starts again from there */
    smk_apc_clock_start();
    check(tzr_anchor == tzr_ticks, "MIDI Start restarts the loop position");
    smk_apc_clock_position(8u);                               /* Song Position: 8 sixteenths in */
    check(tzr_ticks - tzr_anchor == 48u, "Song Position puts the loop 48 pulses in");
    /* 1.0.8: a white column that does not play (Loopy sends white, 3) is not a playing clip: a recording is a first
     * loop and is measured */
    tzr_loop_len = 0u;
    tzr_rec = tzr_rec_gone = 0u;
    for (n = 0; n < 40u; n++)
        cell(n, 0u, 0u);
    cell(39u, 3u, 0u);
    cell(31u, 3u, 0u);                                        /* the white column, rows 1 and 2 */
    cell(33u, 5u, 12u);
    run(20u);
    check(tzr_rec == 1u && tzr_rec_first == 1u, "white idle cells: the recording is a first loop");
    run(2u * 96u * 21u);
    cell(33u, 96u, 0u);
    run(400u);
    check(tzr_loop_len == 2u * 96u, "with a white column: the loop measured 2 bars");
    /* 1.0.8: no length yet and a clip plays: the recording still measures the loop */
    tzr_loop_len = 0u;
    cell(34u, 5u, 12u);                                       /* 33 plays (96) */
    run(20u);
    check(tzr_rec == 1u && tzr_rec_first == 1u, "no length yet: a recording beside a playing clip measures");
    run(96u * 21u);
    cell(34u, 96u, 0u);
    run(400u);
    check(tzr_loop_len == 96u, "it measured 1 bar");
    /* 1.0.8: Loopy's own flash (red, then off, each 100 ms, channel 0): the recording, and a first loop, begin where the
     * cell turned red. 1.0.19: a red cell is a recording at once (Loopy's recording is steady red): no wait for the
     * flash's second on */
    for (n = 0; n < 40u; n++)
        cell(n, 0u, 0u);
    tzr_loop_len = 0u;
    tzr_rec = tzr_rec_gone = 0u;
    {
        uint32_t red_at = tzr_ticks, k, seen = 0u;
        for (k = 0; k < 2u * 96u * 21u / 100u; k++) {          /* 2 bars of flashing */
            smk_apc_led_set(16u, 0u, (k & 1u) ? 0u : 5u);
            run(100u);
            if (tzr_rec && !seen)
                seen = k + 1u;
        }
        check(seen == 1u, "1.0.19: the flash shows as recording at once (its first red)");
        check(tzr_rec_t0 - red_at <= 1u && tzr_anchor - red_at <= 1u, "the recording and the loop begin at the first red");
        smk_apc_led_set(16u, 0u, 96u);                        /* it plays */
        run(600u);
        check(tzr_loop_len == 2u * 96u, "Loopy's flash: the loop measured 2 bars");
    }
    /* 1.0.19 (the owner's take of 22.12.2026): Loopy sends a clip that records as steady red, no flash, no blink channel.
     * The Keys clip (row 1, column 6: note 37) is idle purple (51), records red (5) for 2 bars, then plays (49). */
    for (n = 0; n < 40u; n++)
        cell(n, 0u, 0u);
    tzr_loop_len = 0u;
    tzr_rec = tzr_rec_gone = 0u;
    smk_apc_led_set(37u, 0u, 51u);
    run(100u);
    check(!tzr_rec, "1.0.19: an idle purple clip is not a recording");
    {
        uint32_t red_at = tzr_ticks;
        smk_apc_led_set(37u, 0u, 5u);
        run(20u);
        check(tzr_rec == 1u && tzr_rec_first == 1u && tzr_rec_t0 - red_at <= 1u,
              "1.0.19: steady red on a purple clip: a recording, at once");
        run(2u * 96u * 21u - 20u);
        smk_apc_led_set(37u, 0u, 49u);                        /* it plays, purple */
        run(400u);
        check(!tzr_rec && tzr_loop_len == 2u * 96u, "1.0.19: it plays: the recording ended, the loop measured 2 bars");
        check((tzr_has_clip >> 37) & 1u, "1.0.19: the Keys cell holds a clip");
        smk_apc_led_set(37u, 0u, 51u);                        /* it stops: Loopy's darkest shade, as an empty slot */
        run(100u);
        check((tzr_has_clip >> 37) & 1u, "1.0.19: stopped, it still holds a clip (its dot shows)");
        check(!((tzr_has_clip >> 36) & 1u), "1.0.19: a slot that never played holds none");
        smk_apc_led_set(37u, 0u, 0u);                         /* the cell goes dark */
        run(400u);
        check(!((tzr_has_clip >> 37) & 1u), "1.0.19: a dark cell holds no clip");
    }
    /* 1.0.19: in a red column (Loopy's idle shade of it is red, 7), red is the colour of a clip that plays: no recording */
    tzr_rec = tzr_rec_gone = 0u;
    smk_apc_led_set(38u, 0u, 7u);
    run(100u);
    smk_apc_led_set(38u, 0u, 5u);
    run(200u);
    check(!tzr_rec, "1.0.19: a red column's clip that plays (steady red) is not a recording");
    smk_apc_led_set(38u, 0u, 7u);
    run(100u);
    smk_apc_led_set(36u, 0u, 15u);                            /* a yellow column (idle 15) beside it */
    run(100u);
    smk_apc_led_set(36u, 0u, 5u);
    run(20u);
    check(tzr_rec == 1u, "1.0.19: red in a yellow column: a recording");
    smk_apc_led_set(36u, 0u, 15u);
    run(400u);
    /* the CC toast and map */
    tzr_toast_set(TZR_TOAST_KNOB, 2u, 104u, 87u, 0u);
    check(tzr_toast == TZR_TOAST_KNOB && tzr_toast_cc == 104u && tzr_toast_until - fm1_ms == 1500u,
          "a knob move: the toast for 1.5 s");
    tzr_toast_set(TZR_TOAST_MAP, 0u, 0u, 0u, 1u);
    check(tzr_toast == TZR_TOAST_MAP && tzr_toast_until - fm1_ms == 2500u, "a bank tap: the CC map for 2.5 s");
    printf("tzr-loopy-rec: %d fail(s)\n", failures);
    return failures ? 1 : 0;
}
