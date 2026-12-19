/* SPDX-License-Identifier: GPL-3.0-only */
/* LOOP.Y Flow 1.0.17 and 1.0.17B: the screen version (app/tzr_screen.h). Blits and fills go into the copy of the panel;
 * a viewer that decodes the messages as the viewer page does (RLE and palette tiles) ends with exactly the same
 * pixels, by SysEx and by channel 15. Checks that a SysEx message is whole within one USB batch, after the batch's
 * MIDI, on cable 1, at most 48 bytes, in seq order; that channel 15 uses only CC 102 and Poly Aftertouch on channel
 * 15; that with ACKs at most 24 messages are unacknowledged, and that a lost ACK stalls nothing; that a tile that
 * changes once goes before tiles that move all the time; that START, STOP, REFRESH and the viewer's silence work;
 * and that nothing goes out while no viewer asks. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define X0X_TZR_SCREEN 1
#define __attribute__(x)
#include "../../firmware/src/app/tzr_screen.h"
#undef __attribute__

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint16_t ref[240 * 240];                 /* what the panel shows */
static uint16_t view[240 * 240];                /* what the viewer shows */
static uint32_t rng = 12345u;
static uint32_t rnd(uint32_t n) { rng = rng * 1103515245u + 12345u; return (rng >> 8) % n; }

static void ref_blit(uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint16_t *px)
{
    for (uint32_t j = 0; j < h; j++)
        for (uint32_t i = 0; i < w; i++)
            if (x + i < 240u && y + j < 240u)
                ref[(y + j) * 240u + x + i] = px[j * w + i];
}

/* a blit as the UI makes them: flat areas, gradients, a few colours (text), and noise */
static void blit(uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    static uint16_t px[240 * 240];
    uint32_t kind = rnd(4), base = rnd(65536);
    for (uint32_t i = 0; i < w * h; i++)
        px[i] = (uint16_t)(kind == 0 ? base : kind == 1 ? base + (i % w) / 3u : kind == 2 ? base + rnd(3) * 1111u :
                           (rnd(4) ? base : rnd(65536)));
    tzr_scr_blit(x, y, w, h, px);
    ref_blit(x, y, w, h, px);
}

static void fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint16_t c)
{
    tzr_scr_fill(x, y, w, h, c);
    uint16_t sw = (uint16_t)((c >> 8) | (c << 8));
    for (uint32_t j = y; j < y + h && j < 240u; j++)
        for (uint32_t i = x; i < x + w && i < 240u; i++)
            ref[j * 240u + i] = sw;
}

/* ---- the viewer, as web/loopy_screen.html decodes ---- */
static uint32_t msgs, hellos, gaps, bytes_out, pal_msgs, rle_msgs, last_seq, got_since_ack;
static int expect = -1;
static uint8_t tile_data[225][161];
static uint32_t tile_len[225], tile_need[225];
static uint32_t stamp[225], arrived[225], now;  /* when a tile last changed on the panel, and reached the viewer */

static void put_px(uint32_t t, uint32_t p, uint16_t s) { view[((t / 15u) * 16u + p / 16u) * 240u + (t % 15u) * 16u + p % 16u] = s; }

static void pal_draw(uint32_t t)
{
    const uint8_t *d = tile_data[t];
    uint32_t k = d[0], b = k <= 1u ? 0u : k == 2u ? 1u : k <= 4u ? 2u : 4u;
    for (uint32_t p = 0; p < 256u; p++) {
        uint32_t i = b ? (d[1 + 2 * k + (p * b >> 3)] >> ((p * b) & 7u)) & ((1u << b) - 1u) : 0u;
        CHECK(i < k, "palette index %u of %u", i, k);
        put_px(t, p, (uint16_t)(d[1 + 2 * i] | d[2 + 2 * i] << 8));
    }
    arrived[t] = now;
}

static void viewer_message(const uint8_t *m, uint32_t n)
{
    CHECK(n >= 5u && m[0] == 0xF0u && m[1] == 0x7Du && m[2] == 0x4Cu && m[n - 1] == 0xF7u, "not a screen message");
    CHECK(n <= 48u, "message of %u bytes", n);
    uint32_t op = m[3] >> 5, seq = m[3] & 31u;
    msgs++;
    got_since_ack++;
    last_seq = seq;
    if (op == 1u) {
        hellos++;
        CHECK(m[4] == 2u && m[5] == 120u && m[6] == 120u && m[7] == 16u, "HELLO");
        expect = (int)((seq + 1u) & 31u);
        return;
    }
    if (expect >= 0 && (int)seq != expect)
        gaps++;
    expect = (int)((seq + 1u) & 31u);
    uint32_t nh = op == 2u ? 2u : 3u, i = 4u + nh;
    uint8_t raw[64];
    uint32_t nr = 0;
    while (i < n - 1u) {
        uint32_t top = m[i++];
        for (uint32_t j = 0; j < 7u && i < n - 1u; j++)
            raw[nr++] = (uint8_t)(m[i++] | ((top >> j) & 1u) << 7);
    }
    if (op == 0u) {
        rle_msgs++;
        uint32_t v = (uint32_t)m[4] << 14 | (uint32_t)m[5] << 7 | m[6], t = v >> 8, p = v & 255u, k = 0;
        CHECK(t < 225u, "tile %u", t);
        while (k < nr) {
            uint32_t c = raw[k++];
            if (c >= 0x80u) {
                uint16_t s = (uint16_t)(raw[k] | raw[k + 1] << 8);
                k += 2;
                for (uint32_t r = 0; r < c - 0x7Eu; r++, p++)
                    put_px(t, p, s);
            } else {
                for (uint32_t r = 0; r <= c; r++, p++, k += 2)
                    put_px(t, p, (uint16_t)(raw[k] | raw[k + 1] << 8));
            }
            CHECK(p <= 256u, "past the tile");
        }
        if (p == 256u)
            arrived[t] = now;
        return;
    }
    pal_msgs++;
    uint32_t t = (uint32_t)m[4] << 7 | m[5], off = op == 3u ? m[6] * 35u : 0u;
    CHECK(t < 225u && (op == 2u || op == 3u), "palette tile %u op %u", t, op);
    if (t >= 225u)
        return;
    if (op == 2u) {
        uint32_t k = raw[0], b = k <= 1u ? 0u : k == 2u ? 1u : k <= 4u ? 2u : 4u;
        CHECK(k >= 1u && k <= 16u, "palette of %u", k);
        tile_need[t] = 1u + 2u * k + 256u * b / 8u;
        tile_len[t] = 0;
    }
    CHECK(off == tile_len[t], "palette bytes at %u, expected %u", off, tile_len[t]);
    memcpy(tile_data[t] + off, raw, nr);
    tile_len[t] = off + nr;
    if (tile_len[t] >= tile_need[t])
        pal_draw(t);
}

/* ---- the USB batches, as ep1_tx: some MIDI first, then what tzr_scr_take adds ---- */
static uint8_t msg[64];
static uint32_t mlen, chan_n, chan_bad, batches_with_screen;
static int in_chan = 0;
/* 1.0.18: a slow viewer (inside Loopy). slow_rate: the messages it takes a second (0: all at once) */
static uint32_t slow_rate, slow_budget, pending_max, ack_loss;
static uint8_t pend[512][64];
static uint32_t pend_len[512], pend_r, pend_w;
static void deliver(const uint8_t *m, uint32_t n)
{
    if (!slow_rate) {
        viewer_message(m, n);
        return;
    }
    CHECK(pend_w - pend_r < 512u && n <= 64u, "the viewer's queue overflowed");
    memcpy(pend[pend_w % 512u], m, n);
    pend_len[pend_w % 512u] = n;
    pend_w++;
    if (pend_w - pend_r > pending_max)
        pending_max = pend_w - pend_r;
}

static void batch(uint32_t midi)
{
    uint8_t ep[64];
    uint32_t n = 0, i, first_screen = 64u, in_msg = 0;
    for (i = 0; i < midi && n < 64u; i++, n += 4u) {
        ep[n] = 0x19u;                              /* a note on cable 1, channel 10, as the drums send */
        ep[n + 1] = 0x99u; ep[n + 2] = 36u; ep[n + 3] = 100u;
    }
    uint32_t m0 = n;
    n = tzr_scr_take(ep, n);
    CHECK(n <= 64u, "batch of %u bytes", n);
    if (n > m0)
        batches_with_screen++;
    for (i = m0; i < n; i += 4u) {
        uint32_t cin = ep[i] & 15u, cable = ep[i] >> 4;
        if (first_screen == 64u)
            first_screen = i;
        CHECK(cable == 1u, "screen on cable %u", cable);
        if (cin == 0xBu || cin == 0xAu) {           /* channel 15 */
            if (cin == 0xBu) {
                CHECK(ep[i + 1] == 0xBEu && ep[i + 2] == 0x66u && ep[i + 3] <= 46u, "a CC that isn't the start");
                if (in_chan) chan_bad++;
                mlen = 0;
                msg[mlen++] = 0xF0u;
                chan_n = ep[i + 3];
                in_chan = 1;
            } else {
                CHECK(ep[i + 1] == 0xAEu && in_chan, "Poly AT outside a message");
                for (uint32_t k = 0; k < 2u && mlen - 1u < chan_n; k++)
                    msg[mlen++] = ep[i + 2 + k];
            }
            bytes_out += 4u;
            if (in_chan && mlen - 1u >= chan_n) {
                msg[mlen++] = 0xF7u;
                deliver(msg, mlen);
                in_chan = 0;
            }
            continue;
        }
        CHECK(cin >= 4u && cin <= 7u, "CIN %u", cin);
        uint32_t nb = cin == 4u || cin == 7u ? 3u : cin == 6u ? 2u : 1u;
        for (uint32_t k = 0; k < nb; k++) {
            uint8_t b = ep[i + 1 + k];
            if (b == 0xF0u) { mlen = 0; in_msg = 1; }
            if (mlen < sizeof msg)
                msg[mlen++] = b;
        }
        bytes_out += nb;
        if (cin != 4u) {
            CHECK(in_msg, "a message's end without its start in the batch");
            deliver(msg, mlen);
            in_msg = 0;
        }
    }
    CHECK(!in_msg, "a message split across batches");
    CHECK(first_screen >= m0, "screen before the MIDI");
}

static uint32_t alive, speed = 1u, mode, acking, claims = 1u, max_unacked;   /* claims: START says it ACKs */
static void run(uint32_t passes, uint32_t midi_every)
{
    for (uint32_t i = 0; i < passes; i++) {
        if (alive && i % 2u == 0 && now % 1000u == 0)
            tzr_scr_cmd(0x70u, (uint8_t)speed, (uint8_t)mode, (uint8_t)claims);
        tzr_scr_poll(now, "1.0.18");
        batch(midi_every && i % midi_every == 0 ? 1u + rnd(16) : 0u);
        if (tzr_scr_sent - tzr_scr_acked > max_unacked)
            max_unacked = tzr_scr_sent - tzr_scr_acked;
        if (slow_rate && i % 2u == 0) {             /* the slow viewer takes what it can this millisecond */
            slow_budget += slow_rate;
            while (slow_budget >= 1000u && pend_r != pend_w) {
                viewer_message(pend[pend_r % 512u], pend_len[pend_r % 512u]);
                pend_r++;
                slow_budget -= 1000u;
            }
            if (pend_r == pend_w && slow_budget > 1000u)
                slow_budget = 1000u;
        }
        if (acking && got_since_ack && (got_since_ack >= 8u || i % 40u == 0)) {
            if (!ack_loss || rnd(ack_loss))         /* one ACK in ack_loss goes missing */
                tzr_scr_cmd(0x73u, (uint8_t)last_seq, (uint8_t)mode, 0u);
            got_since_ack = 0;
        }
        if (i % 2u == 0)
            now++;                                  /* ep1_tx at 2 kHz: two batches a millisecond */
    }
}

static int same(void) { return !memcmp(view, ref, sizeof ref); }

int main(void)
{
    /* the copy of the panel follows every blit and fill, at the edges too */
    for (int i = 0; i < 400; i++) {
        uint32_t w = 1u + rnd(240), h = 1u + rnd(240), x = rnd(240), y = rnd(240);
        if (rnd(4) == 0)
            fill(x, y, w, h, (uint16_t)rnd(65536));
        else
            blit(x, y, w, h);
    }
    CHECK(!memcmp(tzr_scr_fb, ref, sizeof ref), "the copy of the panel");

    /* no viewer: nothing goes out */
    run(4000, 3);
    CHECK(msgs == 0 && bytes_out == 0, "%u messages with no viewer", msgs);

    /* START by SysEx, with ACKs: HELLO, then the whole screen, MIDI first in every batch */
    acking = 1;
    tzr_scr_cmd(0x70u, 1u, 0u, 1u);
    alive = 1;
    run(20000, 3);
    CHECK(hellos == 1u, "%u HELLO", hellos);
    CHECK(same(), "the viewer's screen after START");
    CHECK(gaps == 0, "%u gaps in seq", gaps);
    CHECK(max_unacked <= TZR_SCR_WIN, "%u messages unacknowledged", max_unacked);
    printf("SysEx, full screen: %u messages (%u palette, %u RLE), %u bytes\n", msgs, pal_msgs, rle_msgs, bytes_out);

    /* the screen changes while it streams: the viewer ends with the newest pixels */
    for (int r = 0; r < 30; r++) {
        for (int i = 0; i < 6; i++)
            blit(rnd(200), rnd(200), 1u + rnd(48), 1u + rnd(16));
        run(200, 2);
    }
    run(20000, 2);
    CHECK(same(), "the viewer's screen after changes");

    /* what changes once goes first: the top rows move all the time, one tile below changes once */
    {
        uint32_t worst = 0;
        for (int round = 0; round < 20; round++) {
            for (int f = 0; f < 6; f++) {              /* 6 frames of animation: 60 tiles change each frame */
                blit(0, 0, 240, 64);
                run(32, 3);
            }
            uint32_t t = 150u + (uint32_t)rnd(60), x = (t % 15u) * 16u, y = (t / 15u) * 16u;
            blit(x, y, 16, 16);                         /* a pad pressed: its tile changes once */
            stamp[t] = now;
            arrived[t] = 0;
            for (int f = 0; f < 10 && !arrived[t]; f++) {
                blit(0, 0, 240, 64);
                run(32, 3);
            }
            uint32_t lag = arrived[t] ? arrived[t] - stamp[t] : 999u;
            if (lag > worst) worst = lag;
        }
        CHECK(worst <= 40u, "a tile that changed once waited %u ms behind the moving ones", worst);
        printf("a tile that changes once, while 60 others move: at most %u ms\n", worst);
        run(20000, 0);
        CHECK(same(), "after the animation");
    }

    /* a lost ACK stalls nothing: no ACK for a while, then it goes on */
    acking = 0;
    blit(0, 0, 240, 240);
    uint32_t m0 = msgs;
    run(2000, 0);                                   /* 1 s: the window, then 300 ms, then the window again... */
    CHECK(msgs - m0 >= TZR_SCR_WIN && msgs - m0 < 200u, "%u messages without ACKs in 1 s", msgs - m0);
    acking = 1;
    run(20000, 0);
    CHECK(same(), "after ACKs came back");

    /* channel 15, as a viewer inside an AUv3 host: the same pixels */
    mode = 1;
    tzr_scr_cmd(0x71u, 0u, 1u, 0u);                 /* STOP, then START on channel 15 */
    run(10, 0);
    tzr_scr_cmd(0x70u, 1u, 1u, 0u);
    memset(view, 0, sizeof view);
    m0 = msgs;
    uint32_t b0 = bytes_out;
    run(40000, 3);
    CHECK(same(), "the viewer's screen on channel 15");
    CHECK(chan_bad == 0, "%u channel messages cut short", chan_bad);
    CHECK(hellos == 2u, "%u HELLO", hellos);
    printf("channel 15, full screen: %u messages, %u bytes\n", msgs - m0, bytes_out - b0);
    for (int r = 0; r < 20; r++) {
        blit(rnd(220), rnd(220), 1u + rnd(20), 1u + rnd(20));
        run(100, 2);
    }
    run(20000, 2);
    CHECK(same(), "channel 15 after changes");

    /* STOP, and silence: no more messages */
    mode = 0;
    tzr_scr_cmd(0x72u, 0u, 0u, 0u);
    tzr_scr_cmd(0x71u, 0u, 0u, 0u);
    alive = 0;
    run(10, 0);
    in_chan = 0;
    m0 = msgs;
    run(4000, 0);
    CHECK(msgs == m0, "%u messages after STOP", msgs - m0);
    tzr_scr_cmd(0x70u, 1u, 0u, 1u);
    run(100, 0);
    CHECK(msgs > m0, "START again");
    CHECK(hellos == 3u, "%u HELLO", hellos);
    blit(0, 0, 240, 240);
    run(16000, 0);                                  /* 8 s without a START, but ACKs: it goes on */
    uint32_t m1 = msgs;
    blit(0, 0, 240, 240);
    run(4000, 0);
    CHECK(msgs > m1, "ACKs keep the screen going");
    acking = 0;
    run(22000, 0);                                  /* 11 s without a word from the viewer */
    m1 = msgs;
    blit(0, 0, 240, 240);
    run(4000, 0);
    CHECK(msgs == m1, "%u messages after 11 s of silence", msgs - m1);

    /* 1.0.18: a slow viewer never gets behind. Ten minutes of a screen that moves all the time, inside Loopy (channel
     * 15, one message in 32 batches); the viewer takes 40 messages a second and one ACK in ten goes missing. The
     * keyboard keeps no more than its window waiting, and something reaches the viewer every 2 s at least. */
    {
        uint32_t quiet = 0, stall = 0, last = msgs, g0 = gaps;
        mode = 1; acking = 1; alive = 1; claims = 1; speed = 32u; slow_rate = 40u; ack_loss = 10u; pending_max = 0;
        tzr_scr_cmd(0x70u, 32u, 1u, 1u);
        for (int s = 0; s < 600 * 8; s++) {
            blit(rnd(200), rnd(200), 1u + rnd(40), 1u + rnd(40));
            run(250, 0);                                /* 125 ms */
            if (msgs == last) {
                if (++quiet > stall)
                    stall = quiet;
            } else
                quiet = 0;
            last = msgs;
        }
        CHECK(pending_max <= TZR_SCR_WIN + 1u, "%u messages waited for the slow viewer", pending_max);
        CHECK(stall * 125u <= 2000u, "nothing reached the viewer for %u ms", stall * 125u);
        CHECK(gaps == g0, "%u gaps", gaps - g0);
        slow_rate = 0; ack_loss = 0;
        while (pend_r != pend_w) {
            viewer_message(pend[pend_r % 512u], pend_len[pend_r % 512u]);
            pend_r++;
        }
        run(60000, 0);
        CHECK(same(), "after ten minutes with a slow viewer");
        printf("a slow viewer, ten minutes inside Loopy: at most %u messages waiting, nothing for at most %u ms\n",
               pending_max, stall * 125u);
    }

    printf("%s: %u messages, %u batches with the screen\n", fails ? "FAIL" : "PASS", msgs, batches_with_screen);
    return fails ? 1 : 0;
}
