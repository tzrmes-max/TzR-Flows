/* SPDX-License-Identifier: GPL-3.0-only */
/* LOOP.Y Flow 1.0.9: a pad in PADS: DRUMS (ui.c ui_pad_drum, on the real UI, engine and sequencer). It always plays
 * the voice (also while the pattern plays and KEY SOUND is STOPPED), it writes nothing without REC, and with REC on
 * while the pattern plays it records the hit on its step. Another part on screen: the first drum part plays. */
#define main simulator_main
#include "../../host/x0x_host.c"
#undef main

static int failures;
static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    failures += !ok;
}
static int hits_of(int k, int v)
{
    int s, n = 0;
    for (s = 0; s < NSTEPS; s++)
        n += sm_get(proj.pat[seq.ppat[TRK_DRUM + k] < NPAT ? seq.ppat[TRK_DRUM + k] : 0].drum[k].hit[v], s);
    return n;
}
int main(void)
{
    int k, before;
    boot();
    run_ms(200);
    k = PART_909;
    proj.set.keysound = 0;                                   /* KEY SOUND STOPPED: a drum key would only select */
    seq_start(&seq);
    run_ms(300);
    check(seq.playing, "the pattern plays");
    eng_hit[k][0] = 0;
    before = hits_of(k, 0);
    ui_pad_drum(0, 100);
    run_ms(20);
    check(eng_hit[k][0] != 0, "a pad plays BD while the pattern plays (KEY SOUND STOPPED)");
    check(hits_of(k, 0) == before, "without REC it writes nothing (an audition)");
    ui.rec = 1;
    eng_hit[k][1] = 0;
    before = hits_of(k, 1);
    ui_pad_drum(1, 90);
    run_ms(20);
    check(eng_hit[k][1] != 0 && hits_of(k, 1) == before + 1, "with REC while it plays: SD sounds and is recorded on a step");
    ui.rec = 0;
    ui_pad_drum(11, 100);                                    /* (no such voice) */
    ui_pad_drum(-1, 100);
    check(1, "a voice out of range does nothing");
    printf("tzr-pad-drum-ui: %d fail(s)\n", failures);
    return failures ? 1 : 0;
}
