/* SPDX-License-Identifier: GPL-3.0-only */
/* LOOP.Y Flow: the drum machine screen (ui.c draw_drum) rendered on the host: each instrument in its family's
 * colour, the selected row, the step that plays now, the accents. PNGs of the 909 playing and stopped. */
#define main simulator_main
#include "../../host/x0x_host.c"
#undef main
#include <assert.h>

static int failures;
static const char *outdir = "build/host/tzr-drums";
static void check(int ok, const char *what) { printf("%s %s\n", ok ? "PASS" : "FAIL", what); failures += !ok; }
static uint16_t px(int x, int y) { return swap16(fb[y * 240 + x]); }
static void render(const char *name)
{
    char path[1024];
    draw_header();
    draw_main();
    snprintf(path, sizeof path, "%s/%s.png", outdir, name);
    png_write(path);
}
static void put(pattern_t *pt, int part, int voice, const char *steps)   /* 'x' a hit, 'X' a hit and an accent */
{
    int s;
    for (s = 0; s < 16 && steps[s]; s++) {
        if (steps[s] == '.')
            continue;
        sm_set(pt->drum[part].hit[voice], s);
        if (steps[s] == 'X')
            sm_set(pt->drum[part].accent, s);
    }
}
int main(int argc, char **argv)
{
    char cmd[600];
    pattern_t *pt;
    int p;
    if (argc > 1) outdir = argv[1];
    snprintf(cmd, sizeof cmd, "mkdir -p '%s'", outdir);
    if (system(cmd)) return 1;
    boot();
    for (p = 0; p < NPAT; ++p) pattern_init(&proj.pat[p], 1u, 2u);
    seq_init(&seq, proj.pat);
    ui_init();
    ui.part = PART_909;
    set_view(V_SEQ);
    pt = cur_pat();
    memset(pt->drum[PART_909].hit, 0, sizeof pt->drum[PART_909].hit);
    memset(pt->drum[PART_909].accent, 0, sizeof pt->drum[PART_909].accent);
    pt->drum[PART_909].len = 16;
    put(pt, PART_909, 0, "X...x...X...x...");   /* BD */
    put(pt, PART_909, 1, "....x.......x..x");   /* SD */
    put(pt, PART_909, 2, "..............x.");   /* LT */
    put(pt, PART_909, 3, ".............x..");   /* MT */
    put(pt, PART_909, 5, "...x......x.....");   /* RS */
    put(pt, PART_909, 6, "....x.......x...");   /* CP */
    put(pt, PART_909, 7, "x.x.x.x.x.x.x.x.");   /* CH */
    put(pt, PART_909, 8, "..x...x...x...x.");   /* OH */
    put(pt, PART_909, 9, "x...............");   /* CR */
    ui.sel[PART_909] = 1;                         /* SD selected */
    seq.playing = 0;
    now_ms += 1000; ui.frame = 0;
    render("1-drums-stopped");
    /* the BD row's name (row 0, x 13) is coral, the selected SD row has its chip */
    {
        int y = MAIN_Y + 1 + 5, xs;
        uint16_t coral = RGB(255, 93, 108), orange = RGB(255, 154, 61);
        int coral_seen = 0, chip = 0;
        for (xs = 4; xs < 22; xs++) {
            coral_seen |= px(xs, y) == coral;
            chip |= px(xs, MAIN_Y + 1 + 11 + 1) == orange;
        }
        check(coral_seen, "BD: its name in coral (it has steps)");
        check(chip, "SD selected: an orange chip");
        check(px(col_x(0) + 5, MAIN_Y + 1 + 4) == coral || px(col_x(0) + 5, MAIN_Y + 1 + 4) == blend(coral, RGB(7, 8, 11), 5),
              "BD step 1: a block in coral (softer: not the selected row)");
    }
    seq.playing = 1;
    eng_step[TRK_DRUM + PART_909] = 4;            /* step 5 plays */
    render("2-drums-playing-step5");
    check(px(col_x(4) + 6, MAIN_Y + 1 + 11 + 4) == C_WHITE, "the hit that plays now has a white mark");
    seq.playing = 0;
    printf("tzr-drum-screen: %d fail(s), pictures in %s\n", failures, outdir);
    return failures ? 1 : 0;
}
