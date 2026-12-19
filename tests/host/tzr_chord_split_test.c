/* SPDX-License-Identifier: GPL-3.0-only */
/* LOOP.Y Flow 1.0.8: in Loopy mode, CHORD plays chords on the lowest octave of the keybed only (C3-B3, keys 0-11);
 * the keys above it play one note each, for a solo, in the scale when SCALE is on. The real clip keybed code
 * (main_fm1.c ck_key_notes) through the clip knob harness (tests/host/smk_clip_knob_test.sh --extract-only). */
#define main clip_knob_regression_main
#include "smk_clip_knob_test.c"
#undef main

static int split_fails;
static void split_check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    split_fails += !ok;
}
static uint32_t notes(uint32_t k, uint8_t *o) { memset(o, 0, CK_MAXN); return ck_key_notes(k, o); }
int main(void)
{
    uint8_t o[CK_MAXN];
    uint32_t n, k, bad;
    memset(&ck, 0, sizeof ck);
    memset(&proj.set, 0, sizeof proj.set);
    proj.set.ck_ch = 2;
    proj.set.ck_chord = 0;                                 /* MAJ */
    ck.on = CK_M_CHORD;
    n = notes(0u, o);
    split_check(n == 3u && o[0] == 48u && o[1] == 52u && o[2] == 55u, "CHORD, C3 (the lowest key): C major, 48 52 55");
    n = notes(11u, o);
    split_check(n == 3u && o[0] == 59u, "CHORD, B3 (key 11, the last of the octave): a chord on 59");
    n = notes(12u, o);
    split_check(n == 1u && o[0] == 60u, "CHORD, C4 (key 12): one note, 60");
    for (k = 12u, bad = 0u; k < CK_NKEY; k++)
        bad += notes(k, o) != 1u || o[0] != 48u + k;
    split_check(!bad, "CHORD: every key from C4 up plays its own note");
    ck.on = CK_M_CHORD | CK_M_SCALE;                       /* C MAJOR, NEAR */
    proj.set.ck_scale = 0;
    proj.set.ck_root = 0;
    proj.set.ck_snap = 0;
    n = notes(1u, o);
    split_check(n == 3u, "CHORD + SCALE, C#3: a chord (snapped into the scale)");
    n = notes(13u, o);
    split_check(n == 1u && (o[0] == 60u || o[0] == 62u), "CHORD + SCALE, C#4: one note, snapped into C major");
    ck.on = 0;
    n = notes(0u, o);
    split_check(n == 1u && o[0] == 48u, "no CHORD: the lowest key plays one note, as before");
    ck_oct = 1;
    ck.on = CK_M_CHORD;
    n = notes(0u, o);
    split_check(n == 3u && o[0] == 60u, "OCTAVE +1: the lowest octave still plays chords, an octave up");
    n = notes(12u, o);
    split_check(n == 1u && o[0] == 72u, "OCTAVE +1: C4's key plays one note, 72");
    ck_oct = 0;
    printf("tzr-chord-split: %d fail(s)\n", split_fails);
    return split_fails ? 1 : 0;
}
