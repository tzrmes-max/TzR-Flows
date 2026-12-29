/* SPDX-License-Identifier: GPL-3.0-only */
/* LOOP.Y Flow 1.0.21: CHORD's FOLLOW (app/smk_clip_keys.h ck_notes_f). The chords in B minor as the owner asked
 * for them, the chords without FOLLOW unchanged, and every note of every chord inside 0..127: each of the 30 chords
 * in each of the 24 scales and 12 roots, on each chord key (C3-B3) and keybed octave (-3..+3), snap NEAR and FILTER,
 * inversions 0-3, FOLLOW off and on. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#define CK_FN __attribute__((unused))
#include "app/smk_clip_keys.h"
static int fails, checks;
static void same(const char *what, const uint8_t *got, uint32_t n, const uint8_t *want, uint32_t wn)
{
    uint32_t i, ok = n == wn;
    for (i = 0; ok && i < n; i++)
        ok = got[i] == want[i];
    checks++;
    if (!ok) {
        fails++;
        printf("FAIL %s:", what);
        for (i = 0; i < n; i++)
            printf(" %u", got[i]);
        printf("\n");
    }
}
int main(void)
{
    uint8_t out[CK_MAXN + 1], ref[CK_MAXN + 1];
    uint32_t bm = ck_mask(1, 11), n, r, i;      /* B minor */
    int32_t sc, ty, key, oct;
    uint32_t root, snap, inv, f;
    static const uint8_t e_min[] = {52, 55, 59}, cs_dim[] = {61, 64, 67}, d_maj[] = {62, 66, 69},
                         b_m7[] = {59, 62, 66, 69}, e_maj[] = {52, 56, 59};
    n = ck_notes_f(52, bm, 1, 0, 0, 1, out); same("MAJ on E in B minor, FOLLOW: E G B", out, n, e_min, 3);
    n = ck_notes_f(61, bm, 1, 0, 0, 1, out); same("MAJ on C#, FOLLOW: C# E G", out, n, cs_dim, 3);
    n = ck_notes_f(62, bm, 1, 0, 0, 1, out); same("MAJ on D, FOLLOW: D F# A", out, n, d_maj, 3);
    n = ck_notes_f(59, bm, 1, 6, 0, 1, out); same("MAJ7 on B, FOLLOW: B D F# A", out, n, b_m7, 4);
    n = ck_notes_f(52, bm, 1, 0, 0, 0, out); same("MAJ on E, no FOLLOW: E G# B", out, n, e_maj, 3);
    for (sc = 0; sc < (int32_t)CK_NSCALE; sc++)
        for (root = 0; root < 12u; root++) {
            uint32_t m = ck_mask((uint32_t)sc, root);
            for (ty = 0; ty < (int32_t)CK_NCHORD; ty++)
                for (oct = -3; oct <= 3; oct++)
                    for (key = 0; key < 12; key++)
                        for (snap = 1; snap <= 2u; snap++)
                            for (inv = 0; inv <= 3u; inv++) {
                                uint32_t note = (uint32_t)(48 + 12 * oct + key);
                                r = ck_notes(note, m, snap, ty, inv, ref);
                                n = ck_notes_f(note, m, snap, ty, inv, 0u, out);
                                same("no FOLLOW = ck_notes", out, n, ref, r);
                                for (f = 0; f <= 1u; f++) {
                                    n = ck_notes_f(note, m, snap, ty, inv, f, out);
                                    checks++;
                                    for (i = 0; i < n; i++)
                                        if (out[i] > 127u || (f && !ck_in(m, out[i]))) {
                                            fails++;
                                            printf("FAIL scale %d root %u chord %d note %u inv %u follow %u: %u\n",
                                                   sc, root, ty, note, inv, f, out[i]);
                                            break;
                                        }
                                }
                            }
        }
    printf("ck_follow: %d checks, %d failures\n", checks, fails);
    return fails != 0;
}
