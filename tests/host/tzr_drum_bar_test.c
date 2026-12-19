/* SPDX-License-Identifier: GPL-3.0-only */
/* LOOP.Y Flow 1.0.9: the drum screen's bar and panel in the Loopy screen's style, and the MIDI monitor, rendered by
 * the real UI (ui.c draw_header, draw_knobs, draw_main) on the SMK-37 host harness (smc_ui_test.c). The bar: the part
 * on a coral pill, P and the pattern, the tempo, INT or EXT. The panel: its title, PADS: STEPS or PADS: DRUMS, the
 * knobs as rings, the MIDI OUT line. GLO > MIDI + CLOCK > MIDI MONITOR over the view; PATCH closes it. PNGs of each. */
#define SMC_UI_MAIN tzr_drum_bar_unused_main
#include "smc_ui_test.c"

static int fails;
static void ok(int c, const char *what) { printf("%s %s\n", c ? "PASS" : "FAIL", what); fails += !c; }
static uint16_t px(int x, int y) { return swap16(fb[y * 240 + x]); }
static int count(int x0, int y0, int x1, int y1, uint16_t c)   /* pixels of colour c in [x0,x1) x [y0,y1) */
{
    int n = 0;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++)
            n += px(x, y) == c;
    return n;
}
static uint32_t pk(uint32_t cable, uint32_t st, uint32_t d1, uint32_t d2)
{
    uint32_t cin = st >= 0xF0u ? 0xFu : st >> 4;
    return cable << 4 | cin | st << 8 | d1 << 16 | d2 << 24;
}
static void frames(int n) { while (n--) { now_ms += 20; ui_frame(); } }
int main(void)
{
    setup(V_SEQ, PART_909);
    frames(3);
    shot("drum-bar");
    ok(count(3, 2, 100, 17, TZR_CORAL) > 250, "the bar: the part on a coral pill");
    ok(px(120, HDR_H - 1) == TZR_LINE && px(150, 1) == TZR_BG, "the bar: the Loopy screen's dark ground and its line");
    ok(count(200, 2, 220, 17, TZR_MUTED) > 10, "the bar: INT (no clock comes)");
    ok(count(180, KNOB_Y + 2, 235, KNOB_Y + 14, TZR_MUTED) > 20, "the panel: PADS: STEPS");
    ok(px(120, KNOB_Y + 20) == TZR_BAND, "the panel: the knobs' band");
    ok(count(10, KNOB_Y + 23, 34, KNOB_Y + 48, TZR_CORAL) > 20, "the panel: LENGTH as a coral ring");
    ok(px(230, KNOB_Y + 69) == RGB(12, 15, 22), "the panel: the MIDI OUT line where the hints were");
    tzr_pad_drums = 1;
    tzr_mon_put(pk(1, 0x90u | seq.ch[PART_909], 36, 100));   /* on the 909's channel: its drums */
    tzr_mon_put(pk(1, 0x90u | seq.ch[PART_909], 42, 70));
    frames(2);
    shot("drum-bar-pads");
    ok(count(150, KNOB_Y + 2, 235, KNOB_Y + 14, RGB(255, 210, 63)) > 20, "the panel: PADS: DRUMS in yellow");
    ok(count(52, KNOB_Y + 62, 236, KNOB_Y + 77, RGB(61, 165, 255)) > 20 &&
       count(52, KNOB_Y + 62, 236, KNOB_Y + 77, TZR_CORAL) > 20, "the MIDI line: CH 42 in blue, BD 36 in coral");
    tzr_pad_drums = 0;
    run_action(ACT_MIDIMON, 0);
    ok(ui.overlay == O_MON && ui.view == V_SEQ, "MIDI MONITOR: over the screen it came from");
    frames(2);
    shot("drum-monitor");
    ok(count(6, MAIN_Y + 2, 100, MAIN_Y + 16, TZR_TXT) > 60, "the monitor: its title");
    ok(count(6, MAIN_Y + 19, 32, MAIN_Y + 47, TZR_CORAL) > 20, "the monitor: OUT on the two rows");
    ok(count(0, KNOB_Y + 1, 240, 240, TZR_BAND) > 1000, "the monitor: the drum panel stays under it");
    button_tap(B_HOME);
    frames(2);
    ok(ui.overlay == O_NONE && ui.view == V_SEQ, "PATCH closes it");
    setup(V_SEQ, PART_303A);
    frames(2);
    ok(count(3, 2, 100, 17, TZR_CORAL) < 50, "a bass part's SEQ keeps DnBOX's bar");
    printf("tzr-drum-bar: %d fail(s)\n", fails);
    return fails != 0;
}
