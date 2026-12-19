/* SPDX-License-Identifier: GPL-3.0-only */
/* LOOP.Y Flow 1.0.12 (owner 19.12.2026): GLO > KEYS + SCREEN > KNOB SENS, how far a knob detent moves a value.
 *   0 FINE    one step a detent, however quick the turn
 *   1 NORMAL  DnBOX's own knobs: one step a detent, a quick spin up to 8 (ui.c accel)
 *   2 FAST    two steps a detent, a quick spin up to 16 (the default)
 *   3 MAX     four steps a detent, a quick spin up to 16 (32 on a range over 150)
 * It sets Loopy mode's CC knobs (main_fm1.c tzr_knob_cc) and the drum machine's value knobs (ui.c accel). A range
 * of 24 or less, a list and the SELECT knob (the tempo) stay as DnBOX has them. Not saved: power-on is FAST.
 * run: quick detents in a row (fewer than 4: no spin yet); dt: ms per detent; range: the value's largest step. */
#ifndef TZR_KNOB_SENS_H
#define TZR_KNOB_SENS_H

#include <stdint.h>

enum { TZR_KSENS_FINE, TZR_KSENS_NORMAL, TZR_KSENS_FAST, TZR_KSENS_MAX, TZR_KSENS_N };

static inline uint32_t tzr_ksens_mult(uint32_t ks, uint32_t run, uint32_t dt, int range)
{
    uint32_t b, m, cap;
    if (range <= 24 || ks == TZR_KSENS_FINE)
        return 1u;
    b = ks >= TZR_KSENS_MAX ? 4u : ks == TZR_KSENS_FAST ? 2u : 1u;
    if (range < 100 && b > 2u)
        b = 2u;
    if (run < 4u)
        return b;                                    /* a few clicks, however quick: b each */
    m = dt < 12u ? 8u : dt < 25u ? 5u : dt < 45u ? 3u : 1u;
    if (range < 100 && m > 3u)
        m = 3u;
    if (range > 150 && m > 1u)
        m *= 2u;
    if (b == 1u)
        return m;                                    /* NORMAL: exactly DnBOX's acceleration */
    m *= b;
    cap = range > 150 ? 32u : 16u;
    return m > cap ? cap : m;
}

/* the knob banks' CCs in Loopy mode (main_fm1.c tzr_knob_cc, the CC map of tzr_loopy_screen.h), swapped in 1.0.12
 * (owner 19.12.2026): bank A (at power-on, the KNOB BANK light off) CC 110-117, bank B (a KNOB BANK tap, the light
 * on) CC 102-109. 1.0.1-1.0.11: A 102-109, B 110-117. */
#define TZR_KNOB_CC0(bank) ((bank) ? 102u : 110u)

/* quick detents in a row: a detent within 60 ms of the last adds to the run, a slower one starts it again */
static inline uint8_t tzr_ksens_run(uint8_t run, uint32_t dt, uint32_t a)
{
    return (uint8_t)(dt < 60u ? (run + a > 255u ? 255u : run + a) : a);
}

#endif
