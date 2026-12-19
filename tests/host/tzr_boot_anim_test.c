/* SPDX-License-Identifier: GPL-3.0-only */
/* LOOP.Y Flow 1.0.8: the boot flower draws in (gfx.c tzr_flower, tzr_flower_frame; main_fm1.c draws the frames
 * for about 1.2 s). Its last frame is the still flower of 1.0.7, pixel for pixel; the first shows almost nothing;
 * petal i comes at 70 i ms; a frame changes only the flower's square. PNGs of the frames in the given folder. */
#define main simulator_main
#include "../../host/x0x_host.c"
#undef main

static int failures;
static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    failures += !ok;
}
static uint16_t px(int x, int y) { return swap16(fb[y * 240 + x]); }
/* the still flower of 1.0.7 (its own rule: the arcs 3/4 and 1/2 by the signs of du and dp) */
static uint16_t still_px(int x, int y)
{
    static const uint16_t FC[8] = {RGB(255, 93, 108), RGB(255, 154, 61), RGB(255, 210, 63), RGB(155, 225, 93),
                                   RGB(46, 216, 182), RGB(61, 165, 255), RGB(139, 108, 255), RGB(242, 92, 211)};
    static const int8_t UX[8] = {0, 45, 64, 45, 0, -45, -64, -45};
    static const int8_t UY[8] = {-64, -45, 0, 45, 64, 45, 0, -45};
    int32_t dx = x - 120, dy = y - 74, best = -1, i;
    uint32_t c = 0;
    if (dx * dx + dy * dy <= 30)
        return RGB(244, 241, 234);
    if (dx * dx + dy * dy <= 42)
        return RGB(122, 120, 117);
    for (i = 0; i < 8; i++) {
        int32_t vx = x - (120 + UX[i] * 31 / 64), vy = y - (74 + UY[i] * 31 / 64);
        int32_t r2 = vx * vx + vy * vy, du, dp, bright, edge, score;
        uint32_t k;
        if (r2 < 272 || r2 > 552)
            continue;
        edge = r2 < 306 || r2 > 506;
        du = vx * UX[i] + vy * UY[i];
        dp = vy * UX[i] - vx * UY[i];
        bright = (i & 1) ? dp >= 0 : !(du >= 0 && dp < 0);
        score = (bright ? 2 : 0) + (edge ? 0 : 1);
        if (score < best)
            continue;
        k = FC[i];
        if (!bright)
            k = (k >> 2) & 0x39E7u;
        if (edge)
            k = (k >> 1) & 0x7BEFu;
        best = score;
        c = k;
    }
    return best >= 0 ? (uint16_t)c : C_BLACK;
}
/* pixels of the flower's square that are not black */
static int lit(void)
{
    int x, y, n = 0;
    for (y = 18; y < 131; y++)
        for (x = 64; x < 177; x++)
            n += px(x, y) != C_BLACK;
    return n;
}
int main(int argc, char **argv)
{
    const char *out = argc > 1 ? argv[1] : "build/host/tzr-boot";
    char path[512];
    uint32_t t;
    int x, y, bad, n0, n1, n2, prev, grows = 1, outside = 0;
    boot();
    memset(fb, 0, sizeof fb);
    lcd_fill(0, 0, 240, 240, C_BLACK);
    draw_boot_screen(0);                                  /* the first frame and the text under it */
    n0 = lit();
    for (y = 0, bad = 0; y < 240; y++)                    /* the text: LOOP.Y FLOW, By TzR Flows, the model */
        for (x = 0; x < 240; x++)
            bad += y >= 136 && px(x, y) != C_BLACK;
    check(bad > 0, "the boot screen has its text under the flower");
    static uint16_t text[104 * 240];                      /* the text area: a frame must not touch it */
    memcpy(text, &fb[136 * 240], sizeof text);
    snprintf(path, sizeof path, "%s/frame-0000.png", out);
    png_write(path);
    prev = n0;
    for (t = 30; t <= 960; t += 30) {
        tzr_flower_frame(t);
        n1 = lit();
        grows &= n1 >= prev;
        prev = n1;
        snprintf(path, sizeof path, "%s/frame-%04u.png", out, (unsigned)t);
        png_write(path);
    }
    outside = memcmp(text, &fb[136 * 240], sizeof text) != 0;
    check(!outside, "the frames do not touch the text under the flower");
    check(grows, "each frame shows at least as much of the flower as the one before");
    tzr_flower_frame(70);
    n1 = lit();
    tzr_flower_frame(TZR_FL_T);
    n2 = lit();
    check(n0 < n2 / 4 && n0 < n1 && n1 < n2 / 3, "the first frame shows little; at 70 ms more; the end shows all");
    for (y = 18, bad = 0; y < 131; y++)
        for (x = 64; x < 177; x++)
            bad += px(x, y) != still_px(x, y);
    if (bad) {
        int shown = 0;
        printf("  n0 %d n1 %d n2 %d, %d pixels differ\n", n0, n1, n2, bad);
        for (y = 18; y < 131 && shown < 6; y++)
            for (x = 64; x < 177 && shown < 6; x++)
                if (px(x, y) != still_px(x, y)) {
                    printf("  (%d,%d) got %04X want %04X\n", x, y, px(x, y), still_px(x, y));
                    shown++;
                }
    }
    check(bad == 0, "the last frame is the still flower of 1.0.7, pixel for pixel");
    tzr_flower_frame(5000);
    for (y = 18, bad = 0; y < 131; y++)
        for (x = 64; x < 177; x++)
            bad += px(x, y) != still_px(x, y);
    check(bad == 0, "after the end it stays the still flower");
    {   /* petal 4 (the bottom one) is not there before 280 ms, and petal 0's arc has started by then */
        tzr_flower_frame(279);
        check(px(120, 74 + 31) == C_BLACK || px(120, 74 + 31 + 20) == C_BLACK, "petal 4 is not there at 279 ms");
    }
    printf("tzr-boot-anim: %d fail(s), frames in %s\n", failures, out);
    return failures ? 1 : 0;
}
