/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Kerem Kilic (Ellic Studio)
 * Tzr Flows port to DnBOX (X0X37): Copyright (C) 2026 Tzuri Mesika */
/* Tzr Flows: MIDI OUT on the SMK-37's TRS jack (the jack has no MIDI IN). The UART is hal/smk_trs_uart.h (UART1 TX
 * on PC7, 31250 baud; its registers come from an analysis of the stock firmware and are not yet confirmed on a
 * unit). The ring and the tick come from fm1-base device/midi_trs_out.c.
 *
 * What the jack sends:
 *   - clip mode: the keybed's notes on the CLIP KEYS channel, after SCALE, CHORD and ARP, and its All Notes Off
 *     (main_fm1.c ck_send and ck_q_run). The APC40 traffic to Loopy (pads, knobs, faders) stays off the jack.
 *   - outside clip mode: what X0X sends to USB (plat_fm1.c plat_midi_out: NOTES OUT and CLOCK OUT). LOOP.Y Flow:
 *     with the sequencer's own USB port (X0X_SEQ_PORT) it plays in clip mode too, so the jack gets it there as well.
 *   - always: an incoming MIDI Clock, Start, Continue and Stop from USB or Bluetooth (engine.c midi_in), so the
 *     gear on the jack follows Loopy's tempo.
 *
 * A 128-byte ring, drained one byte a tick from the 10 kHz TIMER5 ISR (smk_trs_tick; a byte takes 0.32 ms on the
 * wire). It never waits: a byte the UART has not taken in TRS_STUCK_TICKS is dropped, and after TRS_STUCK_MAX of
 * those in a row the jack goes quiet until the next start (a UART that does not answer never stalls the tick).
 * Every message carries its status byte (no running status); real-time bytes go as they come. */

#ifndef X0X_TRS_OUT
#define X0X_TRS_OUT BOARD_SMK37
#endif

#if X0X_TRS_OUT
#if !BOARD_SMK37
#error "X0X_TRS_OUT: the TRS MIDI OUT on PC7 is the SMK-37's (on the FM-1, PC7 is the LCD chip select)"
#endif
#include "smk_trs_uart.h"

#define TRS_RING 128u                                        /* a power of two */
#define TRS_STUCK_TICKS 30u                                  /* 3 ms: a byte should take 0.32 ms */
#define TRS_STUCK_MAX 4u
static volatile uint8_t trs_ring[TRS_RING];
static volatile uint32_t trs_w, trs_r;
static uint32_t trs_bytes, trs_drops;                        /* sent; not queued (the ring full) or abandoned */
static uint8_t trs_wait, trs_stuck, trs_off;

static void smk_trs_init(void)                               /* before TIMER5 starts */
{
    smk_trs_uart_init();
    trs_w = trs_r = 0;
    trs_wait = trs_stuck = trs_off = 0;
}

/* a USB-MIDI packet's byte count from its CIN; 0: not for the jack (SysEx, a status that does not fit its CIN,
 * a data byte with bit 7) */
static uint32_t trs_len(uint32_t pkt)
{
    uint32_t cin = pkt & 0xFu, st = (pkt >> 8) & 0xFFu, n;
    if (cin >= 8u && cin <= 14u) {                           /* channel voice */
        if (st >> 4 != cin)
            return 0u;
        n = cin == 12u || cin == 13u ? 2u : 3u;
    } else if (cin == 15u) {                                 /* a single byte: real time only */
        return st >= 0xF8u && st != 0xF9u && st != 0xFDu ? 1u : 0u;
    } else if (cin == 2u) {                                  /* MTC quarter frame, song select */
        if (st != 0xF1u && st != 0xF3u)
            return 0u;
        n = 2u;
    } else if (cin == 3u) {                                  /* song position */
        if (st != 0xF2u)
            return 0u;
        n = 3u;
    } else {
        return 0u;
    }
    if ((pkt >> 16) & 0x80u || (n == 3u && (pkt >> 24) & 0x80u))
        return 0u;
    return n;
}

/* one packet into the ring, whole or not at all; from any context (IRQs off around the write) */
static void smk_trs_put(uint32_t pkt)
{
    uint32_t n = trs_len(pkt), i, f;
    if (!n || trs_off)
        return;
    f = irq_save();
    if (TRS_RING - (trs_w - trs_r) < n) {
        trs_drops++;
    } else {
        for (i = 0; i < n; i++)
            trs_ring[(trs_w + i) & (TRS_RING - 1u)] = (uint8_t)(pkt >> (8u * (i + 1u)));
        RING_PUBLISH();
        trs_w += n;
    }
    irq_restore(f);
}

/* TIMER5, 10 kHz: one byte if the UART took the last one */
static void smk_trs_tick(void)
{
    if (trs_r == trs_w)
        return;
    if (!smk_trs_uart_ready()) {
        if (++trs_wait < TRS_STUCK_TICKS)
            return;
        trs_wait = 0;                                        /* the UART never took it: the byte goes, and */
        trs_drops++;                                         /* after a few the jack is given up */
        trs_r++;
        if (++trs_stuck >= TRS_STUCK_MAX)
            trs_off = 1;
        return;
    }
    smk_trs_uart_byte(trs_ring[trs_r & (TRS_RING - 1u)]);
    trs_r++;
    trs_bytes++;
    trs_wait = 0;
    trs_stuck = 0;
}

/* engine.c midi_in: an incoming Clock, Start, Continue or Stop goes on to the jack */
void smk_trs_rt(uint32_t st)
{
    if (st == 0xF8u || (st >= 0xFAu && st <= 0xFCu))
        smk_trs_put(0x0Fu | (st & 0xFFu) << 8);
}
#else
static inline void smk_trs_init(void) {}
static inline void smk_trs_put(uint32_t pkt) { (void)pkt; }
static inline void smk_trs_tick(void) {}
void smk_trs_rt(uint32_t st) { (void)st; }
#endif
