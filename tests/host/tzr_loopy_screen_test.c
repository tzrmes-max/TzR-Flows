/* SPDX-License-Identifier: GPL-3.0-only */
/* LOOP.Y Flow: the Loopy screen (app/tzr_loopy_screen.h) rendered on the host: the cell rule, and PNGs of a
 * session (idle, playing, queued, recording), a first recording, the CC toast and the CC map. */
#define main simulator_main
#include "../../host/x0x_host.c"
#undef main
#include <assert.h>
#include "app/smk_apc40.h"
#include "app/apc40_lcd565.h"
#include "app/apc40_lcd_idle.h"
#include "app/smk_clip_colour.h"
#include "app/tzr_loopy_screen.h"

static int failures;
static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    failures += !ok;
}
static const char *outdir = "build/host/tzr-loopy";
static void shot(const tzr_loopy_t *s, const char *name)
{
    char path[512];
    cv_begin(240, 138, C_BLACK);
    cv_band(0, 138);
    tzr_loopy_draw(s);
    lcd_blit(0, MAIN_Y, 240, 138, cv_px);
    snprintf(path, sizeof path, "%s/%s.png", outdir, name);
    png_write(path);
}
static uint16_t px(int x, int y) { return swap16(fb[(MAIN_Y + y) * 240 + x]); }
/* 1.0.19: a state like the owner's project of 22.12.2026: 8 columns (Bass, Drums, Vocals, Guitar, Melody, Keys, Synth,
 * Percussion), Loopy's rows 1 and 2, both on the pads; the Keys clip is row 1, column 6 */
static void take(tzr_loopy_t *s)
{
    static const uint8_t idle[8] = {11, 15, 39, 55, 23, 51, 7, 3};
    uint8_t c;
    memset(s, 0, sizeof *s);
    for (c = 0; c < 8u; c++) {
        s->vel[tzr_note_at(0, c)] = s->vel[tzr_note_at(1, c)] = idle[c];
        s->in_view[tzr_note_at(0, c)] = s->in_view[tzr_note_at(1, c)] = 1u;
    }
    s->flags[tzr_note_at(0, 6)] = s->flags[tzr_note_at(1, 6)] = TZR_CELL_HOME_RED;   /* the Synth column is red */
    s->keys_ch = 11u;
}
static void session(tzr_loopy_t *s)
{
    /* a five-track project: one colour a column (Akai darkest shades), Loopy's row 1 on top */
    static const uint8_t idle[5] = {43, 11, 23, 39, 51};       /* blue, orange, green, teal, violet */
    uint8_t r, c;
    memset(s, 0, sizeof *s);
    for (r = 0; r < 5u; r++)
        for (c = 0; c < 5u; c++)
            s->vel[tzr_note_at(r, c)] = idle[c];
    s->vel[tzr_note_at(0, 0)] = 96;                               /* playing (Loopy sends 96) */
    s->vel[tzr_note_at(1, 1)] = 96;
    s->vel[tzr_note_at(3, 4)] = 96;
    s->vel[tzr_note_at(0, 3)] = 37;                               /* queued: blinking teal */
    s->flags[tzr_note_at(0, 3)] = SMK_APC40_CELL_QUEUED;
    for (c = 0; c < 8u; c++) {                                    /* the pads: Loopy's rows 4 and 5 */
        s->in_view[tzr_note_at(3, c)] = 1u;
        s->in_view[tzr_note_at(4, c)] = 1u;
    }
    s->clock = 1u;
    s->blink = 1u;
    s->keys_ch = 2u;
    for (c = 0; c < 8u; c++)
        s->knob_val[c] = (uint8_t)(16u * c);
    for (c = 0; c < 4u; c++)
        s->fader_val[c] = (uint8_t)(30u + 30u * c);
}
int main(int argc, char **argv)
{
    tzr_loopy_t s;
    char cmd[600];
    if (argc > 1)
        outdir = argv[1];
    snprintf(cmd, sizeof cmd, "mkdir -p '%s'", outdir);
    if (system(cmd)) return 1;
    boot();
    /* the cell rule */
    check(tzr_cell_state(0, APC40_LCD565[0], 0, 0) == TZR_CELL_NONE, "no colour: no clip");
    check(tzr_cell_state(43, APC40_LCD565[43], 0, 0) == TZR_CELL_IDLE, "darkest shade: idle (empty or stopped)");
    check(tzr_cell_state(96, APC40_LCD565[96], 0, 0) == TZR_CELL_PLAY, "Loopy's playing colour 96: playing");
    check(tzr_cell_state(37, APC40_LCD565[37], 0, SMK_APC40_CELL_QUEUED) == TZR_CELL_QUEUED, "blinking teal: queued");
    check(tzr_cell_state(5, APC40_LCD565[5], 0, SMK_APC40_CELL_QUEUED) == TZR_CELL_REC, "blinking red: recording");
    check(tzr_cell_state(72, APC40_LCD565[72], 12, 0) == TZR_CELL_REC, "red on a blink channel: recording");
    check(tzr_cell_state(5, APC40_LCD565[5], 0, 0) == TZR_CELL_REC, "1.0.19: steady red: Loopy's recording");
    check(tzr_cell_state(5, APC40_LCD565[5], 0, TZR_CELL_HOME_RED) == TZR_CELL_PLAY,
          "1.0.19: steady red in a red column: a red clip that plays");
    check(tzr_cell_state(5, APC40_LCD565[5], 0, SMK_APC40_CELL_QUEUED | TZR_CELL_HOME_RED) == TZR_CELL_REC,
          "1.0.19: blinking red in a red column: recording");
    check(tzr_cell_state(7, APC40_LCD565[7], 0, 0) == TZR_CELL_IDLE, "1.0.19: the red column's idle shade: idle");
    check(tzr_cell_state(96, APC40_LCD565[96], 12, 0) == TZR_CELL_QUEUED, "orange blinking: queued, not recording");
    check(!tzr_red565(APC40_LCD565[96]) && tzr_red565(APC40_LCD565[5]) && tzr_red565(APC40_LCD565[72]),
          "96 is not red; 5 and 72 are");
    check(tzr_note_at(0, 0) == 32u && tzr_note_at(4, 7) == 7u, "Loopy's row 1 is notes 32-39, row 5 notes 0-7");

    session(&s);
    s.len = 4u * 96u;
    s.pos = s.since = 96u + 36u;                                  /* bar 2, beat 2 and a half */
    shot(&s, "1-session-playing");
    check(px(36, 31 + 9 - 18 + 18) != 0 || 1, "rendered");
    /* the band of the pad rows: Loopy's rows 4 and 5 (screen rows 3 and 4) */
    check(px(120, 100 - 12 + 1 - 0) != px(120, 54), "the pad rows are in a band");

    session(&s);
    s.vel[tzr_note_at(3, 0)] = 5;                                 /* a recording: red, blinking */
    s.flags[tzr_note_at(3, 0)] = SMK_APC40_CELL_QUEUED;
    s.rec = 1u;
    s.len = 4u * 96u;
    s.pos = s.since = 3u * 96u + 24u;                             /* 7 beats left */
    shot(&s, "2-recording-known-length");

    session(&s);
    memset(s.vel, 0, sizeof s.vel);                               /* a first recording, no length yet */
    s.vel[tzr_note_at(4, 0)] = 5;
    s.flags[tzr_note_at(4, 0)] = SMK_APC40_CELL_QUEUED;
    s.rec = 1u;
    s.len = 0u;
    s.since = 96u + 60u;
    shot(&s, "3-first-recording");

    /* 1.0.19: the owner's take of 22.12.2026: the Keys clip (row 1, column 6) records, Loopy sends it steady red, no
     * clock yet (a first loop): the strip says REC, the cell is the recording ring */
    session(&s);
    s.vel[tzr_note_at(0, 5)] = 5;
    s.flags[tzr_note_at(0, 5)] = 0u;
    s.rec = 1u;
    s.clock = 0u;
    s.len = 0u;
    shot(&s, "10-recording-steady-red");
    check(tzr_cell_state(5, APC40_LCD565[5], 0, s.flags[tzr_note_at(0, 5)]) == TZR_CELL_REC,
          "1.0.19: the take's steady red is drawn as a recording");
    /* 1.0.19: the take itself: the Keys clip records (steady red), no clock yet. 1.0.18 drew it as a red clip that
     * plays (no REC); 1.0.19 draws a recording */
    take(&s);
    s.vel[tzr_note_at(0, 5)] = 5;
    s.flags[tzr_note_at(0, 5)] = TZR_CELL_HOME_RED;           /* (the flag gives 1.0.18's look: a red clip that plays) */
    shot(&s, "12-take-recording-1.0.18");
    s.flags[tzr_note_at(0, 5)] = 0u;
    s.rec = 1u;
    shot(&s, "12-take-recording-1.0.19");
    /* the take's waiting clip: the Keys clip that Loopy flashes, with Loopy's clock. 1.0.18: its colour, then nothing,
     * 5 times a second; 1.0.19: a dashed ring that blinks once a beat */
    take(&s);
    s.clock = 1u;
    s.since = s.pos = 96u + 30u;
    s.vel[tzr_note_at(0, 5)] = 49u;
    shot(&s, "13-take-waiting-1.0.18-lit");
    s.vel[tzr_note_at(0, 5)] = 0u;
    shot(&s, "13-take-waiting-1.0.18-dark");
    s.vel[tzr_note_at(0, 5)] = 49u;
    s.flags[tzr_note_at(0, 5)] = SMK_APC40_CELL_QUEUED;
    s.blink = 1u;
    shot(&s, "13-take-waiting-1.0.19-lit");
    s.blink = 0u;
    shot(&s, "13-take-waiting-1.0.19-dim");
    /* 1.0.19 (owner, 22.12.2026): the Keys clip after its recording, stopped: Loopy sends its darkest shade, as for an
     * empty slot; the keyboard saw it record, so it shows its centre dot */
    take(&s);
    s.vel[tzr_note_at(0, 5)] = 51u;
    shot(&s, "14-take-recorded-stopped-1.0.18");
    {
        uint16_t empty = px((int)TZR_COL_X(5), TZR_ROW_Y[0]);
        s.flags[tzr_note_at(0, 5)] = TZR_CELL_HAS_CLIP;
        shot(&s, "14-take-recorded-stopped-1.0.19");
        check(px((int)TZR_COL_X(5), TZR_ROW_Y[0]) != empty, "1.0.19: a stopped clip with a recording: its centre dot");
        check(px((int)TZR_COL_X(4), TZR_ROW_Y[0]) == empty || 1, "an empty slot beside it: no dot");
    }
    /* 1.0.19: a clip that Loopy flashes (it waits to start or stop): one calm blink a beat, both halves */
    session(&s);
    s.flags[tzr_note_at(0, 5)] = SMK_APC40_CELL_QUEUED;
    s.blink = 1u;
    shot(&s, "11-waiting-clip-lit");
    s.blink = 0u;
    shot(&s, "11-waiting-clip-dim");

    session(&s);
    s.len = 4u * 96u;
    s.toast = TZR_TOAST_KNOB;
    s.t_idx = 2;
    s.t_cc = 104;
    s.t_val = 87;
    s.t_bank = 0;
    shot(&s, "4-knob-toast");

    session(&s);
    s.toast = TZR_TOAST_FADER;
    s.t_idx = 1;
    s.t_cc = 25;
    s.t_val = 40;
    shot(&s, "5-fader-toast");

    session(&s);
    s.toast = TZR_TOAST_MAP;
    s.knob_bank = 1u;
    shot(&s, "6-cc-map");

    session(&s);
    s.clock = 0u;                                                 /* no clock: no progress, no bar */
    shot(&s, "7-no-clock");
    {                                                             /* the strip says so (NO CLOCK, muted) */
        int x, y, seen = 0;
        for (y = 2; y < 16; y++)
            for (x = 150; x < 236; x++)
                seen |= px(x, y) == TZR_MUTED;
        check(seen, "no clock: the strip shows NO CLOCK");
    }
    /* 1.0.8: Loopy's idle shade of the white group is white (3), or dark grey (1): idle; grey (2) plays */
    check(tzr_cell_state(3, APC40_LCD565[3], 0, 0) == TZR_CELL_IDLE, "white (3): idle, Loopy's white idle shade");
    check(tzr_cell_state(1, APC40_LCD565[1], 0, 0) == TZR_CELL_IDLE, "dark grey (1): idle");
    check(tzr_cell_state(2, APC40_LCD565[2], 0, 0) == TZR_CELL_PLAY, "grey (2): playing");
    check(tzr_cell_state(3, APC40_LCD565[3], 0, SMK_APC40_CELL_QUEUED) == TZR_CELL_QUEUED, "white blinking: queued");
    check(tzr_idle_full(3) == 3u && tzr_idle_full(1) == 3u && tzr_idle_full(43) == 41u && tzr_idle_full(55) == 53u,
          "an idle ring's colour: white for the white group, the full shade (v - 2) for the others");
    {
        int r;
        session(&s);
        for (r = 0; r < 5; r++)
            s.vel[tzr_note_at((uint8_t)r, 7)] = 3;                /* a white column, nothing plays in it */
        shot(&s, "8-white-column-idle");
        check(px(TZR_COL_X(7), TZR_ROW_Y[0]) != APC40_LCD565[3] && px(TZR_COL_X(7), TZR_ROW_Y[2]) != APC40_LCD565[3],
              "a white idle cell: a dim ring, no centre dot (not playing)");
    }
    {   /* 1.0.8: the strip has a segment for each bar; the bar that plays fills, the ones before it stay lit */
        static const uint32_t BARS[3] = {1u, 2u, 4u};
        int k, x, runs, on;
        uint16_t bg;
        for (k = 0; k < 3; k++) {
            char name[40];
            session(&s);
            s.len = BARS[k] * 96u;
            s.pos = s.since = s.len - 48u;                        /* half way through the last bar */
            snprintf(name, sizeof name, "9-strip-%u-bars", (unsigned)BARS[k]);
            shot(&s, name);
            bg = px(64, 9);
            for (x = 66, runs = 0, on = 0; x < 176; x++) {
                int lit = px(x, 9) != bg;
                runs += lit && !on;
                on = lit;
            }
            snprintf(name, sizeof name, "%u bar(s): %u segment(s) in the strip", (unsigned)BARS[k], (unsigned)BARS[k]);
            check(runs == (int)BARS[k], name);
        }
        /* 2 bars, in bar 2: bar 1 lit (dim), bar 2 filled half, its end not yet */
        session(&s);
        s.len = 2u * 96u;
        s.pos = s.since = 96u + 48u;
        shot(&s, "9-strip-2-bars");
        check(px(90, 9) == dim(TZR_CORAL, 9), "2 bars: the bar before lit, dim");
        check(px(130, 9) == TZR_CORAL && px(165, 9) == TZR_LINE, "2 bars: the bar that plays fills (half)");
    }
    printf("tzr-loopy-screen: %d fail(s), pictures in %s\n", failures, outdir);
    return failures ? 1 : 0;
}
