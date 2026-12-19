/* SPDX-License-Identifier: GPL-3.0-only */
/* LOOP.Y Flow 1.0.17: the screen version (X0X_TZR_SCREEN=1, a package of its own; the main package is built with 0
 * and has none of this). The keyboard's screen goes to a viewer page, live, while the viewer asks for it.
 *
 * - lcd.c hands every pixel the panel gets to tzr_scr_blit and tzr_scr_fill: a copy of the panel (tzr_scr_fb, in
 *   the pool) and a dirty mark for each 16 x 16 tile it touches.
 * - The main loop (tzr_scr_poll) turns dirty tiles into messages while the queue has room. A tile is read when it
 *   is queued, so the viewer gets its newest pixels, and a tile that changes again before then goes once.
 * - ep1_tx (usb.c) adds one whole message after the MIDI of its batch, on LOOP.Y Drums (USB cable 1): never before
 *   MIDI, and never split (a message is at most 16 packets, one batch), so no note can land inside it. Nothing goes
 *   to Bluetooth or the TRS jack, and nothing at all while no viewer asks.
 * - The viewer asks on LOOP.Y Control: F0 7D 4C 70 [speed] F7 starts (and keeps going: again at least every 4 s),
 *   71 stops, 72 sends the whole screen again (the viewer missed a message). speed 1 to 16: one message every
 *   speed batches of ep1_tx (2,000 a second), 4 when it's missing.
 *
 * Messages to the viewer: F0 7D 4C <op << 5 | seq> ... F7, seq counting 0 to 31, one more for each message.
 *   op 0, TILE: three bytes, tile << 8 | first pixel, 7 bits each, high first. Then the pixels from there, as RLE
 *         bytes in 7-bit groups: a byte with the top bits of up to 7 bytes (bit i for byte i), then those bytes
 *         with the top bit cleared. RLE: c < 0x80, c + 1 pixels follow; c >= 0x80, the next pixel, c - 0x7E times.
 *         A pixel is 2 bytes, RGB565, high byte first. The pixels fill the tile row by row (tile t is at column
 *         t % 15, row t / 15, 16 x 16 pixels), from the first pixel on; a run never crosses two messages.
 *   op 1, HELLO: 1 (the protocol), 120 and 120 (the screen / 2), 16 (the tile), then the firmware's version. */
#ifndef TZR_SCREEN_H
#define TZR_SCREEN_H
#ifndef X0X_TZR_SCREEN
#define X0X_TZR_SCREEN 0
#endif
#if X0X_TZR_SCREEN

#define TZR_SCR_N 240u
#define TZR_SCR_T 16u
#define TZR_SCR_TC (TZR_SCR_N / TZR_SCR_T)                /* 15 tiles a row */
#define TZR_SCR_TILES (TZR_SCR_TC * TZR_SCR_TC)           /* 225 */
#define TZR_SCR_MSG 48u                                   /* bytes in a message at most: 16 USB-MIDI packets */
#define TZR_SCR_RAW 35u                                   /* RLE bytes in a message: 5 groups of 7 */
#define TZR_SCR_Q 2048u                                   /* the queue: a length byte, then the message */
#define TZR_SCR_KEEP_MS 4000u                             /* no word from the viewer that long: stop */
#define TZR_SCR_PUBLISH() __asm__ volatile("" ::: "memory")

static uint16_t tzr_scr_fb[TZR_SCR_N * TZR_SCR_N] __attribute__((section(".pool")));  /* as the panel gets it */
static uint8_t tzr_scr_q[TZR_SCR_Q] __attribute__((section(".pool")));
static uint32_t tzr_scr_dirty[(TZR_SCR_TILES + 31u) / 32u];
static volatile uint32_t tzr_scr_qw, tzr_scr_qr;          /* the main loop writes, ep1_tx (TIMER5) reads */
static volatile uint32_t tzr_scr_rx_start, tzr_scr_rx_stop, tzr_scr_rx_refresh;  /* counted by the USB ISR */
static volatile uint8_t tzr_scr_on, tzr_scr_div = 4u;
static uint32_t tzr_scr_seen, tzr_scr_next;
static uint8_t tzr_scr_seq, tzr_scr_hello;

static void tzr_scr_mark(uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    uint32_t tx, ty, tx1 = (x + w - 1u) / TZR_SCR_T, ty1 = (y + h - 1u) / TZR_SCR_T;
    for (ty = y / TZR_SCR_T; ty <= ty1; ty++)
        for (tx = x / TZR_SCR_T; tx <= tx1; tx++) {
            uint32_t t = ty * TZR_SCR_TC + tx;
            tzr_scr_dirty[t >> 5] |= 1u << (t & 31u);
        }
}

/* lcd.c: the pixels of a blit (px: w x h, byte-swapped as the panel takes them) */
static void tzr_scr_blit(uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint16_t *px)
{
    uint32_t r, i, cw = w, ch = h;
    if (!w || !h || x >= TZR_SCR_N || y >= TZR_SCR_N)
        return;
    if (x + cw > TZR_SCR_N)
        cw = TZR_SCR_N - x;
    if (y + ch > TZR_SCR_N)
        ch = TZR_SCR_N - y;
    for (r = 0; r < ch; r++) {
        uint16_t *d = &tzr_scr_fb[(y + r) * TZR_SCR_N + x];
        const uint16_t *s = px + r * w;
        for (i = 0; i < cw; i++)
            d[i] = s[i];
    }
    tzr_scr_mark(x, y, cw, ch);
}

/* lcd.c: a fill (c as RGB565; the panel gets it byte-swapped) */
static void tzr_scr_fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint16_t c)
{
    uint32_t r, i;
    uint16_t sw = (uint16_t)((c >> 8) | (c << 8));
    if (!w || !h || x >= TZR_SCR_N || y >= TZR_SCR_N)
        return;
    if (x + w > TZR_SCR_N)
        w = TZR_SCR_N - x;
    if (y + h > TZR_SCR_N)
        h = TZR_SCR_N - y;
    for (r = 0; r < h; r++)
        for (i = 0; i < w; i++)
            tzr_scr_fb[(y + r) * TZR_SCR_N + x + i] = sw;
    tzr_scr_mark(x, y, w, h);
}

/* usb.c sysex_byte (the USB ISR), a viewer's message on LOOP.Y Control: F0 7D 4C op [arg] F7 */
static void tzr_scr_cmd(uint8_t op, uint8_t arg)
{
    if (op == 0x70u) {
        if (arg >= 1u && arg <= 16u)
            tzr_scr_div = arg;
        tzr_scr_rx_start++;
    } else if (op == 0x71u) {
        tzr_scr_rx_stop++;
    } else if (op == 0x72u) {
        tzr_scr_rx_refresh++;
    }
}

static uint32_t tzr_scr_room(void) { return TZR_SCR_Q - (tzr_scr_qw - tzr_scr_qr); }

/* One message into the queue, whole or not at all: head bytes as they are, raw bytes in 7-bit groups */
static int tzr_scr_put(uint32_t op, const uint8_t *head, uint32_t nh, const uint8_t *raw, uint32_t nr)
{
    uint8_t m[TZR_SCR_MSG + 8u];
    uint32_t n = 0, i, j, w;
    m[n++] = 0xF0u;
    m[n++] = 0x7Du;                                       /* non-commercial */
    m[n++] = 0x4Cu;                                       /* 'L': LOOP.Y Flow's screen */
    m[n++] = (uint8_t)((op << 5) | (tzr_scr_seq & 31u));
    for (i = 0; i < nh; i++)
        m[n++] = head[i] & 0x7Fu;
    for (i = 0; i < nr; i += 7u) {
        uint32_t k = nr - i < 7u ? nr - i : 7u, top = 0;
        for (j = 0; j < k; j++)
            top |= (uint32_t)(raw[i + j] >> 7) << j;
        m[n++] = (uint8_t)top;
        for (j = 0; j < k; j++)
            m[n++] = raw[i + j] & 0x7Fu;
    }
    m[n++] = 0xF7u;
    if (n > TZR_SCR_MSG || tzr_scr_room() < n + 1u)
        return 0;
    w = tzr_scr_qw;
    tzr_scr_q[w % TZR_SCR_Q] = (uint8_t)n;
    for (i = 0; i < n; i++)
        tzr_scr_q[(w + 1u + i) % TZR_SCR_Q] = m[i];
    TZR_SCR_PUBLISH();
    tzr_scr_qw = w + 1u + n;
    tzr_scr_seq++;
    return 1;
}

static void tzr_scr_flush(uint32_t t, uint32_t first, const uint8_t *raw, uint32_t nr)
{
    uint32_t v = t << 8 | first;
    uint8_t head[3] = {(uint8_t)(v >> 14), (uint8_t)(v >> 7), (uint8_t)v};
    tzr_scr_put(0u, head, 3u, raw, nr);
}

/* Tile t into TILE messages (16 at most), or nothing if the queue has no room for them */
static int tzr_scr_tile(uint32_t t)
{
    const uint16_t *fb = &tzr_scr_fb[(t / TZR_SCR_TC) * TZR_SCR_T * TZR_SCR_N + (t % TZR_SCR_TC) * TZR_SCR_T];
    uint8_t raw[TZR_SCR_RAW];
    uint32_t p = 0, first = 0, nr = 0;
#define TZR_SCR_PX(i) fb[((i) >> 4) * TZR_SCR_N + ((i) & 15u)]
    if (tzr_scr_room() < 16u * (TZR_SCR_MSG + 1u))
        return 0;
    while (p < 256u) {
        uint16_t c = TZR_SCR_PX(p);
        uint32_t run = 1, k, j;
        while (p + run < 256u && run < 129u && TZR_SCR_PX(p + run) == c)
            run++;
        if (nr + 3u > TZR_SCR_RAW) {                      /* a run needs 3 bytes at least: the next message */
            tzr_scr_flush(t, first, raw, nr);
            first = p;
            nr = 0;
        }
        if (run >= 2u) {                                  /* the same pixel, run times */
            raw[nr++] = (uint8_t)(0x7Eu + run);
            raw[nr++] = (uint8_t)c;                       /* memory order: the high byte first */
            raw[nr++] = (uint8_t)(c >> 8);
            p += run;
            continue;
        }
        k = 1;                                            /* pixels as they are, up to where a repeat starts */
        while (p + k < 256u && k < 128u && !(p + k + 1u < 256u && TZR_SCR_PX(p + k) == TZR_SCR_PX(p + k + 1u)))
            k++;
        if (k > (TZR_SCR_RAW - nr - 1u) / 2u)
            k = (TZR_SCR_RAW - nr - 1u) / 2u;
        raw[nr++] = (uint8_t)(k - 1u);
        for (j = 0; j < k; j++) {
            uint16_t s = TZR_SCR_PX(p + j);
            raw[nr++] = (uint8_t)s;
            raw[nr++] = (uint8_t)(s >> 8);
        }
        p += k;
    }
#undef TZR_SCR_PX
    tzr_scr_flush(t, first, raw, nr);
    return 1;
}

static void tzr_scr_all(void)
{
    uint32_t i;
    for (i = 0; i < TZR_SCR_TILES; i++)
        tzr_scr_dirty[i >> 5] |= 1u << (i & 31u);
}

/* The main loop, every pass: the viewer's requests, then a few dirty tiles while the queue has room */
static void tzr_scr_poll(uint32_t now, const char *version)
{
    static uint32_t starts, stops, refreshes;
    uint32_t s = tzr_scr_rx_start, x = tzr_scr_rx_stop, f = tzr_scr_rx_refresh, k;
    if (x != stops) {
        stops = x;
        tzr_scr_on = 0;
    }
    if (s != starts) {
        starts = s;
        tzr_scr_seen = now;
        if (!tzr_scr_on) {
            tzr_scr_all();
            tzr_scr_hello = 1;
            tzr_scr_next = 0;
            tzr_scr_on = 1;
        }
    }
    if (f != refreshes) {
        refreshes = f;
        tzr_scr_all();
    }
    if (tzr_scr_on && now - tzr_scr_seen > TZR_SCR_KEEP_MS)
        tzr_scr_on = 0;
    if (!tzr_scr_on)
        return;
    if (tzr_scr_hello) {
        uint8_t head[4 + 12];
        uint32_t n = 4;
        head[0] = 1u;
        head[1] = head[2] = (uint8_t)(TZR_SCR_N / 2u);
        head[3] = (uint8_t)TZR_SCR_T;
        while (version && *version && n < sizeof head)
            head[n++] = (uint8_t)*version++;
        if (!tzr_scr_put(1u, head, n, 0, 0))
            return;
        tzr_scr_hello = 0;
    }
    for (k = 0; k < 4u; k++) {
        uint32_t i, t = TZR_SCR_TILES;
        for (i = 0; i < TZR_SCR_TILES; i++) {
            uint32_t c = (tzr_scr_next + i) % TZR_SCR_TILES;
            if (tzr_scr_dirty[c >> 5] & (1u << (c & 31u))) {
                t = c;
                break;
            }
        }
        if (t == TZR_SCR_TILES || !tzr_scr_tile(t))
            return;
        tzr_scr_dirty[t >> 5] &= ~(1u << (t & 31u));
        tzr_scr_next = t + 1u;
    }
}

/* ep1_tx (TIMER5): after the batch's MIDI (n bytes in ep), one whole message, as packets on cable 1 */
static uint32_t tzr_scr_take(uint8_t *ep, uint32_t n)
{
    static uint8_t tick;
    uint32_t r = tzr_scr_qr, len, i, j;
    if (!tzr_scr_on || r == tzr_scr_qw)
        return n;
    if (++tick < tzr_scr_div)
        return n;
    len = tzr_scr_q[r % TZR_SCR_Q];
    if (n + (len + 2u) / 3u * 4u > 64u)
        return n;                                         /* not in this batch: the next one */
    tick = 0;
    for (i = 0; i < len; i += 3u) {
        uint32_t k = len - i >= 3u ? 3u : len - i;
        uint32_t cin = k == 3u && len - i > 3u ? 4u : k == 1u ? 5u : k == 2u ? 6u : 7u;
        ep[n] = (uint8_t)(0x10u | cin);                   /* cable 1: LOOP.Y Drums */
        for (j = 0; j < 3u; j++)
            ep[n + 1u + j] = j < k ? tzr_scr_q[(r + 1u + i + j) % TZR_SCR_Q] : 0u;
        n += 4u;
    }
    TZR_SCR_PUBLISH();
    tzr_scr_qr = r + 1u + len;
    return n;
}
#define TZR_SCR_PENDING() (tzr_scr_on && tzr_scr_qr != tzr_scr_qw)

#endif /* X0X_TZR_SCREEN */
#endif /* TZR_SCREEN_H */
