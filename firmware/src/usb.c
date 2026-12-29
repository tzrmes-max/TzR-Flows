/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* USB full-speed device on USB0: a class-compliant USB-MIDI interface.
 * All SIE traffic happens in usb_poll(), called from the TIMER5 ISR at 2 kHz,
 * so INDEX is never shared and no USB IRQ is needed. MIDI in goes to a ring
 * the audio ISR drains; MIDI out comes from a ring the audio ISR fills.
 * SysEx F0 22 24 35 7D F7 (soft key) asks the main loop to enter UBOOT.
 * VID 0x1209 / PID 0x0001 is the pid.codes test id.
 * FELUCCA_CDC=1 adds a CDC-ACM serial function (IAD composite: EP2 notify,
 * EP3 bulk data) for the console in console.c.
 * FELUCCA_UAC=1 adds a USB audio input (UAC1, class compliant; ported from Felucca 1.0): the master
 * output as 16-bit stereo at 44.1 kHz on an isochronous asynchronous IN endpoint (EP4), so a
 * computer can record the FM-1 over the cable. The audio ISR fills a ring (uac_render_start,
 * uac_tap); uac_service sends one packet per USB frame from the TIMER5 ISR, nested in the render
 * too (main_fm1.c). The update loader leaves it off: MIDI only. */
#include "../hal/fm1_usb.h"   /* registers; relative, so the loader and the host tests find it too */
#ifndef FELUCCA_CDC
#define FELUCCA_CDC 0
#endif
#ifndef FELUCCA_UAC
#define FELUCCA_UAC 0
#endif
/* LOOP.Y Flow: a second USB MIDI port (cable 1, "LOOP.Y Drums") for the sequencer's notes and clock. Cable 0
 * ("LOOP.Y Control") keeps the APC40 traffic for Loopy. The update loader keeps one port. */
#if defined(FELUCCA_LOADER) || !defined(X0X_SEQ_PORT)
#undef X0X_SEQ_PORT
#define X0X_SEQ_PORT 0
#endif
#if BOARD_SMK37 && !defined(FELUCCA_LOADER)
#include "app/engine.h"       /* x0x.c includes USB before the engine; never import it in the loader */
extern void smk_apc_host_seen(void);
extern void smk_apc_host_lost(void);
extern uint8_t smk_apc_usb_event(uint32_t pkt);
extern void smk_apc_usb_tick(void);
extern void smk_apc_usb_link(uint8_t up);
extern void smk_apc_host_generic(uint8_t ble);
extern void smk_inlog(uint32_t src, uint32_t pkt);   /* a76: the inbound recorder (main_fm1.c) */
#endif
enum { S_FADDR = 0, S_POWER = 1, S_INTRTX1 = 2, S_INTRTX2 = 3, S_INTRRX1 = 4, S_INTRRX2 = 5, S_INTRUSB = 6,
       S_INTRTX1E = 7, S_INTRTX2E = 8, S_INTRRX1E = 9, S_INTRRX2E = 10, S_INTRUSBE = 11, S_FRAME1 = 12,
       S_FRAME2 = 13, S_INDEX = 14,
       S_TXMAXP = 16, S_CSR0 = 17, S_TXCSR1 = 17, S_TXCSR2 = 18, S_RXMAXP = 19, S_RXCSR1 = 20, S_RXCSR2 = 21,
       S_COUNT0 = 22, S_RXCOUNT1 = 22, S_RXCOUNT2 = 23 };

static uint8_t ep0buf[64 + 4] __attribute__((aligned(4)));
static uint8_t ep1tx[64] __attribute__((aligned(4)));
static uint8_t ep1rx[64 + 4] __attribute__((aligned(4)));
#if FELUCCA_CDC
static uint8_t ep2tx[8] __attribute__((aligned(4)));
static uint8_t ep3tx[64] __attribute__((aligned(4)));
static uint8_t ep3rx[64 + 4] __attribute__((aligned(4)));
/* serial rings: in = host -> console (ISR writes), out = console -> host (ISR reads) */
#define CI_N 256u
#define CO_N 2048u
static uint8_t cdc_in[CI_N], cdc_out[CO_N];
static volatile uint32_t ci_w, ci_r, co_w, co_r;
static struct {
    uint8_t line[7];             /* line coding: just stored and echoed back */
    volatile uint8_t dtr;        /* host has the port open */
    uint8_t e0_rx;               /* SET_LINE_CODING data stage pending */
    uint8_t rx_pend;             /* EP3 OUT packet seen, not yet taken (the ring was full) */
    uint32_t rx_pkts, tx_pkts;
} cdc = {{0x00, 0xC2, 0x01, 0x00, 0, 0, 8}};   /* 115200 8N1 */
#endif

#if FELUCCA_UAC
/* USB audio input. The FM-1's I2S clock is its own (~44,145 Hz on X0X, measured), not the host's
 * 44,100. Felucca sends what its ring holds, 44 or 45 frames a 1 ms packet and a frame more or less
 * to hold the ring's fill, so the host sees a device running at 44,145: a recorder is happy, but an
 * app passing the input straight to an output (Hosting AU) has two clocks and no drift correction,
 * and drops or repeats a little every few seconds. X0X resamples instead (cubic, in uac_tap) and
 * sends exactly the 44.1 pattern: to the host the FM-1 runs at its own USB clock.
 * The fill is taken just before each 256-frame block goes in (the ring's low point: a half adds two
 * blocks back to back, every 11.6 ms), the lowest over UA_WIN blocks (~190 ms) is steered to UA_MID
 * by the resampler's step, proportional plus a learned trim (the clocks' drift). */
#define UA_N 1536u               /* ring, frames (16-bit L | R << 16); indices 0..UA_N-1, one slot kept free:
                                  * a half adds 512 (2048 until the USB audio output needed RAM) */
#define UA_HALF 256u             /* frames one engine_render adds (main_fm1.c REND_FRAMES; two per half) */
#define UA_PRIME 460u            /* silence ahead of the first render: UA_MID and the most it can take */
#define UA_MID 200               /* the window's lowest fill, steered here: a busy bar's renders swing the
                                  * low point by ~200 frames (measured), and latency is cheap for a recorder */
#define UA_WIN 32u               /* renders per window (~185 packets) */
#define UA_MAXF 46u              /* frames in the largest packet */
#define UAC_MAXP (UA_MAXF * 4u)
#define UAC_RATE 44100u
_Static_assert(UA_PRIME + 4u * UA_HALF + UA_MAXF < UA_N, "the ring holds a start, two renders and a packet");
static uint32_t ua_ring[UA_N];
static volatile uint32_t ua_w, ua_r;    /* indices, 0..UA_N-1 */
static inline uint32_t ua_fill(uint32_t w, uint32_t r) { return w >= r ? w - r : w + UA_N - r; }
static uint32_t ep4tx[2][UA_MAXF] __attribute__((aligned(4)));   /* alternate: the DMA may still read the last */
/* USB audio output (host -> SMK, EP4 OUT adaptive): the host sends its 44.1 pattern by its USB clock;
 * the TIMER5 side puts the frames in uo_ring, the audio ISR reads them with a cubic resampler whose
 * step holds the ring's fill (taken at each half's start, its high point) at UO_MID, and adds them to
 * the master output after the MASTER volume (the host's own volume sets the level) and after the USB
 * input's tap (no loop back to the host). Engine DSP is not touched. */
#define UO_N 1024u               /* ring, frames (16-bit L | R << 16); a power of two (RAM: the input ring gave 2 KiB) */
#define UO_MID 760               /* fill at a half's start, steered here: a half takes 512 */
#define UO_LOW 540u              /* below this at a half's start: re-prime (silence until UO_MID) */
static uint32_t uo_ring[UO_N];
static volatile uint32_t uo_w, uo_r;
static uint32_t ep4rx[UA_MAXF + 1u] __attribute__((aligned(4)));
static struct {
    volatile uint8_t alt;        /* 1 = the host plays to us */
    uint8_t go;                  /* primed: the audio ISR reads the ring */
    float step, trim, pos;       /* resampler: ring frames per output frame, learned drift, phase */
    float h[8];                  /* the last four ring frames, L R interleaved, oldest first */
    uint32_t pkts, frames, underruns, overruns, starts;
} uo;
_Static_assert(UO_MID + 4u * UA_MAXF < UO_N && UO_LOW > 2u * UA_HALF, "the out ring holds the target, a half fits");
static uint8_t ep4_k;
static struct {
    volatile uint8_t alt;        /* streaming interface setting: 1 = the host records */
    volatile uint8_t go;         /* the ring is primed: the consumer reads it (0: silence packets) */
    volatile uint8_t flowing;    /* the host takes our packets (it may set alt 1 well before it reads) */
    uint8_t queued;              /* a packet was queued since the stream (re)started */
    uint8_t feed;                /* this render feeds the ring (sampled when it starts) */
    uint8_t wait;                /* polls the queued packet has waited */
    uint8_t e0_rx;               /* SET_CUR sampling frequency: data stage pending */
    volatile uint32_t fill_min;  /* the lowest fill over the last window (just before a block went in) */
    uint32_t win_min, win_n;     /* the window so far */
    float rs_step, rs_trim;      /* the resampler: input frames per output frame; its learned drift */
    float rs_pos;                /* the next output's place after the second-newest input frame */
    float rs_h[8];               /* the last four input frames, L R interleaved, oldest first */
    uint32_t acc;                /* 44.1 frames per ms: 0.1 frame steps */
    uint32_t last;               /* the last frame sent, repeated on an underrun */
    uint32_t starts, pkts, frames;               /* frames in packets sent from the ring */
    uint32_t underruns, overruns, missed;        /* glitches: ring empty (repeat), ring full (drop), no packet ready */
    uint32_t stalls;                             /* the host stopped reading for > 20 ms (alt still 1) */

    uint32_t fill_lo, fill_hi;                   /* range of fill_min since the stream started */
    uint32_t windows;

} uac;
#endif

static struct {
    uint8_t up, config, pend_addr, has_pend_addr, e0_tx, e0_zlp;
    const uint8_t *e0_src;
    uint16_t e0_left;
    uint32_t resets, setups, rx_pkts, tx_pkts, sof_seen, timeouts, no_sof;
    uint32_t suspends, max_gap, retries, frame_stalls;
#if BOARD_SMK37 && !defined(FELUCCA_LOADER)
    volatile uint32_t ota_refused; /* completed live OTA/UBOOT requests dropped, never deferred */
#endif
    uint16_t frame, frame_same;  /* last SOF frame number and how long it has not moved (x 10 ms) */
    uint8_t detached;            /* usb_detach() was called: no retry */
    volatile uint8_t suspended;  /* bus idle > 3 ms (unplugged or host asleep): the UI hides "USB" */
    uint8_t last_setup[8];
    uint8_t sysex[64];
    uint8_t sx_len, sx_on;
    volatile uint8_t uboot_req;
    volatile uint8_t ota_req;    /* F0 22 24 35 7F F7: M-UPGRADE upgrade command (FELUCCA_OTA) */
} usb;

#if FELUCCA_OTA
/* M-UPGRADE SysEx (ota.c): one received frame at a time (7-bit bytes between
 * F0 and F7; frames arriving while one is pending are dropped, the host
 * retries), and a TX ring of SysEx event packets sent before any MIDI. */
static uint8_t sx_frame[640];
static uint32_t sx_pos;
static volatile uint32_t sx_frame_len;
static volatile uint8_t sx_ready, sx_collect, sx_busy;
#define SXQ 64u
static uint32_t sx_out_q[SXQ];
static volatile uint32_t so_w, so_r;
#endif

/* MIDI rings: 4-byte USB-MIDI event packets */
#define MQ 64u
static uint32_t midi_in_q[MQ], midi_out_q[MQ];
static volatile uint32_t mi_w, mi_r, mo_w, mo_r;
/* Latest-request input epoch: cuts retire every queued tag; accepted payload
 * writes become fresh. This follows packets through compaction, not cursors. */
#ifndef FELUCCA_LOADER
static uint8_t mi_fresh[MQ];
static uint32_t mi_epoch = 1u;
#endif

/* CIN 8, or CIN 9 with velocity 0 — a release that must not stick a live Note On. */
static int midi_pkt_is_note_off(uint32_t pkt)
{
    uint32_t cin = pkt & 0xFu;
    return cin == 8u || (cin == 9u && ((pkt >> 24) & 0x7Fu) == 0u);
}
#define midi_in_is_note_off midi_pkt_is_note_off

/* USB-MIDI single-byte realtime transport (CIN 0xF): Start/Continue/Stop.
 * Under a CC flood these must displace disposable events — a dropped Stop
 * leaves the sequencer playing (sticky transport). Clock/SPP are not kept. */
static int midi_pkt_is_rt_transport(uint32_t pkt)
{
    uint32_t st;
    if ((pkt & 0xFu) != 0xFu)
        return 0;
    st = (pkt >> 8) & 0xFFu;
    return st == 0xFAu || st == 0xFBu || st == 0xFCu;
}

/* MID-15 link-end marker: only source cable bits, no MIDI event payload. */
static int midi_pkt_is_link_end(uint32_t pkt)
{
    return !(pkt & ~0x30u);
}

static int midi_pkt_is_keep(uint32_t pkt)
{
    return midi_pkt_is_note_off(pkt) || midi_pkt_is_rt_transport(pkt) || midi_pkt_is_link_end(pkt);
}

/* Mackie faders and wheels use CIN 0xE. Bends may displace CCs, but remain
 * disposable when a Note Off or transport event needs a full ring slot. */
static int midi_pkt_is_pitch_bend(uint32_t pkt)
{
    return (pkt & 0xFu) == 0xEu;
}

/* When a MIDI ring is full, displace a CC first, then any non-keep.
 * Pitch Bend coalesces its newest cable/channel value or replaces a CC.
 * Append the protected event after retained events: replacing a CC in place
 * could send Note Off before its queued Note On, or reverse Start/Stop.
 * TIMER5 owns ingress and drains egress; exclude it while moving live slots.
 * The loader polls USB with IRQs off and has no concurrent consumer. */
static int midi_ring_put_note_off(uint32_t *q, volatile uint32_t *w, volatile uint32_t *r,
                                  uint32_t pkt)
{
#ifndef FELUCCA_LOADER
    uint32_t irq = fm1_irq_mask_save(FM1_IRQ_TIMER5);
    uint8_t *fresh = q == midi_in_q ? mi_fresh : 0;
#else
    uint8_t *fresh = 0;
#endif
    uint32_t i, pass, ww = *w, rr = *r;
    int accepted = 0;
    if (ww - rr < MQ) {
        q[ww % MQ] = pkt;
        if (fresh)
            fresh[ww % MQ] = 1u;
        RING_PUBLISH();
        *w = ww + 1u;
        accepted = 1;
        goto done;
    }
    if (midi_pkt_is_pitch_bend(pkt)) {
        /* Update the newest matching bend, so an older queued value cannot
         * follow it. The input ring shares cables as well as channels. */
        for (i = ww; i != rr;) {
            uint32_t p = q[(--i) % MQ];
            if (midi_pkt_is_pitch_bend(p) && !((p ^ pkt) & 0xFF0u)) {
                q[i % MQ] = pkt;
                if (fresh)
                    fresh[i % MQ] = 1u;
                RING_PUBLISH();
                accepted = 1;
                goto done;
            }
        }
        for (i = rr; i != ww; i++) {
            if ((q[i % MQ] & 0xFu) == 0xBu) {
                q[i % MQ] = pkt;
                if (fresh)
                    fresh[i % MQ] = 1u;
                RING_PUBLISH();
                accepted = 1;
                goto done;
            }
        }
        goto done;
    }
    if (!midi_pkt_is_keep(pkt))
        goto done;
    for (pass = 0; pass < 2u; pass++) {
        for (i = rr; i != ww; i++) {
            uint32_t p = q[i % MQ];
            if (midi_pkt_is_keep(p))
                continue;
            if (pass == 0u && (p & 0xFu) != 0xBu)
                continue;
            for (; i + 1u != ww; i++) {
                q[i % MQ] = q[(i + 1u) % MQ];
                if (fresh)
                    fresh[i % MQ] = fresh[(i + 1u) % MQ];
            }
            q[i % MQ] = pkt;
            if (fresh)
                fresh[i % MQ] = 1u;
            RING_PUBLISH();
            accepted = 1;
            goto done;
        }
    }
done:
#ifndef FELUCCA_LOADER
    fm1_irq_mask_restore(FM1_IRQ_TIMER5, irq);
#endif
    return accepted;
}

/* Enqueue into midi_in_q. CC floods may drop; preserve releases/transport and
 * link ends, and retain Pitch Bend under a CC flood. */
static int midi_in_put(uint32_t pkt)
{
    return midi_ring_put_note_off(midi_in_q, &mi_w, &mi_r, pkt);
}

#if BOARD_SMK37 && !defined(FELUCCA_LOADER) && TZR_MON_ON
void tzr_mon_put(uint32_t pkt);                     /* LOOP.Y Flow 1.0.9: the MIDI monitor (app/ui.c) */
#define TZR_MON_PUT(pkt) tzr_mon_put(pkt)
#endif
static void midi_out_event(uint32_t pkt)            /* from the audio ISR */
{
    if (!usb.config)
        return;
#ifdef TZR_MON_PUT
    TZR_MON_PUT(pkt);
#endif
    /* Outbound mirror: do not strand a release or fader bend under a CC flood. */
    (void)midi_ring_put_note_off(midi_out_q, &mo_w, &mo_r, pkt);
}
void midi_send_note(uint32_t note, uint32_t vel)
{
    uint32_t on = vel != 0u;
    uint32_t status = on ? 0x90u : 0x80u;
    uint32_t cin = on ? 0x09u : 0x08u;
    midi_out_event(cin | (status << 8) | ((note & 0x7Fu) << 16) | ((on ? vel : 0x7Fu) << 24));
}

/* Send a complete SysEx message through the same USB-MIDI event queue as notes.
 * This is used for Universal Device Inquiry and the APC40 mkII introduction handshake.
 * Returns 0 on enqueue, -1 on bad args / no config, -2 when the whole message will
 * not fit (never partial — receiver would lose framing). */
static int midi_send_sysex(const uint8_t *msg, uint32_t len)
{
    uint32_t i = 0, packets = (len + 2u) / 3u;
    if (!usb.config || !len || len > sizeof usb.sysex)
        return -1;
#if FELUCCA_OTA
    /* Keep protocol replies in the dedicated SysEx ring so sequencer note events
     * cannot split a message. Do not join an in-progress OTA SysEx frame. */
    if (sx_busy || so_w - so_r + packets > SXQ)
        return -2;
    sx_busy = 1;
    while (i < len) {
        uint32_t left = len - i, n = left >= 3u ? 3u : left;
        uint32_t cin = n == 3u && left > 3u ? 4u : n == 1u ? 5u : n == 2u ? 6u : 7u;
        uint32_t pkt = cin | ((uint32_t)msg[i] << 8);
        if (n > 1u) pkt |= (uint32_t)msg[i + 1u] << 16;
        if (n > 2u) pkt |= (uint32_t)msg[i + 2u] << 24;
        sx_out_q[so_w % SXQ] = pkt;
        RING_PUBLISH();
        so_w++;
        i += n;
    }
    sx_busy = 0;
#else
    if (mo_w - mo_r + packets > MQ)
        return -2;
    while (i < len) {
        uint32_t left = len - i, n = left >= 3u ? 3u : left;
        uint32_t cin = n == 3u && left > 3u ? 4u : n == 1u ? 5u : n == 2u ? 6u : 7u;
        uint32_t pkt = cin | ((uint32_t)msg[i] << 8);
        if (n > 1u) pkt |= (uint32_t)msg[i + 1u] << 16;
        if (n > 2u) pkt |= (uint32_t)msg[i + 2u] << 24;
        /* Capacity for the whole message was checked above; write packets directly so
         * the per-packet queue check cannot truncate this SysEx message. */
        midi_out_q[mo_w % MQ] = pkt;
        RING_PUBLISH();
        mo_w++;
        i += n;
    }
#endif
    return 0;
}

/* Sticky APC handshake replies (mirror ble_sx_reply): TIMER5 must not wait on a
 * full SXQ/MQ, but a refused Device Inquiry / intro must retry once space frees. */
static uint8_t usb_sx_reply, usb_sx_ch;

static void usb_sx_answer(void)
{
    uint8_t m[35];
    uint32_t i, n;
    if (!usb_sx_reply || !usb.config)
        return;
    for (i = 0; i < sizeof m; i++)
        m[i] = 0;
    if (usb_sx_reply == 1u) {
        /* Universal identity response: Akai (47), APC40 mkII (29), 25 bytes of data. */
        static const uint8_t tail[25] = {
            0x01, 0x02, 0x00, 0x00, /* firmware version 1.2 */
            0x7F,                   /* SysEx device ID */
            0, 0, 0, 0,             /* serial reserved */
            0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 /* manufacturing data */
        };
        m[0] = 0xF0; m[1] = 0x7E; m[2] = usb_sx_ch; m[3] = 0x06; m[4] = 0x02;
        m[5] = 0x47; m[6] = 0x29; m[7] = 0x00; m[8] = 0x19;
        for (i = 0; i < sizeof tail; i++)
            m[9u + i] = tail[i];
        m[34] = 0xF7;
        n = 35u;
    } else {
        /* Type 0x61 reports the nine fader/slider values. The SMK has no APC faders
         * with the same semantics, so initialize them at zero; clip LEDs are host-driven. */
        m[0] = 0xF0; m[1] = 0x47; m[2] = 0x7F; m[3] = 0x29; m[4] = 0x61; m[5] = 0x00; m[6] = 0x09;
        m[16] = 0xF7;
        n = 17u;
    }
    /* -2 = ring full: keep sticky and retry from ep1_tx. Other results clear. */
    if (midi_send_sysex(m, n) != -2)
        usb_sx_reply = 0;
}

static void apc40_device_inquiry(uint8_t channel)
{
    usb_sx_ch = channel;
    usb_sx_reply = 1u;
    usb_sx_answer();
}

static void apc40_introduction_reply(void)
{
    usb_sx_reply = 2u;
    usb_sx_answer();
}

/* ------------------------------------------------------- descriptors --- */
/* interfaces: 0 audio control, 1 MIDI streaming, 2 audio streaming in (to the host), 3 audio
 * streaming out (from the host: played out of the jack, mixed after the engines) (FELUCCA_UAC),
 * then CDC's two. A capture-only device (2 alone, up to 0.0.19) is a microphone to iOS: it is never
 * offered as the output, so the iPhone would not take it as its audio interface.
 * bcdDevice: 3.00 MIDI, +0.01 CDC, +0.20 audio in and out (+0.10 was in only; hosts cache
 * descriptors per version); LOOP.Y Flow: +0.40 its second MIDI port, +0.02 its names without a version */
#define CDC_IF (2 + 2 * FELUCCA_UAC)
#define UAC_AS_IF 2u
#define UAC_OUT_IF 3u
/* LOOP.Y Flow 1.0.20 (29.12.2026, the owner's request): the screen version has a third port, "LOOP.Y Screen" (cable 2),
 * for its viewer alone, so the screen no longer goes out on LOOP.Y Drums. bcdDevice +0.04, so hosts read it again. */
#if X0X_SEQ_PORT && X0X_TZR_SCREEN
#define TZR_SCR_PORT 1
#else
#define TZR_SCR_PORT 0
#endif
#define CFG_LEN (101 + 32 * X0X_SEQ_PORT + 32 * TZR_SCR_PORT + 74 * FELUCCA_CDC + 148 * FELUCCA_UAC)
#define USB_NIF (2 + 2 * FELUCCA_UAC + 2 * FELUCCA_CDC)
#if FELUCCA_CDC
static const uint8_t DEV_DESC[18] = {18, 1, 0x00, 0x02, 0xEF, 0x02, 0x01, 64, 0x09, 0x12, 0x01, 0x00,
                                     0x01 + 0x20 * FELUCCA_UAC + 0x42 * X0X_SEQ_PORT + 0x04 * TZR_SCR_PORT, 0x03, 1, 2, 0,
                                     1};   /* misc/IAD */
static const uint8_t CFG_DESC[] = {
    9, 2, CFG_LEN & 0xFF, CFG_LEN >> 8, USB_NIF, 1, 0, 0x80, 50,
    8, 0x0B, 0, 2 + 2 * FELUCCA_UAC, 1, 1, 0, 0,        /* IAD: audio + MIDI (IF 0-1, 0-3) */
#else
#ifndef FELUCCA_USB_PID
#if BOARD_SMK37 && X0X_SEQ_PORT && TZR_SCR_PORT
/* LOOP.Y Flow 1.0.20B (29.12.2026): the screen version, with its third port, has an id of its own: 0x0004, a pid.codes
 * test id, for this ALPHA. An iPad that knew 0x3737 with two ports did not show the third one (Loopy saw no LOOP.Y
 * Screen); under a new id it shows the device as new, with its three ports. */
/* 1.0.21: 0x0005, for its new USB name, "LOOP.Y" (usb_product_name.h): an iPad keeps the names it first saw for an id,
 * and would go on showing 0x0004 as LOOP.Y Flow SMK37 ELITE. */
#define FELUCCA_USB_PID 0x0005
#elif BOARD_SMK37 && X0X_SEQ_PORT
/* LOOP.Y Flow: its own id. An iPad keeps the first name that it saw for a VID/PID and shows later ports as that
 * one device: DnBOX's 0x0001 shows as "X0X FM-1" (BEHAVIOR.md LIM-06). 1.0.4 to 1.0.15 used 0x0003, a pid.codes
 * test id (private use only). 1.0.16: 0x3737, outside the test range, for the public release (requested from
 * pid.codes for LOOP.Y Flow). An iPad shows it as a new device once. The update loader keeps 0x0002.
 * 1.0.21: 0x3738, for the new USB name, "LOOP.Y" (usb_product_name.h): an iPad that knew 0x3737 would go on showing
 * LOOP.Y Flow SMK37 ELITE. 0x3738 is the one to register with pid.codes (0x3737 was not registered). */
#define FELUCCA_USB_PID 0x3738
#else
#define FELUCCA_USB_PID 0x0001   /* the update loader is 0x0002 */
#endif
#endif
static const uint8_t DEV_DESC[18] = {18, 1, 0x10, 0x01, 0, 0, 0, 64, 0x09, 0x12, FELUCCA_USB_PID & 0xFF,
                                     FELUCCA_USB_PID >> 8, 0x00 + 0x20 * FELUCCA_UAC + 0x42 * X0X_SEQ_PORT + 0x04 * TZR_SCR_PORT,
                                     0x03,
                                     1, 2, 0, 1};
static const uint8_t CFG_DESC[] = {
    9, 2, CFG_LEN & 0xFF, CFG_LEN >> 8, USB_NIF, 1, 0, 0x80, 50,
#endif
    9, 4, 0, 0, 0, 1, 1, 0, 0,
#if FELUCCA_UAC
    11, 0x24, 1, 0x00, 0x01, 53, 0, 3, 1, UAC_AS_IF, UAC_OUT_IF,   /* AC header 1.00: MIDI + 2 streams */
    12, 0x24, 2, 1, 0x03, 0x06, 0, 2, 0x03, 0x00, 0, 0, /* input terminal 1: line, 2 ch (L R) */
    9, 0x24, 3, 2, 0x01, 0x01, 0, 1, 0,                 /* output terminal 2: USB streaming, from 1 */
    12, 0x24, 2, 3, 0x01, 0x01, 0, 2, 0x03, 0x00, 0, 0, /* input terminal 3: USB streaming, 2 ch (L R) */
    9, 0x24, 3, 4, 0x03, 0x06, 0, 3, 0,                 /* output terminal 4: line out, from 3 */
#else
    9, 0x24, 1, 0x00, 0x01, 9, 0, 1, 1,
#endif
    9, 4, 1, 0, 2, 1, 3, 0, 0,
#if TZR_SCR_PORT
    /* LOOP.Y Flow 1.0.20: three ports. Cable 0 "LOOP.Y Control" (embedded jacks 1 in, 3 out; string 4), cable 1
     * "LOOP.Y Drums" (5, 7; string 5), cable 2 "LOOP.Y Screen" (9, 11; string 6): the viewer's alone. */
    7, 0x24, 1, 0x00, 0x01, 0x81, 0x00,
    6, 0x24, 2, 1, 1, 4,
    6, 0x24, 2, 2, 2, 0,
    9, 0x24, 3, 1, 3, 1, 2, 1, 4,
    9, 0x24, 3, 2, 4, 1, 1, 1, 0,
    6, 0x24, 2, 1, 5, 5,
    6, 0x24, 2, 2, 6, 0,
    9, 0x24, 3, 1, 7, 1, 6, 1, 5,
    9, 0x24, 3, 2, 8, 1, 5, 1, 0,
    6, 0x24, 2, 1, 9, 6,
    6, 0x24, 2, 2, 10, 0,
    9, 0x24, 3, 1, 11, 1, 10, 1, 6,
    9, 0x24, 3, 2, 12, 1, 9, 1, 0,
    9, 5, 0x01, 2, 64, 0, 0, 0, 0,
    7, 0x25, 1, 3, 1, 5, 9,
    9, 5, 0x81, 2, 64, 0, 0, 0, 0,
    7, 0x25, 1, 3, 3, 7, 11,
#elif X0X_SEQ_PORT
    /* LOOP.Y Flow: two ports. Embedded jacks 1 (in) and 3 (out) are cable 0, "LOOP.Y Control" (string 4);
     * embedded jacks 5 and 7 are cable 1, "LOOP.Y Drums" (string 5). */
    7, 0x24, 1, 0x00, 0x01, 0x61, 0x00,
    6, 0x24, 2, 1, 1, 4,
    6, 0x24, 2, 2, 2, 0,
    9, 0x24, 3, 1, 3, 1, 2, 1, 4,
    9, 0x24, 3, 2, 4, 1, 1, 1, 0,
    6, 0x24, 2, 1, 5, 5,
    6, 0x24, 2, 2, 6, 0,
    9, 0x24, 3, 1, 7, 1, 6, 1, 5,
    9, 0x24, 3, 2, 8, 1, 5, 1, 0,
    9, 5, 0x01, 2, 64, 0, 0, 0, 0,
    6, 0x25, 1, 2, 1, 5,
    9, 5, 0x81, 2, 64, 0, 0, 0, 0,
    6, 0x25, 1, 2, 3, 7,
#else
    7, 0x24, 1, 0x00, 0x01, 0x41, 0x00,
    6, 0x24, 2, 1, 1, 0,
    6, 0x24, 2, 2, 2, 0,
    9, 0x24, 3, 1, 3, 1, 2, 1, 0,
    9, 0x24, 3, 2, 4, 1, 1, 1, 0,
    9, 5, 0x01, 2, 64, 0, 0, 0, 0,
    5, 0x25, 1, 1, 1,
    9, 5, 0x81, 2, 64, 0, 0, 0, 0,
    5, 0x25, 1, 1, 3,
#endif
#if FELUCCA_UAC
    9, 4, UAC_AS_IF, 0, 0, 1, 2, 0, 0,                  /* IF2 audio streaming, alt 0: no bandwidth */
    9, 4, UAC_AS_IF, 1, 1, 1, 2, 0, 0,                  /* alt 1: the stream */
    7, 0x24, 1, 2, 1, 0x01, 0x00,                       /* AS general: terminal 2, delay 1, PCM */
    11, 0x24, 2, 1, 2, 2, 16, 1, UAC_RATE & 0xFF, (UAC_RATE >> 8) & 0xFF, UAC_RATE >> 16,
                                                        /* type I: 2 ch, 16 bit, one rate */
    9, 5, 0x84, 0x05, UAC_MAXP & 0xFF, UAC_MAXP >> 8, 1, 0, 0,   /* EP4 IN isochronous async, 1 ms */
    7, 0x25, 1, 0x01, 0, 0, 0,                          /* CS endpoint: sampling frequency control */
    9, 4, UAC_OUT_IF, 0, 0, 1, 2, 0, 0,                 /* IF3 audio streaming out, alt 0: no bandwidth */
    9, 4, UAC_OUT_IF, 1, 1, 1, 2, 0, 0,                 /* alt 1: the stream */
    7, 0x24, 1, 3, 1, 0x01, 0x00,                       /* AS general: terminal 3, delay 1, PCM */
    11, 0x24, 2, 1, 2, 2, 16, 1, UAC_RATE & 0xFF, (UAC_RATE >> 8) & 0xFF, UAC_RATE >> 16,
    9, 5, 0x04, 0x09, UAC_MAXP & 0xFF, UAC_MAXP >> 8, 1, 0, 0,   /* EP4 OUT isochronous adaptive, 1 ms */
    7, 0x25, 1, 0x01, 0, 0, 0,                          /* CS endpoint: sampling frequency control */
#endif
#if FELUCCA_CDC
    8, 0x0B, CDC_IF, 2, 2, 2, 1, 0,                     /* IAD: CDC ACM (IF 2-3, 3-4) */
    9, 4, CDC_IF, 0, 1, 2, 2, 1, 0,                     /* communication */
    5, 0x24, 0x00, 0x10, 0x01,                          /* header 1.10 */
    5, 0x24, 0x01, 0x00, CDC_IF + 1,                    /* call management: the data IF */
    4, 0x24, 0x02, 0x02,                                /* ACM: line coding + state */
    5, 0x24, 0x06, CDC_IF, CDC_IF + 1,                  /* union */
    7, 5, 0x82, 3, 8, 0, 16,                            /* EP2 IN interrupt (never sent) */
    9, 4, CDC_IF + 1, 0, 2, 0x0A, 0, 0, 0,              /* data */
    7, 5, 0x03, 2, 64, 0, 0,                            /* EP3 OUT bulk */
    7, 5, 0x83, 2, 64, 0, 0,                            /* EP3 IN bulk */
#endif
};
typedef char cfg_len_ok[sizeof CFG_DESC == CFG_LEN ? 1 : -1];
static const uint8_t STR0[4] = {4, 3, 0x09, 0x04};
#ifdef FELUCCA_LOADER
static const uint8_t STR1[] = {42, 3, 'H', 0, 0xFC, 0, 'g', 0, 'e', 0, 'l', 0, 't', 0, 'o', 0, 'n', 0, ' ', 0, 'I', 0,
                               'n', 0, 's', 0, 't', 0, 'r', 0, 'u', 0, 'm', 0, 'e', 0, 'n', 0, 't', 0, 's', 0};
#else
static const uint8_t STR1[] = {20, 3, 'T', 0, 'z', 0, 'R', 0, ' ', 0, 'F', 0, 'l', 0, 'o', 0, 'w', 0, 's', 0};   /* LOOP.Y Flow: manufacturer */
#endif
#if X0X_SEQ_PORT
static const uint8_t STR4[] = {30, 3, 'L', 0, 'O', 0, 'O', 0, 'P', 0, '.', 0, 'Y', 0, ' ', 0, 'C', 0, 'o', 0, 'n', 0,
                               't', 0, 'r', 0, 'o', 0, 'l', 0};                 /* port 1: Loopy's APC40 */
static const uint8_t STR5[] = {26, 3, 'L', 0, 'O', 0, 'O', 0, 'P', 0, '.', 0, 'Y', 0, ' ', 0, 'D', 0, 'r', 0, 'u', 0,
                               'm', 0, 's', 0};                                 /* port 2: the sequencer */
_Static_assert(sizeof STR4 == 30 && sizeof STR5 == 26, "USB jack name lengths");
#endif
#if TZR_SCR_PORT
static const uint8_t STR6[] = {28, 3, 'L', 0, 'O', 0, 'O', 0, 'P', 0, '.', 0, 'Y', 0, ' ', 0, 'S', 0, 'c', 0, 'r', 0, 'e', 0,
                               'e', 0, 'n', 0};                                 /* port 3: the screen's viewer */
_Static_assert(sizeof STR6 == 28, "USB jack name length");
#endif
#if defined(FELUCCA_LOADER) && BOARD_SMK37
#include "usb_product_name.h"           /* model-specific update-mode USB name */
#elif defined(FELUCCA_LOADER)
static const uint8_t STR2[] = {30, 3, 'F', 0, 'e', 0, 'l', 0, 'u', 0, 'c', 0, 'c', 0, 'a', 0, ' ', 0, 'U', 0, 'p', 0,
                               'd', 0, 'a', 0, 't', 0, 'e', 0};
#elif BOARD_SMK37
#include "usb_product_name.h"           /* DnBOX version and Pro/Elite model */
#else
static const uint8_t STR2[] = {18, 3, 'X', 0, '0', 0, 'X', 0, ' ', 0, 'F', 0, 'M', 0, '-', 0, '1', 0};   /* legacy */
#endif

static int get_desc(uint32_t wvalue, const uint8_t **d, uint16_t *l)
{
    switch (wvalue >> 8) {
    case 1:
        *d = DEV_DESC;
        *l = sizeof DEV_DESC;
        return 1;
    case 2:
        *d = CFG_DESC;
        *l = sizeof CFG_DESC;
        return 1;
    case 3:
        switch (wvalue & 0xFFu) {
        case 0:
            *d = STR0;
            *l = sizeof STR0;
            return 1;
        case 1:
            *d = STR1;
            *l = sizeof STR1;
            return 1;
        case 2:
            *d = (const uint8_t *)&STR2;
            *l = sizeof STR2;
            return 1;
#if X0X_SEQ_PORT
        case 4:
            *d = STR4;
            *l = sizeof STR4;
            return 1;
        case 5:
            *d = STR5;
            *l = sizeof STR5;
            return 1;
#endif
#if TZR_SCR_PORT
        case 6:
            *d = STR6;
            *l = sizeof STR6;
            return 1;
#endif
        default:
            return 0;
        }
    default:
        return 0;
    }
}

/* ---------------------------------------------------------- the SIE --- */
static void sie_wr(uint32_t r, uint32_t v)
{
    uint32_t n = 20000;
    if (!fm1_usb_sie_on())
        return;
    fm1_usb_sie_wr_start(r, v);
    while (!fm1_usb_sie_done() && --n)
        ;
    if (n)
        usb.timeouts = 0;                               /* consecutive failures only */
    else if (++usb.timeouts > 50u)
        usb.up = 0;                                     /* SIE dead (no clock?): stop polling it */
}

static uint32_t sie_rd(uint32_t r)
{
    uint32_t n = 20000;
    if (!fm1_usb_sie_on())
        return 0;
    fm1_usb_sie_rd_start(r);
    while (!fm1_usb_sie_done())
        if (!--n) {
            if (++usb.timeouts > 50u)
                usb.up = 0;
            return 0;
        }
    usb.timeouts = 0;
    return fm1_usb_sie_data();
}

#if FELUCCA_UAC
static void uac_ep4_reset(void)                         /* drop a queued packet; isochronous mode */
{
    sie_wr(S_INDEX, 4);
    sie_wr(S_TXCSR1, 0x48);                             /* ClrDataTog + FlushFIFO (SDK usb_g_ep_config) */
    sie_wr(S_TXCSR2, 0);
    sie_wr(S_TXCSR1, 0);
    sie_wr(S_TXCSR2, 0x40);                             /* ISO */
}

static void uac_stream(uint32_t alt)                    /* SET_INTERFACE, configuration, bus reset */
{
    uac.go = 0;                                         /* the next render primes the ring again */
    uac.flowing = 0;                                    /* ... once the host has taken a packet */
    uac.queued = 0;
    uac.wait = 0;
    RING_PUBLISH();
    uac.alt = (uint8_t)alt;
    uac.acc = 0;
    uac.last = 0;
    if (alt) {                                          /* (the fill range of the last stream stays readable) */
        uac.starts++;
        uac.fill_lo = 0xFFFFFFFFu;
        uac.fill_hi = 0;
    }
}
#endif

#if FELUCCA_UAC
static void uac_out_stream(uint32_t alt)                /* SET_INTERFACE (IF3), configuration, bus reset */
{
    uo.go = 0;
    RING_PUBLISH();
    uo.alt = (uint8_t)alt;
    uo_r = uo_w;
    if (alt)
        uo.starts++;
}

static void uac_ep4_rx_reset(void)                      /* EP4 OUT: isochronous, flush */
{
    fm1_usb_ep4_rxbuf(ep4rx);
    sie_wr(S_INDEX, 4);
    sie_wr(S_RXMAXP, 0xFF);
    sie_wr(S_RXCSR1, 0x90);                             /* ClrDataTog + FlushFIFO (as EP1 OUT) */
    sie_wr(S_RXCSR2, 0x40);                             /* ISO */
}
#endif

static void ep1_config(void)
{
    fm1_usb_ep_txbuf(1, ep1tx);
    fm1_usb_ep_rxbuf(1, ep1rx);
    sie_wr(S_INDEX, 1);
    sie_wr(S_TXMAXP, 0xFF);
    sie_wr(S_TXCSR1, 0x48);
    sie_wr(S_TXCSR2, 0);
    sie_wr(S_RXMAXP, 0xFF);
    sie_wr(S_RXCSR1, 0x90);
    sie_wr(S_RXCSR2, 0);
    sie_wr(S_INTRRX1E, 0x02);
    fm1_usb_ep_enable(1u << 1);
#if FELUCCA_CDC
    fm1_usb_ep_txbuf(2, ep2tx);
    sie_wr(S_INDEX, 2);
    sie_wr(S_TXMAXP, 0xFF);
    sie_wr(S_TXCSR1, 0x48);
    sie_wr(S_TXCSR2, 0);
    fm1_usb_ep_txbuf(3, ep3tx);
    fm1_usb_ep_rxbuf(3, ep3rx);
    sie_wr(S_INDEX, 3);
    sie_wr(S_TXMAXP, 0xFF);
    sie_wr(S_TXCSR1, 0x48);
    sie_wr(S_TXCSR2, 0);
    sie_wr(S_RXMAXP, 0xFF);
    sie_wr(S_RXCSR1, 0x90);
    sie_wr(S_RXCSR2, 0);
    sie_wr(S_INTRRX1E, 0x0A);
    fm1_usb_ep_enable((1u << 2) | (1u << 3));
    cdc.rx_pend = 1;                                    /* look once: a packet may already wait */
#endif
#if FELUCCA_UAC
    fm1_usb_ep4_txbuf(ep4tx[0]);
    sie_wr(S_INDEX, 4);
    sie_wr(S_TXMAXP, 0xFF);
    uac_ep4_reset();
    uac_ep4_rx_reset();
    fm1_usb_ep_enable(1u << 4);
    uac_stream(0);
    uac_out_stream(0);
#endif
}

static void e0_chunk(void)
{
    uint32_t n = usb.e0_left > 64u ? 64u : usb.e0_left, i;
    int last;
    for (i = 0; i < n; i++)
        ep0buf[i] = usb.e0_src[i];
    fm1_usb_ep0_send(ep0buf, n);
    usb.e0_src += n;
    usb.e0_left = (uint16_t)(usb.e0_left - n);
    last = usb.e0_left == 0 && !(n == 64u && usb.e0_zlp);
    if (usb.e0_left == 0 && n == 64u)
        usb.e0_zlp = 0;
    sie_wr(S_INDEX, 0);
    sie_wr(S_CSR0, last ? 0x0A : 0x02);
    if (last)
        usb.e0_tx = 0;
}

static void e0_send(const uint8_t *p, uint16_t len, uint16_t wlen)
{
    if (len > wlen)
        len = wlen;
    usb.e0_src = p;
    usb.e0_left = len;
    usb.e0_zlp = (len < wlen) && (len % 64u == 0);
    usb.e0_tx = 1;
    sie_wr(S_INDEX, 0);
    sie_wr(S_CSR0, 0x40);
    e0_chunk();
}

static void ep0_service(void)
{
    static const uint8_t zero2[2];
    uint32_t csr, i;
    uint16_t wvalue, wlength;
    uint8_t *s = usb.last_setup;
    if (usb.has_pend_addr) {
        sie_wr(S_FADDR, usb.pend_addr);
        usb.has_pend_addr = 0;
    }
    sie_wr(S_INDEX, 0);
    csr = sie_rd(S_CSR0);
    if (csr & 0x04u) {                                  /* SentStall */
        sie_wr(S_CSR0, 0);
        usb.e0_tx = 0;
#if FELUCCA_CDC
        cdc.e0_rx = 0;
#endif
#if FELUCCA_UAC
        uac.e0_rx = 0;
#endif
        return;
    }
    if (csr & 0x10u) {                                  /* SetupEnd: the host abandoned the transfer */
        sie_wr(S_CSR0, 0x80);
        usb.e0_tx = 0;
#if FELUCCA_CDC
        cdc.e0_rx = 0;                                  /* else the next SETUP is taken as line coding */
#endif
#if FELUCCA_UAC
        uac.e0_rx = 0;
#endif
    }
    if (usb.e0_tx) {
        if (!(csr & 0x02u))
            e0_chunk();
        return;
    }
    if (!(csr & 0x01u))
        return;
    fm1_usb_rx_sync();
#if FELUCCA_CDC
    if (cdc.e0_rx) {                                    /* SET_LINE_CODING data stage */
        uint32_t n = sie_rd(S_COUNT0);
        for (i = 0; i < 7u && i < n; i++)
            cdc.line[i] = ep0buf[i];
        cdc.e0_rx = 0;
        goto ack;
    }
#endif
#if FELUCCA_UAC
    if (uac.e0_rx) {                                    /* SET_CUR sampling frequency: 44100 is all we */
        uac.e0_rx = 0;                                  /* have, whatever the host asks for */
        goto ack;
    }
#endif
    for (i = 0; i < 8u; i++)
        s[i] = ep0buf[i];
    usb.setups++;
    wvalue = (uint16_t)(s[2] | s[3] << 8);
    wlength = (uint16_t)(s[6] | s[7] << 8);
    switch ((uint32_t)s[0] << 8 | s[1]) {
    case 0x0005:                                        /* SET_ADDRESS */
        usb.pend_addr = s[2] & 0x7Fu;
        usb.has_pend_addr = 1;
        goto ack;
    case 0x8006: {                                      /* GET_DESCRIPTOR */
        const uint8_t *d;
        uint16_t l;
        if (get_desc(wvalue, &d, &l)) {
            if (!wlength)
                goto ack;
            e0_send(d, l, wlength);
            return;
        }
        goto stall;
    }
    case 0x0009:                                        /* SET_CONFIGURATION: 0 or 1 only */
        if (s[2] > 1u)
            goto stall;
        usb.config = s[2];
        if (usb.config == 1u)
            ep1_config();
        else {
            sie_wr(S_INTRRX1E, 0);
#if BOARD_SMK37 && !defined(FELUCCA_LOADER)
            smk_apc_host_lost();
#endif
        }
#if FELUCCA_UAC
        if (usb.config != 1u) {
            uac_stream(0);
            uac_out_stream(0);
        }
#endif
        goto ack;
    case 0x8008:
        e0_send(&usb.config, 1, wlength);
        return;
    case 0x8000:
    case 0x8100:
    case 0x8200:
        e0_send(zero2, 2, wlength);
        return;
    case 0x010B:                                        /* SET_INTERFACE: alt 0 (alt 1 for the audio stream) */
#if FELUCCA_UAC
        if (s[4] == UAC_AS_IF && wvalue <= 1u && usb.config) {
            uac_ep4_reset();
            uac_stream(wvalue);
            goto ack;
        }
        if (s[4] == UAC_OUT_IF && wvalue <= 1u && usb.config) {
            uac_ep4_rx_reset();
            uac_out_stream(wvalue);
            goto ack;
        }
#endif
        if (wvalue == 0)
            goto ack;
        goto stall;
    case 0x810A:
#if FELUCCA_UAC
        if (s[4] == UAC_AS_IF) {
            static uint8_t alt;
            alt = uac.alt;
            e0_send(&alt, 1, wlength);
            return;
        }
        if (s[4] == UAC_OUT_IF) {
            static uint8_t oalt;
            oalt = uo.alt;
            e0_send(&oalt, 1, wlength);
            return;
        }
#endif
        e0_send(zero2, 1, wlength);
        return;
    case 0x0201: {                                      /* CLEAR_FEATURE(ENDPOINT_HALT): data toggle reset */
#if FELUCCA_CDC
        uint32_t ep = s[4] & 0x0Fu, last = 3u;
#else
        uint32_t ep = s[4] & 0x0Fu, last = 1u;
#endif
#if FELUCCA_UAC
        if (wvalue == 0 && (s[4] & 0x7Fu) == 0x04u)
            goto ack;                                   /* isochronous: no halt, no toggle */
#endif
        if (wvalue != 0 || ep > last)
            goto stall;                                 /* not an endpoint we have */
        if (ep) {                                       /* (EP0 has no halt to clear) */
            sie_wr(S_INDEX, ep);
            if (s[4] & 0x80u)
                sie_wr(S_TXCSR1, 0x40);
            else
                sie_wr(S_RXCSR1, 0x80);
        }
        goto ack;
    }
#if FELUCCA_CDC
    case 0x2120:                                        /* SET_LINE_CODING: 7 bytes follow */
        if (wlength) {
            cdc.e0_rx = 1;
            sie_wr(S_INDEX, 0);
            sie_wr(S_CSR0, 0x40);                       /* ServicedRxPktRdy, no DataEnd yet */
            return;
        }
        goto ack;
    case 0xA121:                                        /* GET_LINE_CODING */
        e0_send(cdc.line, 7, wlength);
        return;
    case 0x2122:                                        /* SET_CONTROL_LINE_STATE */
        cdc.dtr = s[2] & 1u;
        goto ack;
    case 0x2123:                                        /* SEND_BREAK */
        goto ack;
#endif
#if FELUCCA_UAC
    case 0x2201:                                        /* SET_CUR, endpoint: sampling frequency */
        if ((s[4] & 0x7Fu) != 0x04u || s[3] != 1u)    /* EP4 IN or EP4 OUT */
            goto stall;
        if (wlength) {
            uac.e0_rx = 1;
            sie_wr(S_INDEX, 0);
            sie_wr(S_CSR0, 0x40);                       /* the 3 bytes follow */
            return;
        }
        goto ack;
    case 0xA281:                                        /* GET_CUR / MIN / MAX: the one rate */
    case 0xA282:
    case 0xA283: {
        static const uint8_t RATE[3] = {UAC_RATE & 0xFF, (UAC_RATE >> 8) & 0xFF, UAC_RATE >> 16};
        if ((s[4] & 0x7Fu) != 0x04u || s[3] != 1u)
            goto stall;
        e0_send(RATE, 3, wlength);
        return;
    }
#endif
    default:
        goto stall;
    }
ack:
    sie_wr(S_INDEX, 0);
    sie_wr(S_CSR0, 0x48);
    return;
stall:
    sie_wr(S_INDEX, 0);
    sie_wr(S_CSR0, 0x60);
}

/* SysEx assembly: only short commands matter here */
#if BOARD_SMK37 && !defined(FELUCCA_LOADER)
static int usb_update_pending_midi(void)
{
    uint32_t r = mi_r, w = mi_w, n;
    /* ep1_rx can queue a live event before the update key in the same packet,
     * while the audio owner has not yet set seq/engine state. TIMER5 owns the
     * producer: inspect accepted, undrained intent without consuming it. */
    for (n = 0; n < MQ && r != w; n++, r++) {
        uint32_t p = midi_in_q[r % MQ], cin = p & 0xFu, st = (p >> 8) & 0xFFu;
        if ((cin == 0xFu && (st == 0xFAu || st == 0xFBu)) ||
            (cin == 9u && ((p >> 24) & 0x7Fu)))
            return 1;
    }
    return 0;
}
#endif

static int usb_update_admit(void)
{
#if BOARD_SMK37 && !defined(FELUCCA_LOADER)
    if (seq.playing || seq.req_start || seq.req_cont || engine_project_notes() || usb_update_pending_midi()) {
        usb.ota_refused++;
        return 0;
    }
#endif
    return 1;
}

static void sysex_byte(uint8_t b)
{
#if BOARD_SMK37 && !defined(FELUCCA_LOADER)
    extern void smc_mmc_host(uint8_t cmd, uint8_t src);
#endif
    static const uint8_t UBOOT_KEY[6] = {0xF0, 0x22, 0x24, 0x35, 0x7D, 0xF7};
    if (b == 0xF0) {
        usb.sx_on = 1;
        usb.sx_len = 0;
#if FELUCCA_OTA
        sx_collect = !sx_ready;
        sx_pos = 0;
#endif
    }
    if (!usb.sx_on)
        return;
    /* A non-real-time status implicitly ends a broken SysEx without dispatch.
     * F0 above starts a new message; F7 below completes the current one. */
    if (b >= 0x80u && b < 0xF8u && b != 0xF0u && b != 0xF7u) {
        usb.sx_on = 0;
#if FELUCCA_OTA
        sx_collect = 0;
#endif
        return;
    }
#if FELUCCA_OTA
    if (sx_collect && b != 0xF0 && b != 0xF7) {
        if (sx_pos < sizeof sx_frame)
            sx_frame[sx_pos++] = b;
        else
            sx_collect = 0;                             /* too long: not ours */
    }
#endif
    if (usb.sx_len < sizeof usb.sysex)
        usb.sysex[usb.sx_len++] = b;
    if (b == 0xF7) {
        uint32_t i, ok = usb.sx_len == 6u;
#if BOARD_SMK37 && !defined(FELUCCA_LOADER)
        /* The stock SMC User preset sends 43 distinct six-byte MMC commands.
         * Exact envelope only: APC inquiry/initialization stays independent. */
        if (usb.sx_len == 6u && usb.sysex[0] == 0xF0u && usb.sysex[1] == 0x7Fu &&
            usb.sysex[2] == 0x7Fu && usb.sysex[3] == 0x06u &&
            usb.sysex[4] >= 1u && usb.sysex[4] <= 43u)
            smc_mmc_host(usb.sysex[4], 0u);
#endif
        /* Universal MIDI Device Inquiry, used by Loopy Pro to auto-identify the APC40 mkII. */
        if (usb.sx_len == 6u && usb.sysex[1] == 0x7Eu && usb.sysex[3] == 0x06u &&
            usb.sysex[4] == 0x01u && (usb.sysex[2] <= 0x0Fu || usb.sysex[2] == 0x7Fu)) {
#if BOARD_SMK37 && !defined(FELUCCA_LOADER)
            smk_apc_host_seen();
#endif
            apc40_device_inquiry(usb.sysex[2]);
        }
        /* APC40 mkII initialization handshake: F0 47 7F 29 60 00 04 mode ver bugfix F7. */
        if (usb.sx_len == 12u && usb.sysex[1] == 0x47u && usb.sysex[2] == 0x7Fu &&
            usb.sysex[3] == 0x29u && usb.sysex[4] == 0x60u && usb.sysex[5] == 0x00u &&
            usb.sysex[6] == 0x04u && (usb.sysex[7] == 0x40u || usb.sysex[7] == 0x41u || usb.sysex[7] == 0x42u)) {
#if BOARD_SMK37 && !defined(FELUCCA_LOADER)
            smk_apc_host_seen();
            if (usb.sysex[7] == 0x40u)
                smk_apc_host_generic(0u);              /* CLP-18: generic mode: the USB host feedback ends */
#endif
            apc40_introduction_reply();
        }
#if X0X_TZR_SCREEN
        /* LOOP.Y Flow 1.0.17: the screen viewer, F0 7D 4C op [arg [flags]] F7 (app/tzr_screen.h) */
        if (usb.sx_len >= 5u && usb.sysex[1] == 0x7Du && usb.sysex[2] == 0x4Cu)
            tzr_scr_cmd(usb.sysex[3], usb.sx_len >= 6u ? usb.sysex[4] : 0u, 0u, usb.sx_len >= 7u ? usb.sysex[5] : 0u);
#endif
        for (i = 0; ok && i < 6u; i++)
            ok = usb.sysex[i] == UBOOT_KEY[i];
        if (ok) {
            if (usb_update_admit())
                usb.uboot_req = 1;
        }
#if FELUCCA_OTA
        else if (usb.sx_len == 6u && usb.sysex[1] == 0x22 && usb.sysex[2] == 0x24 && usb.sysex[3] == 0x35 &&
                 usb.sysex[4] == 0x7F) {
            if (usb_update_admit())
                usb.ota_req = 1;
        }
        else if (sx_collect && sx_pos) {
            sx_frame_len = sx_pos;
            RING_PUBLISH();
            sx_ready = 1;                               /* main loop: ota_take() / ed_service() */
        }
        sx_collect = 0;
#endif
        usb.sx_on = 0;
    }
}

#ifndef FELUCCA_LOADER
/* MID-15, BLE-16: when the link of input src ends (up goes to 0), one PLAT_MIDI_LINK_END packet goes into
 * midi_in_q, after the MIDI in of that tick. If the queue is full, it goes at a later tick.
 * *st: bit 0 the link was up, bit 1 a packet waits. TIMER5 only (the one writer of midi_in_q). */
static __attribute__((noinline)) void midi_link_check(uint8_t *st, uint32_t up, uint32_t src)
{
    uint8_t v = (uint8_t)((*st & 2u) | ((*st & 1u) && !up ? 2u : 0u));
    if ((v & 2u) && mi_w - mi_r < MQ) {
        midi_in_q[mi_w % MQ] = src << 4;              /* PLAT_MIDI_LINK_END(src) */
        mi_fresh[mi_w % MQ] = 1u;
        RING_PUBLISH();
        mi_w++;
        v = 0;
    }
    *st = (uint8_t)(v | (up ? 1u : 0u));
}
static uint8_t usb_link_st;
#endif

#if X0X_SEQ_PORT
/* LOOP.Y Flow (TZR-CLK-01): Clock, Start, Continue, Stop and Song Position from one port only. Loopy can send its
 * clock to both ports of this one device (LOOP.Y Control and LOOP.Y Drums both ticked in its clock destinations).
 * Both are input 0 (USB) for the sequencer, so it would count every tick twice: the drums at twice Loopy's tempo.
 * The port that sends them has them; the other port gets them once that one has sent none for 300 ms. */
static uint8_t usb_rt_port;                             /* 0: none yet, else the port + 1 */
static uint32_t usb_rt_at;
static int usb_rt_port_take(uint32_t port, uint32_t st, uint32_t now)
{
    if (st != 0xF8u && st != 0xF2u && (st < 0xFAu || st > 0xFCu))
        return 1;                                       /* Active Sensing, Reset: not the clock */
    if (usb_rt_port && usb_rt_port != port + 1u && now - usb_rt_at <= 300u)
        return 0;                                       /* the other port has the clock */
    usb_rt_port = (uint8_t)(port + 1u);
    usb_rt_at = now;
    return 1;
}
#endif

static void ep1_rx(void)
{
    uint32_t csr, n, i;
    sie_wr(S_INDEX, 1);
    csr = sie_rd(S_RXCSR1) | (sie_rd(S_RXCSR2) << 8);
    if (!(csr & 1u))
        return;
    n = sie_rd(S_RXCOUNT1) | (sie_rd(S_RXCOUNT2) << 8);
    if (n > 64u)
        n = 64u;
    fm1_usb_rx_sync();
    for (i = 0; i + 3u < n; i += 4u) {
        uint32_t cin = ep1rx[i] & 15u, pkt = (uint32_t)ep1rx[i] | (uint32_t)ep1rx[i + 1] << 8 |
                                            (uint32_t)ep1rx[i + 2] << 16 | (uint32_t)ep1rx[i + 3] << 24;
        uint32_t port2 = 0u;                                   /* LOOP.Y Flow: a packet for the Drums port */
#if X0X_SEQ_PORT
        port2 = ep1rx[i] >> 4;
#endif
#if TZR_SCR_PORT
        if (port2 >= 2u) {                                     /* LOOP.Y Flow 1.0.20: LOOP.Y Screen, the */
            tzr_scr_rx(cin, &ep1rx[i + 1]);                    /* viewer's own: nothing on it goes elsewhere */
            continue;
        }
#endif
#if X0X_TZR_SCREEN
        /* LOOP.Y Flow 1.0.17B: the screen viewer inside an AUv3 host, where iOS passes no SysEx: channel 15's
         * CC 103-106 on either port (app/tzr_screen.h). Taken here, they go nowhere else. */
        if (cin == 0xBu && ep1rx[i + 1] == 0xBEu && ep1rx[i + 2] >= 0x67u && ep1rx[i + 2] <= 0x6Au) {
            tzr_scr_cmd((uint8_t)(0x70u + ep1rx[i + 2] - 0x67u), ep1rx[i + 3], 1u, 1u);
            continue;
        }
#endif
        if (port2 && cin >= 4u && cin <= 7u) {
            /* LOOP.Y Flow: SysEx (Device Inquiry, the installer) only on port 1 */
        } else if (cin >= 4u && cin <= 7u) {                   /* SysEx */
            uint32_t k, nb = cin == 4u || cin == 7u ? 3u : cin == 6u ? 2u : 1u;
            for (k = 0; k < nb; k++)
                sysex_byte(ep1rx[i + 1 + k]);
        }
#if BOARD_SMK37 && !defined(FELUCCA_LOADER)
        else if (!port2 &&                                     /* LOOP.Y Flow: APC40 feedback only on port 1 */
                 (cin == 8u || cin == 9u || cin == 0xBu) && (smk_inlog(0u, pkt), smk_apc_usb_event(pkt))) {
            /* APC clip feedback: applied at once, not queued (no drops in a burst) */
        }
#endif
        else if ((cin >= 8u && cin <= 0xEu) || (cin == 0xFu && ep1rx[i + 1] >= 0xF8u) ||
                 (cin == 3u && ep1rx[i + 1] == 0xF2u)) {
            /* CIN 0xF: a single byte; the real-time ones (clock, start, continue, stop) matter.
             * Cable bits: the input, 0 USB (MID-15). Note Off never drops on a full MQ. */
#if X0X_SEQ_PORT
            if ((cin == 0xFu || cin == 3u) && !usb_rt_port_take(port2, ep1rx[i + 1], fm1_ms))
                continue;                                  /* the clock of the other port (TZR-CLK-01) */
#endif
#ifdef TZR_MON_PUT
            if (cin == 0xFu)
                TZR_MON_PUT(pkt | 0x80u);                  /* LOOP.Y Flow 1.0.9: Start, Continue, Stop in */
#endif
            (void)midi_in_put(pkt & ~0xF0u);
        }
    }
    usb.rx_pkts++;
    csr = (csr & ~0x164u) | 0x10u;
    sie_wr(S_RXCSR1, csr & 0xFFu);
    sie_wr(S_RXCSR2, csr >> 8);
}

#if FELUCCA_OTA
/* ---- SysEx frames for the main loop (ota.c / editor.c hooks; felucca.c and the
 * update loader supply ota_now_ms / ota_idle) ---- */
static uint32_t ota_now_ms(void);
static void ota_idle(void);

static int ota_wire_send(const uint8_t *p, uint32_t n)   /* F0..F7 -> USB-MIDI SysEx packets */
{
    uint32_t i = 0, t0 = ota_now_ms();
    sx_busy = 1;
    while (i < n) {
        uint32_t k = n - i >= 3u ? 3u : n - i, pkt;
        uint32_t cin = k == 3u && i + 3u < n ? 4u : k == 3u ? 7u : 4u + k;   /* 4 continues; 5/6/7 end */
        pkt = cin | (uint32_t)p[i] << 8 | (k > 1u ? (uint32_t)p[i + 1] << 16 : 0u) |
              (k > 2u ? (uint32_t)p[i + 2] << 24 : 0u);
        while (so_w - so_r >= SXQ) {
            if (!*(volatile uint8_t *)&usb.config || ota_now_ms() - t0 > 200u) {
                sx_busy = 0;
                return -1;
            }
            ota_idle();
        }
        sx_out_q[so_w % SXQ] = pkt;
        RING_PUBLISH();
        so_w++;
        i += k;
    }
    sx_busy = 0;
    return 0;
}
static int ota_frame_get(const uint8_t **p, uint32_t *n)
{
    if (!sx_ready)
        return 0;
    RING_PUBLISH();                                     /* read the frame only after the flag */
    *p = sx_frame;
    *n = sx_frame_len;
    return 1;
}
static void ota_frame_done(void)
{
    RING_PUBLISH();                                     /* done with the frame before the ISR may refill it */
    sx_ready = 0;
}
#endif

/* One USB MIDI packet → 4 EP1 bytes (SysEx and note paths share). */
static void ep1_put_pkt(uint32_t n, uint32_t pkt)
{
    ep1tx[n] = (uint8_t)pkt;
    ep1tx[n + 1] = (uint8_t)(pkt >> 8);
    ep1tx[n + 2] = (uint8_t)(pkt >> 16);
    ep1tx[n + 3] = (uint8_t)(pkt >> 24);
}

static void ep1_tx(void)
{
    uint32_t csr, n = 0;
    /* Retry a sticky APC SysEx reply after TX drain frees ring space (ISR-safe). */
    usb_sx_answer();
#if X0X_TZR_SCREEN
#define TZR_SCR_IDLE (!TZR_SCR_PENDING())
#else
#define TZR_SCR_IDLE 1
#endif
#if FELUCCA_OTA
    if (mo_w == mo_r && so_w == so_r && TZR_SCR_IDLE)
        return;
#else
    if (mo_w == mo_r && TZR_SCR_IDLE)
        return;
#endif
#undef TZR_SCR_IDLE
    sie_wr(S_INDEX, 1);
    csr = sie_rd(S_TXCSR1);
    if (csr & 0x01u)
        return;                                         /* previous packet still pending */
    if (csr & 0x80u)
        sie_wr(S_TXCSR1, csr & ~0x80u);
#if FELUCCA_OTA
    while (so_r != so_w && n < 64u) {                   /* SysEx first, never split by notes */
        uint32_t pkt = sx_out_q[so_r % SXQ];
        ep1_put_pkt(n, pkt);
        n += 4u;
        so_r++;
    }
    while (!sx_busy && so_r == so_w && mo_r != mo_w && n < 64u) {
#else
    while (mo_r != mo_w && n < 64u) {
#endif
        uint32_t pkt;
        RING_PUBLISH();                                 /* the audio ISR (producer) can preempt us: */
        pkt = midi_out_q[mo_r % MQ];                    /* slot read strictly between the index checks */
        ep1_put_pkt(n, pkt);
        n += 4u;
        RING_PUBLISH();
        mo_r++;
    }
#if X0X_TZR_SCREEN
#if FELUCCA_OTA
    if (!sx_busy && so_r == so_w)                       /* no installer or APC SysEx waits */
#endif
        n = tzr_scr_take(ep1tx, n);                     /* LOOP.Y Flow 1.0.17: the screen, after the MIDI */
#endif
    if (!n)
        return;
    fm1_usb_ep_send(1, ep1tx, n);
    sie_wr(S_TXCSR1, sie_rd(S_TXCSR1) | 0x01u);
    usb.tx_pkts++;
}

#if FELUCCA_CDC
static void ep3_rx(void)                                /* leaves the packet (NAK) while the ring is full */
{
    uint32_t csr, n, i;
    sie_wr(S_INDEX, 3);
    csr = sie_rd(S_RXCSR1) | (sie_rd(S_RXCSR2) << 8);
    if (!(csr & 1u)) {
        cdc.rx_pend = 0;
        return;
    }
    n = sie_rd(S_RXCOUNT1) | (sie_rd(S_RXCOUNT2) << 8);
    if (n > 64u)
        n = 64u;
    if (CI_N - (ci_w - ci_r) < n)
        return;                                         /* rx_pend stays: retried next poll */
    cdc.rx_pend = 0;
    fm1_usb_rx_sync();
    for (i = 0; i < n; i++)
        cdc_in[(ci_w + i) % CI_N] = ep3rx[i];
    RING_PUBLISH();
    ci_w += n;
    cdc.rx_pkts++;
    csr = (csr & ~0x164u) | 0x10u;
    sie_wr(S_RXCSR1, csr & 0xFFu);
    sie_wr(S_RXCSR2, csr >> 8);
}

static void ep3_tx(void)                                /* <= 63 bytes per packet: never needs a ZLP */
{
    uint32_t csr, n = 0;
    if (co_w == co_r)
        return;
    sie_wr(S_INDEX, 3);
    csr = sie_rd(S_TXCSR1);
    if (csr & 0x01u)
        return;
    if (csr & 0x80u)
        sie_wr(S_TXCSR1, csr & ~0x80u);
    while (co_r != co_w && n < 63u)
        ep3tx[n++] = cdc_out[co_r++ % CO_N];
    fm1_usb_ep_send(3, ep3tx, n);
    sie_wr(S_TXCSR1, sie_rd(S_TXCSR1) | 0x01u);
    cdc.tx_pkts++;
}
#endif

#if FELUCCA_UAC
/* ---- the audio input: audio.c produces (render start, then each block), TIMER5 consumes ---- */
static void uac_out_half(void);
static __attribute__((noinline)) void uac_render_start(void)   /* audio ISR, before a half buffer renders */
{
    uac_out_half();
    uac.feed = uac.alt && usb.config && uac.flowing;
    if (!uac.feed) {
        uac.go = 0;                                     /* not read (yet / any more): prime when it is */
        return;
    }
    if (!uac.go) {                                      /* (re)start: silence ahead, then this render */
        uint32_t r = ua_r, i;
        for (i = 0; i < UA_PRIME; i++)
            ua_ring[(r + i) % UA_N] = 0;
        RING_PUBLISH();
        ua_w = (r + UA_PRIME) % UA_N;
        uac.win_min = 0xFFFFFFFFu;
        uac.win_n = 0;
        uac.rs_trim = 1.0e-3f;                          /* X0X's I2S: ~44,145 Hz (measured) */
        uac.rs_step = 1.0f + uac.rs_trim;
        uac.rs_pos = 0.0f;
        RING_PUBLISH();
        uac.go = 1;
    }
}

/* the fill just before a block goes in: the ring's low point. Each UA_WIN, the window's lowest
 * decides whether the packets owe a few frames more (fill too high) or fewer (too low). */
static void uac_window(uint32_t fill)
{
    if (fill < uac.win_min)
        uac.win_min = fill;
    if (++uac.win_n < UA_WIN)
        return;
    uac.fill_min = uac.win_min;
    if (uac.win_min < uac.fill_lo)
        uac.fill_lo = uac.win_min;
    if (uac.win_min > uac.fill_hi)
        uac.fill_hi = uac.win_min;
    {   /* fill too high: take input faster (fewer frames out per frame in), and the other way */
        float err = (float)(int32_t)((uac.win_min > 900u ? 900u : uac.win_min) - UA_MID);
        /* a step change d moves the fill ~8,400 d frames a window: proportional 1e-5 settles in a
         * few seconds, an error of 50 frames is 0.05 % (under a cent); the trim learns the drift */
        uac.rs_trim += err * 1.0e-6f;                   /* integral: the clocks' drift */
        uac.rs_trim = uac.rs_trim > 8.0e-3f ? 8.0e-3f : uac.rs_trim < -8.0e-3f ? -8.0e-3f : uac.rs_trim;
        uac.rs_step = 1.0f + uac.rs_trim + err * 1.0e-5f;
    }
    uac.windows++;
    uac.win_min = 0xFFFFFFFFu;
    uac.win_n = 0;
}

static inline int32_t uac_s16(int32_t v)
{
    return v > 32767 ? 32767 : v < -32768 ? -32768 : v;
}

static __attribute__((noinline)) void uac_tap(const int32_t *out, uint32_t n)   /* audio ISR: one block,
                                                                                  * 24-bit in int32 (X0X) */
{
    uint32_t w = ua_w, i;
    if (!uac.feed)
        return;
    uac_window(ua_fill(w, ua_r));
    for (i = 0; i < n; i++) {                            /* each frame in: as many out as the step gives */
        float *h = uac.rs_h;
        h[0] = h[2]; h[2] = h[4]; h[4] = h[6]; h[6] = (float)(out[2u * i] >> 8);
        h[1] = h[3]; h[3] = h[5]; h[5] = h[7]; h[7] = (float)(out[2u * i + 1u] >> 8);
        while (uac.rs_pos < 1.0f) {                     /* between h[2..3] and h[4..5]: cubic Hermite */
            float t = uac.rs_pos, y[2];
            int c;
            for (c = 0; c < 2; c++) {
                float xm = h[c], x0 = h[2 + c], x1 = h[4 + c], x2 = h[6 + c];
                float c1 = 0.5f * (x1 - xm), c2 = xm - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
                float c3 = 0.5f * (x2 - xm) + 1.5f * (x0 - x1);
                y[c] = ((c3 * t + c2) * t + c1) * t + x0;
            }
            if (ua_fill(w, ua_r) >= UA_N - 1u) {        /* nobody reads: drop the frame */
                uac.overruns++;
                uac.rs_pos += uac.rs_step;
                continue;
            }
            ua_ring[w] = (uint32_t)(uint16_t)uac_s16((int32_t)(y[0] + (y[0] >= 0.0f ? 0.5f : -0.5f))) |
                                       (uint32_t)(uint16_t)uac_s16((int32_t)(y[1] + (y[1] >= 0.0f ? 0.5f : -0.5f))) << 16;
            w = w + 1u == UA_N ? 0u : w + 1u;
            uac.rs_pos += uac.rs_step;
        }
        uac.rs_pos -= 1.0f;
    }
    RING_PUBLISH();
    ua_w = w;
}

/* the next packet into d: 44 / 45 frames, the 44.1 pattern, from the ring or, until it is
 * primed, silence. An empty ring repeats the last frame. Returns the frame count. */
static uint32_t uac_packet(uint32_t *d)
{
    uint32_t n = 44u, r, fill, k, i;
    uac.acc += UAC_RATE % 1000u;
    if (uac.acc >= 1000u) {
        uac.acc -= 1000u;
        n++;
    }
    if (!uac.go) {
        for (i = 0; i < n; i++)
            d[i] = 0;
        return n;
    }

    r = ua_r;
    fill = ua_fill(ua_w, r);

    RING_PUBLISH();                                     /* the slots after the index */
    k = fill < n ? fill : n;
    for (i = 0; i < k; i++)
        d[i] = ua_ring[(r + i) % UA_N];
    if (k < n) {
        uint32_t last = k ? d[k - 1u] : uac.last;
        uac.underruns++;
        for (; i < n; i++)
            d[i] = last;
    }
    uac.last = d[n - 1u];
    RING_PUBLISH();
    ua_r = (r + k) % UA_N;
    uac.pkts++;
    uac.frames += n;
    return n;
}

/* TIMER5, 2 kHz, also nested in the render: the host takes one packet per 1 ms frame; queue the
 * next one as soon as the last has gone (TxPktRdy clear). Not paced on SOF-pending (see usb_poll).
 * The ring is fed only while the host reads: it often selects alt 1 long before its first IN token,
 * and a recorder may stop reading without going back to alt 0 (a packet waiting > 20 ms). */
static void uac_out_rx(void)                            /* EP4 OUT: one packet into uo_ring */
{
    uint32_t csr, n, i, w;
    sie_wr(S_INDEX, 4);
    csr = sie_rd(S_RXCSR1) | (sie_rd(S_RXCSR2) << 8);
    if (!(csr & 1u))
        return;
    n = sie_rd(S_RXCOUNT1) | (sie_rd(S_RXCOUNT2) << 8);
    if (n > UAC_MAXP)
        n = UAC_MAXP;
    fm1_usb_rx_sync();
    n >>= 2;
    w = uo_w;
    for (i = 0; i < n; i++) {
        if (w - uo_r >= UO_N) {
            uo.overruns++;
            break;
        }
        uo_ring[w & (UO_N - 1u)] = ep4rx[i];
        w++;
    }
    RING_PUBLISH();
    uo_w = w;
    uo.pkts++;
    uo.frames += n;
    csr = (csr & ~0x164u) | 0x10u;                      /* as ep1_rx: take the packet, re-arm */
    sie_wr(S_RXCSR1, csr & 0xFFu);
    sie_wr(S_RXCSR2, csr >> 8);
}

/* audio ISR, at a half's start: the fill steers the step (proportional + learned drift) */
static void uac_out_half(void)
{
    uint32_t fill = uo_w - uo_r;
    float err;
    if (!uo.alt) {
        uo.go = 0;
        return;
    }
    if (!uo.go) {
        if (fill < (uint32_t)UO_MID)
            return;
        RING_PUBLISH();
        uo_r = uo_w - (uint32_t)UO_MID;                 /* drop what came early: start at the target */
        uo.go = 1;
        uo.pos = 0.0f;
        for (fill = 0; fill < 8u; fill++)
            uo.h[fill] = 0.0f;
        uo.trim = -1.0e-3f;                             /* the I2S runs ~44,145 Hz: host frames come slower */
        uo.step = 1.0f + uo.trim;
        return;
    }
    if (fill < UO_LOW) {                                /* the host stopped or fell far behind: re-prime */
        uo.underruns++;
        uo.go = 0;
        return;
    }
    err = (float)(int32_t)(fill - UO_MID);
    uo.trim += err * 1.0e-7f;
    uo.trim = uo.trim > 8.0e-3f ? 8.0e-3f : uo.trim < -8.0e-3f ? -8.0e-3f : uo.trim;
    uo.step = 1.0f + uo.trim + err * 1.0e-5f;
}

static inline int32_t uac_s24(int32_t v)
{
    return v > 8388607 ? 8388607 : v < -8388608 ? -8388608 : v;
}

/* audio ISR, after the MASTER volume: add the host's audio to one block (24-bit in int32) */
static __attribute__((noinline)) void uac_out_mix(int32_t *out, uint32_t n)
{
    uint32_t i, r, c;
    float *h = uo.h;
    if (!uo.go)
        return;
    r = uo_r;
    RING_PUBLISH();
    for (i = 0; i < n; i++) {
        float t;
        while (uo.pos >= 1.0f) {                        /* next ring frame */
            uint32_t f;
            if (uo_w == r) {                            /* empty: stop here, re-prime at a half's start */
                uo.underruns++;
                uo.go = 0;
                RING_PUBLISH();
                uo_r = r;
                return;
            }
            f = uo_ring[r & (UO_N - 1u)];
            r++;
            /* TIMER5 can receive while this block renders. Release each slot
             * only after its sample is local, so RX sees the space already
             * consumed instead of falsely overflowing against a stale r. */
            RING_PUBLISH();
            uo_r = r;
            h[0] = h[2]; h[2] = h[4]; h[4] = h[6]; h[6] = (float)(int16_t)(f & 0xFFFFu);
            h[1] = h[3]; h[3] = h[5]; h[5] = h[7]; h[7] = (float)(int16_t)(f >> 16);
            uo.pos -= 1.0f;
        }
        t = uo.pos;
        for (c = 0; c < 2; c++) {                       /* between h[2..3] and h[4..5]: cubic Hermite */
            float xm = h[c], x0 = h[2 + c], x1 = h[4 + c], x2 = h[6 + c];
            float c1 = 0.5f * (x1 - xm), c2 = xm - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
            float c3 = 0.5f * (x2 - xm) + 1.5f * (x0 - x1);
            float y = (((c3 * t + c2) * t + c1) * t + x0) * 256.0f;
            out[2u * i + c] = uac_s24(out[2u * i + c] + (int32_t)(y + (y >= 0.0f ? 0.5f : -0.5f)));
        }
        uo.pos += uo.step;
    }
    RING_PUBLISH();
    uo_r = r;
}

static void uac_service(void)
{
    uint32_t csr, n;
    if (!usb.up || !usb.config)
        return;
    if (uo.alt)
        uac_out_rx();
    if (!uac.alt)
        return;
    sie_wr(S_INDEX, 4);
    csr = sie_rd(S_TXCSR1);
    if (csr & 0x01u) {                                  /* still queued */
        if (uac.wait < 255u && ++uac.wait == 40u && uac.flowing) {
            uac.flowing = 0;
            uac.stalls++;
        }
        return;
    }
    if (uac.queued) {
        if (csr & 0x04u)
            uac.missed++;                               /* UnderRun: an IN token found nothing queued */
        uac.flowing = 1;
    }
    uac.queued = 1;
    uac.wait = 0;
    ep4_k ^= 1u;
    n = uac_packet(ep4tx[ep4_k]);
    fm1_usb_ep4_send(ep4tx[ep4_k], n * 4u);
    sie_wr(S_TXCSR1, 0x01);                             /* TxPktRdy (and UnderRun cleared) */
}
#endif

static void usb_poll(void)                              /* TIMER5 ISR, 2 kHz */
{
    uint32_t iu, it, ir;
    if (!usb.up)
        return;
    if (fm1_usb_sof_take()) {                           /* SOF pending: not a reliable "host is there", */
                                                        /* it keeps firing with the cable out */
        usb.sof_seen++;
        usb.no_sof = 0;
    } else if (++usb.no_sof > usb.max_gap) {
        usb.max_gap = usb.no_sof;
    }
    if (usb.config) {                                   /* the frame number only advances with a real host */
        static uint32_t tick;
        if (++tick >= 20u) {                            /* every 20 polls = 10 ms */
            uint16_t f;
            tick = 0;
            f = (uint16_t)(sie_rd(S_FRAME1) | (sie_rd(S_FRAME2) & 7u) << 8);
            if (f != usb.frame) {
                usb.frame = f;
                usb.frame_same = 0;
                usb.suspended = 0;
            } else if (++usb.frame_same >= 10u && !usb.suspended) {   /* 100 ms frozen: unplugged / host asleep */
                usb.suspended = 1;
                usb.frame_stalls++;
            }
        }
    }
    iu = sie_rd(S_INTRUSB);
#ifdef FELUCCA_LOADER
    it = sie_rd(S_INTRTX1) | sie_rd(S_INTRTX2) << 8;    /* the update loader reads both */
    ir = sie_rd(S_INTRRX1) | sie_rd(S_INTRRX2) << 8;
#else
    it = sie_rd(S_INTRTX1);                             /* EP0..7 only: skipping INTR*2 saves */
    ir = sie_rd(S_INTRRX1);                             /* 2 SIE round trips per poll */
#endif
    if (iu & 0x01u) {                                   /* suspend: the bus went idle */
        usb.suspends++;
        usb.suspended = 1;
    }
    if (iu & 0x02u)                                     /* resume */
        usb.suspended = 0;
    if (iu & 0x04u) {                                   /* bus reset */
        usb.resets++;
        sie_wr(S_FADDR, 0);
        usb.config = 0;
#if BOARD_SMK37 && !defined(FELUCCA_LOADER)
        smk_apc_host_lost();
#endif
        usb.suspended = 0;
        mo_r = mo_w;                                    /* nothing stale for the next host */
        usb.sx_on = 0;
        usb_sx_reply = 0;
#if FELUCCA_OTA
        so_r = so_w;
        sx_collect = 0;
#endif
        usb.e0_tx = 0;
        usb.has_pend_addr = 0;
#if FELUCCA_CDC
        cdc.dtr = 0;
        cdc.e0_rx = 0;
        cdc.rx_pend = 0;
#endif
#if FELUCCA_UAC
        uac.e0_rx = 0;
        uac_stream(0);
        uac_out_stream(0);
#endif
        fm1_usb_ep0_buf(ep0buf);
        sie_wr(S_INTRUSBE, 0x07);
        sie_wr(S_INTRTX1E, 0x01);
        sie_wr(S_INTRRX1E, 0);
    }
    if (it & 0x01u)
        ep0_service();
    if (ir & 0x02u)
        ep1_rx();
#ifndef FELUCCA_LOADER
    midi_link_check(&usb_link_st, usb.config && !usb.suspended, 0u);   /* unplug, host asleep, bus reset */
#endif
#if BOARD_SMK37 && !defined(FELUCCA_LOADER)
    smk_apc_usb_link((uint8_t)(usb.config && !usb.suspended));   /* CLP-18: link end clears the cells USB wrote */
    smk_apc_usb_tick();                                 /* APC cell aging in the same interrupt as the stores */
#endif
    if (usb.config)
        ep1_tx();
#if FELUCCA_CDC
    if (usb.config) {
        if (ir & 0x08u)
            cdc.rx_pend = 1;
        if (cdc.rx_pend)                                /* not every poll: 3 SIE round trips each */
            ep3_rx();
        if (cdc.dtr)
            ep3_tx();
    }
#endif
#if FELUCCA_UAC
    uac_service();
#endif
}

static void usb_attach_ready(void)                      /* reset has settled for at least 25 ms */
{
    fm1_usb_attach(ep0buf);
    sie_wr(S_POWER, 0x60);
    sie_wr(S_INTRUSBE, 0x07);                           /* suspend, resume, reset (polled) */
    sie_wr(S_INTRTX1E, 0x01);
    sie_wr(S_INTRTX2E, 0);
    sie_wr(S_INTRRX1E, 0);
    sie_wr(S_INTRRX2E, 0);
    fm1_usb_ep_enable(0x1Fu);
    usb.up = usb.timeouts < 3u;                         /* a dead SIE leaves USB off */
}

static void usb_start(void)                             /* blocking bring-up at boot */
{
    usb.timeouts = 0;
    fm1_usb_reset();
    fm1_delay_ms(25);
    usb_attach_ready();
}

/* Retry without parking foreground controls while the hardware settles. */
static void usb_retry(uint32_t now_ms)
{
    static uint32_t t, reset_at;
    static uint8_t settling;
    if (usb.up || usb.detached) { settling = 0; return; }
    if (settling) {
        if ((uint32_t)(fm1_ticks() - reset_at) < 25000u * FM1_TICKS_PER_US)
            return;
        settling = 0;
        usb_attach_ready();
        return;
    }
    if (now_ms - t < 1000u) return;
    t = now_ms;
    usb.retries++;
    usb.timeouts = 0;
    fm1_usb_reset();
    reset_at = fm1_ticks();
    settling = 1;
}

static void usb_detach(void)
{
    usb.detached = 1;
    usb.up = 0;
    fm1_usb_off();
}
