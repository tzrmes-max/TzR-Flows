/* SPDX-License-Identifier: GPL-3.0-only */
/* LOOP.Y Flow TZR-DRM-01: a black key sends its own MIDI note (engine.c tzr_drum_key_midi). When REC records it on a
 * step that did not play yet on this pass, that step sounds nothing for it (the key sounded it) and, now, sends no
 * MIDI note for it either (seq_rec_skip_midi): Loopy gets the hit once. A hit from external MIDI (seq_rec_skip)
 * keeps DnBOX's way: the step sends its note on that pass. The next pass plays and sends it as any step. */
#include <stdio.h>
#include <string.h>
#include "../../firmware/src/seq/sequencer.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL "); } else printf("PASS "); printf(__VA_ARGS__); printf("\n"); } while (0)
enum { E_DRUM, E_MIDI };
typedef struct { uint32_t t; int kind, a, b, c; } ev_t;
static ev_t evs[20000];
static int nev;
static uint32_t now;
static void log_ev(int k, int a, int b, int c) { if (nev < 20000) evs[nev++] = (ev_t){now, k, a, b, c}; }
static int s_drum(void *x, int k, int v, float vel) { (void)x; (void)vel; log_ev(E_DRUM, k * 100 + v, 0, 0); return 1; }
static int s_on(void *x, int p, int n, int acc, int sl, int velocity) { (void)x; (void)p; (void)n; (void)acc; (void)sl; (void)velocity; return 1; }
static void s_off(void *x, int p) { (void)x; (void)p; }
static void s_brk(void *x, int s16, int bar, float spb, int en) { (void)x; (void)s16; (void)bar; (void)spb; (void)en; }
static void s_brkstop(void *x) { (void)x; }
static void s_midi(void *x, uint8_t st, uint8_t d1, uint8_t d2) { (void)x; log_ev(E_MIDI, st, d1, d2); }
static const seq_sink_t SINK = {s_drum, s_on, s_off, s_brk, s_brkstop, s_midi, 0, 0, 0};
static seq_t S;
static pattern_t P[NPAT];

static void run(uint32_t samples)
{
    while (samples) {
        uint32_t n = samples < 256 ? samples : 256;
        seq_advance(&S, 0, &SINK);
        while (n) {
            uint32_t k = seq_until_event(&S, n);
            now += k;
            seq_advance(&S, k, &SINK);
            n -= k;
            samples -= k;
        }
    }
}
static int count(int kind, int a, int b, int from, int to)
{
    int i, n = 0;
    for (i = from; i < to && i < nev; i++)
        if (evs[i].kind == kind && evs[i].a == a && (b < 0 || evs[i].b == b) && (kind != E_MIDI || evs[i].c))
            n++;
    return n;
}
static int first_drum(int a)
{
    int i;
    for (i = 0; i < nev; i++)
        if (evs[i].kind == E_DRUM && evs[i].a == a)
            return i;
    return -1;
}
/* one try: record voice 3 of the 909 20 ms before step 5, by a key (midi_sent) or by external MIDI */
static void one(int midi_sent)
{
    double L = 44100.0 * 60.0 / 120.0 / 4.0;                  /* a 1/16 at 120 BPM, in samples */
    int i, st, bar0, bar1, end, note = GM_DRUM[0][3];
    uint32_t t0;
    for (i = 0; i < NPAT; i++)
        pattern_init(&P[i], 0x100 + i, 0x200 + i);
    seq_init(&S, P);
    S.send_clock = 0;
    S.clk_src = SEQ_CLK_INT;
    S.bpm = 120.0f;
    S.send_notes = 1;
    S.ch[0] = 9;
    nev = 0;
    now = 0;
    memset(P[0].drum[0].hit, 0, sizeof P[0].drum[0].hit);
    memset(P[0].drum[0].accent, 0, sizeof P[0].drum[0].accent);
    P[0].drum[0].len = 16;
    P[0].drum[0].hit[0][0] = 0xFFFFu;                         /* BD on each step: the step times */
    seq_start(&S);
    run(256);
    i = first_drum(0);
    t0 = i >= 0 ? evs[i].t : 0;
    run(t0 + (uint32_t)(4 * L - 20 * 44.1) - now);           /* 20 ms before step 5 */
    st = seq_rec_step(&S, 0);
    sm_set(P[0].drum[0].hit[3], st);                          /* as ui.c drum_rec_write */
    if (midi_sent)
        seq_rec_skip_midi(&S, 0, st, 3);
    else
        seq_rec_skip(&S, 0, st, 3);
    bar0 = nev;
    run(t0 + (uint32_t)(16 * L - 441.0) - now);              /* to 10 ms before the next bar */
    bar1 = nev;
    run(t0 + (uint32_t)(32 * L - 441.0) - now);              /* the next bar */
    end = nev;
    CHECK(st == 4, "%s: the hit is on step 5 (%d)", midi_sent ? "key" : "external MIDI", st + 1);
    CHECK(count(E_DRUM, 3, -1, bar0, bar1) == 0, "%s: its step does not sound it again on this pass",
          midi_sent ? "key" : "external MIDI");
    if (midi_sent)
        CHECK(count(E_MIDI, 0x99, note, bar0, bar1) == 0, "key: its step sends no second note on this pass (Loopy "
              "gets the key's note only)");
    else
        CHECK(count(E_MIDI, 0x99, note, bar0, bar1) == 1, "external MIDI: its step sends the note on this pass "
              "(as DnBOX)");
    CHECK(count(E_DRUM, 3, -1, bar1, end) == 1 && count(E_MIDI, 0x99, note, bar1, end) == 1,
          "%s: the next pass plays it and sends its note once", midi_sent ? "key" : "external MIDI");
    CHECK(count(E_MIDI, 0x99, GM_DRUM[0][0], bar0, bar1) >= 11, "%s: the BD steps send their notes as before",
          midi_sent ? "key" : "external MIDI");
}
int main(void)
{
    one(1);
    one(0);
    printf("tzr-drum-rec-midi: %d fail(s)\n", fails);
    return fails ? 1 : 0;
}
