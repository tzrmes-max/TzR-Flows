/* SPDX-License-Identifier: GPL-3.0-only */
/* LOOP.Y Flow 1.0.17: the screen version (app/tzr_screen.h). Blits and fills go into the copy of the panel; a
 * viewer that decodes the messages the way the viewer page does ends with exactly the same pixels. Checks that
 * every message is whole within one USB batch, after the batch's MIDI, on cable 1, at most 48 bytes, in seq order;
 * that the viewer's START, STOP, REFRESH and its silence work; and that nothing goes out while no viewer asks. */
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

/* a blit as the UI makes them: flat areas, gradients and noise */
static void blit(uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    static uint16_t px[240 * 240];
    uint32_t kind = rnd(3), base = rnd(65536);
    for (uint32_t i = 0; i < w * h; i++)
        px[i] = (uint16_t)(kind == 0 ? base : kind == 1 ? base + (i % w) / 3u : (rnd(4) ? base : rnd(65536)));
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
static uint8_t msg[64];
static uint32_t mlen, msgs, hellos, gaps, bytes_out;
static int expect = -1;

static void viewer_message(const uint8_t *m, uint32_t n)
{
    CHECK(n >= 5u && m[0] == 0xF0u && m[1] == 0x7Du && m[2] == 0x4Cu && m[n - 1] == 0xF7u, "not a screen message");
    CHECK(n <= 48u, "message of %u bytes", n);
    uint32_t op = m[3] >> 5, seq = m[3] & 31u;
    msgs++;
    if (op == 1u) {
        hellos++;
        CHECK(m[4] == 1u && m[5] == 120u && m[6] == 120u && m[7] == 16u, "HELLO");
        expect = (int)((seq + 1u) & 31u);
        return;
    }
    if (expect >= 0 && (int)seq != expect)
        gaps++;
    expect = (int)((seq + 1u) & 31u);
    CHECK(op == 0u, "op %u", op);
    uint32_t v = (uint32_t)m[4] << 14 | (uint32_t)m[5] << 7 | m[6], t = v >> 8, p = v & 255u;
    CHECK(t < 225u, "tile %u", t);
    uint8_t raw[64];
    uint32_t nr = 0, i = 7;
    while (i < n - 1u) {
        uint32_t top = m[i++];
        for (uint32_t j = 0; j < 7u && i < n - 1u; j++)
            raw[nr++] = (uint8_t)(m[i++] | ((top >> j) & 1u) << 7);
    }
    uint32_t tx = (t % 15u) * 16u, ty = (t / 15u) * 16u, k = 0;
    while (k < nr) {
        uint32_t c = raw[k++];
        if (c >= 0x80u) {
            uint16_t s = (uint16_t)(raw[k] | raw[k + 1] << 8);
            k += 2;
            for (uint32_t r = 0; r < c - 0x7Eu; r++, p++)
                view[(ty + p / 16u) * 240u + tx + p % 16u] = s;
        } else {
            for (uint32_t r = 0; r <= c; r++, p++, k += 2)
                view[(ty + p / 16u) * 240u + tx + p % 16u] = (uint16_t)(raw[k] | raw[k + 1] << 8);
        }
        CHECK(p <= 256u, "past the tile");
    }
}

/* one USB batch: some MIDI first (as ep1_tx does), then what tzr_scr_take adds */
static uint32_t batches_with_screen;
static void batch(uint32_t midi)
{
    uint8_t ep[64];
    uint32_t n = 0, i, first_screen = 64u, in_msg = 0;
    for (i = 0; i < midi && n < 64u; i++, n += 4u) {
        ep[n] = 0x19u;                              /* a note on cable 1, as the drums send */
        ep[n + 1] = 0x99u; ep[n + 2] = 36u; ep[n + 3] = 100u;
    }
    uint32_t m0 = n;
    n = tzr_scr_take(ep, n);
    CHECK(n <= 64u, "batch of %u bytes", n);
    if (n > m0)
        batches_with_screen++;
    for (i = 0; i < n; i += 4u) {
        uint32_t cin = ep[i] & 15u, cable = ep[i] >> 4;
        if (cin < 4u || cin > 7u)
            continue;                               /* the MIDI */
        if (first_screen == 64u)
            first_screen = i;
        CHECK(cable == 1u, "screen on cable %u", cable);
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
            viewer_message(msg, mlen);
            in_msg = 0;
        }
    }
    CHECK(!in_msg, "a message split across batches");
    CHECK(first_screen >= m0, "screen before the MIDI");
}

static uint32_t now, alive, speed = 1u;           /* alive: the viewer says START every second */
static void run(uint32_t passes, uint32_t midi_every)
{
    for (uint32_t i = 0; i < passes; i++) {
        if (alive && i % 2u == 0 && now % 1000u == 0)
            tzr_scr_cmd(0x70u, (uint8_t)speed);
        tzr_scr_poll(now, "1.0.17");
        batch(midi_every && i % midi_every == 0 ? 1u + rnd(16) : 0u);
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

    /* START: HELLO, then the whole screen, MIDI first in every batch */
    tzr_scr_cmd(0x70u, 1u);
    alive = 1;
    run(20000, 3);
    CHECK(hellos == 1u, "%u HELLO", hellos);
    CHECK(same(), "the viewer's screen after START");
    CHECK(gaps == 0, "%u gaps in seq", gaps);
    printf("full screen: %u messages, %u bytes\n", msgs, bytes_out);

    /* the screen changes while it streams: the viewer ends with the newest pixels */
    for (int r = 0; r < 30; r++) {
        for (int i = 0; i < 6; i++)
            blit(rnd(200), rnd(200), 1u + rnd(48), 1u + rnd(16));
        run(200, 2);
    }
    run(20000, 2);
    CHECK(same(), "the viewer's screen after changes");

    /* speed: one message every 4 batches */
    uint32_t m0 = msgs;
    speed = 4u;
    tzr_scr_cmd(0x70u, 4u);
    tzr_scr_cmd(0x72u, 0u);                         /* REFRESH: all of it again */
    run(400, 0);
    CHECK(msgs - m0 >= 95u && msgs - m0 <= 101u, "%u messages in 400 batches at speed 4", msgs - m0);
    run(40000, 0);
    CHECK(same(), "after REFRESH");

    /* STOP, and silence: no more messages */
    tzr_scr_cmd(0x72u, 0u);
    tzr_scr_cmd(0x71u, 0u);
    alive = 0;
    m0 = msgs;
    run(4000, 0);
    CHECK(msgs == m0, "%u messages after STOP", msgs - m0);
    tzr_scr_cmd(0x70u, 1u);
    run(100, 0);
    CHECK(msgs > m0, "START again");
    CHECK(hellos == 2u, "%u HELLO", hellos);
    m0 = msgs;
    blit(0, 0, 240, 240);
    run(10000, 0);                                  /* 5 s without a keep-alive */
    uint32_t m1 = msgs;
    blit(0, 0, 240, 240);
    run(4000, 0);
    CHECK(msgs == m1, "%u messages after 4 s of silence", msgs - m1);

    printf("%s: %u messages, %u batches with the screen\n", fails ? "FAIL" : "PASS", msgs, batches_with_screen);
    return fails ? 1 : 0;
}
