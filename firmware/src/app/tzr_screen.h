/* SPDX-License-Identifier: GPL-3.0-only */
/* LOOP.Y Flow 1.0.17: the screen version (X0X_TZR_SCREEN=1, a package of its own; the main package is built with 0
 * and has none of this), ALPHA. The keyboard's screen goes to a viewer page, live, while the viewer asks for it.
 * 1.0.17B: what changes once goes before what moves all the time, a tile with few colours goes as a palette, the
 * viewer acknowledges what it got (the keyboard never runs ahead of it), and a viewer inside an AUv3 host, where
 * iOS passes no SysEx, gets the same messages on channel 15.
 *
 * - lcd.c hands every pixel the panel gets to tzr_scr_blit and tzr_scr_fill: a copy of the panel (tzr_scr_fb, in
 *   the pool) and a dirty mark for each 16 x 16 tile it touches. A tile's heat rises each time it changes and cools
 *   by a quarter every 64 ms: a tile that moves all the time is hot.
 * - The main loop (tzr_scr_poll) turns dirty tiles into messages, the coolest first (one pick in four goes in turn,
 *   so the hot ones move too), while less than 640 bytes wait to go: a tile is read when it is queued, so the
 *   viewer gets the newest pixels, and a tile that just changed never waits behind a long queue.
 * - ep1_tx (usb.c) adds the screen after the MIDI of its batch, never before MIDI: on LOOP.Y Screen (USB cable 2), the
 *   viewer's own port (1.0.20, the owner's request: 1.0.17 to 1.0.19 sent it on LOOP.Y Drums, among the drums).
 *   SysEx: one whole message, never split (at most 16 packets, one batch), so no note lands inside it. Channel 15:
 *   CC 102 = the message's length, then Poly Aftertouch pairs of its bytes; notes on other channels may come
 *   between. Nothing goes to Bluetooth or the TRS jack, and nothing at all while no viewer asks.
 * - The viewer, on LOOP.Y Screen (1.0.20; LOOP.Y Control and LOOP.Y Drums still take it): SysEx F0 7D 4C op [arg
 *   [flags]] F7 (on Control or Screen), or channel 15's CC 103 to
 *   106 (= op 70 to 73), its value the arg. 70 START (again at least every 10 s, or ACKs; arg 1 to 127: one message every arg
 *   batches of ep1_tx, 2,000 a second; flags bit 0: it acknowledges), 71 STOP, 72 REFRESH (all of it again), 73 ACK (arg:
 *   the seq of its newest message). START by SysEx: the screen goes as SysEx; by CC: on channel 15. With ACKs the
 *   keyboard keeps at most 24 messages unacknowledged (300 ms without an ACK: one more, to ask).
 *
 * Messages to the viewer: F0 7D 4C <op << 5 | seq> ... F7, seq counting 0 to 31, one more for each message.
 *   op 0, TILE: three bytes, tile << 8 | first pixel, 7 bits each, high first. Then the pixels from there, as RLE
 *         bytes in 7-bit groups: a byte with the top bits of up to 7 bytes (bit i for byte i), then those bytes
 *         with the top bit cleared. RLE: c < 0x80, c + 1 pixels follow; c >= 0x80, the next pixel, c - 0x7E times.
 *         A pixel is 2 bytes, RGB565, high byte first. The pixels fill the tile row by row (tile t is at column
 *         t % 15, row t / 15, 16 x 16 pixels), from the first pixel on; a run never crosses two messages.
 *   op 1, HELLO: 2 (the protocol), 120 and 120 (the screen / 2), 16 (the tile), then the firmware's version.
 *   op 2, PALETTE: two bytes, the tile (t >> 7, t & 127), then in 7-bit groups: k (1 to 16 colours), k pixels,
 *         then each pixel's index, LSB first, in 0 (k = 1), 1 (k = 2), 2 (k <= 4) or 4 bits.
 *   op 3, PALETTE, more: the tile (two bytes), the part's number c (its bytes start at 35 c), then those bytes as
 *         op 2's. A message holds 35 of these bytes: 1 colour to 16 colours, 1 to 5 messages. */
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
#define TZR_SCR_RAW 35u                                   /* data bytes in a message: 5 groups of 7 */
#define TZR_SCR_Q 2048u                                   /* the queue: a length byte, then the message */
#define TZR_SCR_KEEP_MS 10000u                            /* no word from the viewer that long: stop */
#define TZR_SCR_WIN 24u                                   /* messages the viewer may not have acknowledged yet */
#define TZR_SCR_AHEAD 640u                                /* bytes queued ahead at most: the next pick stays fresh */
#define TZR_SCR_PUBLISH() __asm__ volatile("" ::: "memory")

static uint16_t tzr_scr_fb[TZR_SCR_N * TZR_SCR_N] __attribute__((section(".pool")));  /* as the panel gets it */
static uint8_t tzr_scr_q[TZR_SCR_Q] __attribute__((section(".pool")));
static uint32_t tzr_scr_dirty[(TZR_SCR_TILES + 31u) / 32u];
static uint8_t tzr_scr_heat[TZR_SCR_TILES];
static volatile uint32_t tzr_scr_qw, tzr_scr_qr;          /* the main loop writes, ep1_tx (TIMER5) reads */
static volatile uint32_t tzr_scr_rx_start, tzr_scr_rx_stop, tzr_scr_rx_refresh, tzr_scr_rx_ack;  /* the USB ISR */
static volatile uint32_t tzr_scr_sent, tzr_scr_acked;     /* messages ep1_tx sent; the viewer acknowledged */
static volatile uint8_t tzr_scr_on, tzr_scr_div = 4u, tzr_scr_mode, tzr_scr_fc;   /* mode 1: channel 15 */
static uint32_t tzr_scr_seen, tzr_scr_next, tzr_scr_ack_ms;
static uint8_t tzr_scr_seq, tzr_scr_hello;

/* a tile whose pixels changed: dirty, and a little hotter */
static void tzr_scr_mark1(uint32_t t)
{
    tzr_scr_dirty[t >> 5] |= 1u << (t & 31u);
    if (tzr_scr_heat[t] < 224u)
        tzr_scr_heat[t] = (uint8_t)(tzr_scr_heat[t] + 32u);
}

/* 1.0.18: only the tiles whose pixels really change are marked. The screens draw whole bands again (the Loopy
 * screen all of it, at least once a second), and the same pixels again went out again: a whole screen a second,
 * about 1,000 messages, even when nothing moved. ch[] collects the changed tiles of one row of tiles. */
static void tzr_scr_put_row(uint16_t *d, const uint16_t *s, uint16_t c, uint32_t x, uint32_t w, uint8_t *ch)
{
    uint32_t i;
    for (i = 0; i < w; i++) {
        uint16_t v = s ? s[i] : c;
        if (d[i] != v) {
            d[i] = v;
            ch[(x + i) / TZR_SCR_T] = 1u;
        }
    }
}

/* lcd.c: the pixels of a blit (px: w x h, byte-swapped as the panel takes them), or a fill (px 0: c each) */
static void tzr_scr_paint(uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint16_t *px, uint32_t stride,
                          uint16_t c)
{
    uint8_t ch[TZR_SCR_TC];
    uint32_t r, cw = w, chh = h, ty = TZR_SCR_TILES, k;
    if (!w || !h || x >= TZR_SCR_N || y >= TZR_SCR_N)
        return;
    if (x + cw > TZR_SCR_N)
        cw = TZR_SCR_N - x;
    if (y + chh > TZR_SCR_N)
        chh = TZR_SCR_N - y;
    for (r = 0; r <= chh; r++) {
        uint32_t row = (y + r) / TZR_SCR_T;
        if (r == chh || row != ty) {                      /* a row of tiles ends: mark what changed in it */
            if (ty != TZR_SCR_TILES)
                for (k = x / TZR_SCR_T; k <= (x + cw - 1u) / TZR_SCR_T; k++)
                    if (ch[k])
                        tzr_scr_mark1(ty * TZR_SCR_TC + k);
            if (r == chh)
                break;
            ty = row;
            for (k = 0; k < TZR_SCR_TC; k++)
                ch[k] = 0;
        }
        tzr_scr_put_row(&tzr_scr_fb[(y + r) * TZR_SCR_N + x], px ? px + r * stride : 0, c, x, cw, ch);
    }
}

static void tzr_scr_blit(uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint16_t *px)
{
    tzr_scr_paint(x, y, w, h, px, w, 0);
}

/* lcd.c: a fill (c as RGB565; the panel gets it byte-swapped) */
static void tzr_scr_fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint16_t c)
{
    tzr_scr_paint(x, y, w, h, 0, 0, (uint16_t)((c >> 8) | (c << 8)));
}

/* usb.c (the USB ISR): a viewer's message. mode 0: it came as SysEx, 1: as channel 15's CC 103-106 */
static void tzr_scr_cmd(uint8_t op, uint8_t arg, uint8_t mode, uint8_t flags)
{
    if (op == 0x70u) {
        /* 1.0.18: up to 127, and slower when the viewer doesn't say: a Loopy screen with clips playing changes about
         * 1,000 messages' worth a second, and on channel 15 each message is some 20 MIDI messages through Loopy */
        tzr_scr_div = arg >= 1u && arg <= 127u ? arg : mode ? 32u : 8u;
        tzr_scr_fc = (uint8_t)((flags & 1u) || mode);     /* a channel-15 viewer always acknowledges */
        tzr_scr_mode = mode;
        tzr_scr_rx_start++;
    } else if (op == 0x71u) {
        tzr_scr_rx_stop++;
    } else if (op == 0x72u) {
        tzr_scr_rx_refresh++;
    } else if (op == 0x73u && tzr_scr_sent) {             /* ACK: the newest message the viewer has */
        uint32_t last = tzr_scr_sent - 1u, a = last - ((last - arg) & 31u) + 1u;
        if ((int32_t)(a - tzr_scr_acked) > 0)
            tzr_scr_acked = a;
        tzr_scr_rx_ack++;
    }
}

/* usb.c (the USB ISR), LOOP.Y Flow 1.0.20: a packet on LOOP.Y Screen (cable 2), the viewer's own port. Its SysEx
 * F0 7D 4C op [arg [flags]] F7 and its channel-15 CC 103-106 are taken; nothing else on this port goes anywhere */
static uint8_t tzr_scr_sx[8], tzr_scr_sxn;
static void tzr_scr_rx(uint32_t cin, const uint8_t *b)
{
    uint32_t k, nb;
    if (cin == 0xBu && b[0] == 0xBEu && b[1] >= 0x67u && b[1] <= 0x6Au) {
        tzr_scr_cmd((uint8_t)(0x70u + b[1] - 0x67u), b[2], 1u, 1u);
        return;
    }
    if (cin < 4u || cin > 7u)
        return;
    nb = cin == 4u || cin == 7u ? 3u : cin == 6u ? 2u : 1u;
    for (k = 0; k < nb; k++) {
        uint8_t c = b[k];
        if (c == 0xF0u)
            tzr_scr_sxn = 0;
        if (tzr_scr_sxn < sizeof tzr_scr_sx)
            tzr_scr_sx[tzr_scr_sxn++] = c;
        if (c == 0xF7u) {
            if (tzr_scr_sxn >= 5u && tzr_scr_sx[0] == 0xF0u && tzr_scr_sx[1] == 0x7Du && tzr_scr_sx[2] == 0x4Cu)
                tzr_scr_cmd(tzr_scr_sx[3], tzr_scr_sxn >= 6u ? tzr_scr_sx[4] : 0u, 0u, tzr_scr_sxn >= 7u ? tzr_scr_sx[5] : 0u);
            tzr_scr_sxn = 0;
        }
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

#define TZR_SCR_PX(fb, i) (fb)[((i) >> 4) * TZR_SCR_N + ((i) & 15u)]
static const uint16_t *tzr_scr_tile_fb(uint32_t t)
{
    return &tzr_scr_fb[(t / TZR_SCR_TC) * TZR_SCR_T * TZR_SCR_N + (t % TZR_SCR_TC) * TZR_SCR_T];
}

/* Tile t as RLE (op 0): queued when emit, else only counted. Returns the messages it takes. */
static uint32_t tzr_scr_rle(uint32_t t, int emit)
{
    const uint16_t *fb = tzr_scr_tile_fb(t);
    uint8_t raw[TZR_SCR_RAW], head[3];
    uint32_t p = 0, first = 0, nr = 0, msgs = 0;
    while (p < 256u) {
        uint16_t c = TZR_SCR_PX(fb, p);
        uint32_t run = 1, k, j;
        while (p + run < 256u && run < 129u && TZR_SCR_PX(fb, p + run) == c)
            run++;
        if (nr + 3u > TZR_SCR_RAW) {                      /* a run needs 3 bytes at least: the next message */
            if (emit) {
                uint32_t v = t << 8 | first;
                head[0] = (uint8_t)(v >> 14); head[1] = (uint8_t)(v >> 7); head[2] = (uint8_t)v;
                tzr_scr_put(0u, head, 3u, raw, nr);
            }
            msgs++;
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
        while (p + k < 256u && k < 128u && !(p + k + 1u < 256u && TZR_SCR_PX(fb, p + k) == TZR_SCR_PX(fb, p + k + 1u)))
            k++;
        if (k > (TZR_SCR_RAW - nr - 1u) / 2u)
            k = (TZR_SCR_RAW - nr - 1u) / 2u;
        raw[nr++] = (uint8_t)(k - 1u);
        for (j = 0; j < k; j++) {
            uint16_t s = TZR_SCR_PX(fb, p + j);
            raw[nr++] = (uint8_t)s;
            raw[nr++] = (uint8_t)(s >> 8);
        }
        p += k;
    }
    if (emit) {
        uint32_t v = t << 8 | first;
        head[0] = (uint8_t)(v >> 14); head[1] = (uint8_t)(v >> 7); head[2] = (uint8_t)v;
        tzr_scr_put(0u, head, 3u, raw, nr);
    }
    return msgs + 1u;
}

/* Tile t's colours into pal: how many (1 to 16), or 0 when it has more */
static uint32_t tzr_scr_colours(uint32_t t, uint16_t *pal, uint8_t *idx)
{
    const uint16_t *fb = tzr_scr_tile_fb(t);
    uint32_t k = 0, p, j = 0;
    for (p = 0; p < 256u; p++) {
        uint16_t c = TZR_SCR_PX(fb, p);
        if (!k || pal[j] != c) {                          /* (the pixel before's colour first) */
            for (j = 0; j < k && pal[j] != c; j++)
                ;
            if (j == k) {
                if (k == 16u)
                    return 0;
                pal[k++] = c;
            }
        }
        idx[p] = (uint8_t)j;
    }
    return k;
}

static uint32_t tzr_scr_bits(uint32_t k) { return k <= 1u ? 0u : k == 2u ? 1u : k <= 4u ? 2u : 4u; }

/* Tile t as a palette (op 2, then op 3): its data is k, the colours, the indices. Returns the messages. */
static uint32_t tzr_scr_pal(uint32_t t, uint32_t k, const uint16_t *pal, const uint8_t *idx, int emit)
{
    uint8_t data[1u + 32u + 128u], head[3];
    uint32_t n = 0, b = tzr_scr_bits(k), i, off, msgs = 0;
    data[n++] = (uint8_t)k;
    for (i = 0; i < k; i++) {
        data[n++] = (uint8_t)pal[i];
        data[n++] = (uint8_t)(pal[i] >> 8);
    }
    if (b) {
        uint32_t nb = 256u * b / 8u;
        for (i = 0; i < nb; i++)
            data[n + i] = 0;
        for (i = 0; i < 256u; i++)
            data[n + (i * b >> 3)] |= (uint8_t)(idx[i] << ((i * b) & 7u));
        n += nb;
    }
    for (off = 0; off < n; off += TZR_SCR_RAW, msgs++) {
        uint32_t c = n - off < TZR_SCR_RAW ? n - off : TZR_SCR_RAW;
        if (!emit)
            continue;
        head[0] = (uint8_t)(t >> 7); head[1] = (uint8_t)(t & 127u);
        head[2] = (uint8_t)msgs;                          /* op 3: the part's number */
        tzr_scr_put(off ? 3u : 2u, head, off ? 3u : 2u, data + off, c);
    }
    return msgs;
}

/* Tile t into messages, the smaller way, or nothing if the queue has no room for them */
static int tzr_scr_tile(uint32_t t)
{
    uint16_t pal[16];
    uint8_t idx[256];
    uint32_t k = tzr_scr_colours(t, pal, idx), np = k ? tzr_scr_pal(t, k, pal, idx, 0) : 99u;
    uint32_t nr = np <= 2u ? 99u : tzr_scr_rle(t, 0);    /* (a palette in 1 or 2 messages wins anyway) */
    uint32_t msgs = np <= nr ? np : nr;
    if (tzr_scr_room() < msgs * (TZR_SCR_MSG + 1u))
        return 0;
    if (np <= nr)
        tzr_scr_pal(t, k, pal, idx, 1);
    else
        tzr_scr_rle(t, 1);
    return 1;
}

static void tzr_scr_all(void)
{
    uint32_t i;
    for (i = 0; i < TZR_SCR_TILES; i++)
        tzr_scr_dirty[i >> 5] |= 1u << (i & 31u);
}

/* The next dirty tile: the coolest (fair: simply the next one in turn) */
static uint32_t tzr_scr_pick(int fair)
{
    uint32_t i, best = TZR_SCR_TILES, heat = 256u;
    for (i = 0; i < TZR_SCR_TILES; i++) {
        uint32_t t = (tzr_scr_next + i) % TZR_SCR_TILES;
        if (!(tzr_scr_dirty[t >> 5] & (1u << (t & 31u))))
            continue;
        if (fair)
            return t;
        if (tzr_scr_heat[t] < heat) {
            heat = tzr_scr_heat[t];
            best = t;
            if (!heat)
                break;
        }
    }
    return best;
}

/* The main loop, every pass: the viewer's requests, then a few dirty tiles while the queue has room */
static void tzr_scr_poll(uint32_t now, const char *version)
{
    static uint32_t starts, stops, refreshes, acks, cooled, picks;
    uint32_t s = tzr_scr_rx_start, x = tzr_scr_rx_stop, f = tzr_scr_rx_refresh, k;
    if (now - cooled >= 64u) {                            /* the heat cools by a quarter */
        cooled = now;
        for (k = 0; k < TZR_SCR_TILES; k++)
            tzr_scr_heat[k] = (uint8_t)(tzr_scr_heat[k] - (tzr_scr_heat[k] >> 2));
    }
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
            tzr_scr_acked = tzr_scr_sent;
            tzr_scr_ack_ms = now;
            tzr_scr_on = 1;
        }
    }
    if (f != refreshes) {
        refreshes = f;
        tzr_scr_all();
    }
    if (tzr_scr_rx_ack != acks) {
        acks = tzr_scr_rx_ack;
        tzr_scr_ack_ms = now;
        tzr_scr_seen = now;                               /* an ACK: the viewer is there */
    }
    if (tzr_scr_on && now - tzr_scr_seen > TZR_SCR_KEEP_MS)
        tzr_scr_on = 0;
    if (!tzr_scr_on)
        return;
    if (tzr_scr_fc && tzr_scr_sent - tzr_scr_acked >= TZR_SCR_WIN && now - tzr_scr_ack_ms > 300u) {
        /* no ACK for 300 ms: one more message, and the viewer's ACK of it opens the window again. 1.0.17B let a whole
         * window go: a viewer too slow to keep up (inside Loopy) got more and more behind, until it stopped */
        tzr_scr_acked = tzr_scr_sent - TZR_SCR_WIN + 1u;
        tzr_scr_ack_ms = now;
    }
    if (tzr_scr_hello) {
        uint8_t head[4 + 12];
        uint32_t n = 4;
        head[0] = 2u;
        head[1] = head[2] = (uint8_t)(TZR_SCR_N / 2u);
        head[3] = (uint8_t)TZR_SCR_T;
        while (version && *version && n < sizeof head)
            head[n++] = (uint8_t)*version++;
        if (!tzr_scr_put(1u, head, n, 0, 0))
            return;
        tzr_scr_hello = 0;
    }
    for (k = 0; k < 4u && tzr_scr_qw - tzr_scr_qr < TZR_SCR_AHEAD; k++) {
        uint32_t t = tzr_scr_pick(!(++picks & 3u));
        if (t == TZR_SCR_TILES || !tzr_scr_tile(t))
            return;
        tzr_scr_dirty[t >> 5] &= ~(1u << (t & 31u));
        tzr_scr_next = t + 1u;
    }
}

#define TZR_SCR_CABLE 0x20u                               /* LOOP.Y Flow 1.0.20: cable 2, LOOP.Y Screen (usb.c) */

/* ep1_tx (TIMER5): after the batch's MIDI (n bytes in ep), the screen on cable 2. SysEx: one whole message.
 * Channel 15: CC 102 = the message's length without F0 and F7, then Poly Aftertouch with two of its bytes each. */
static uint32_t tzr_scr_take(uint8_t *ep, uint32_t n)
{
    static uint8_t tick, cmode;
    static uint32_t cpos;                                 /* channel 15: 1 + the bytes of this message sent */
    uint32_t r = tzr_scr_qr, len, i, j;
    if (!tzr_scr_on || r == tzr_scr_qw)
        return n;
    if (!cpos) {
        if (tzr_scr_fc && tzr_scr_sent - tzr_scr_acked >= TZR_SCR_WIN)
            return n;                                     /* the viewer is behind */
        if (++tick < tzr_scr_div)
            return n;
        cmode = tzr_scr_mode;
    }
    len = tzr_scr_q[r % TZR_SCR_Q];
    if (!cmode) {
        if (n + (len + 2u) / 3u * 4u > 64u)
            return n;                                     /* not in this batch: the next one */
        tick = 0;
        for (i = 0; i < len; i += 3u) {
            uint32_t k = len - i >= 3u ? 3u : len - i;
            uint32_t cin = k == 3u && len - i > 3u ? 4u : k == 1u ? 5u : k == 2u ? 6u : 7u;
            ep[n] = (uint8_t)(TZR_SCR_CABLE | cin);       /* LOOP.Y Screen */
            for (j = 0; j < 3u; j++)
                ep[n + 1u + j] = j < k ? tzr_scr_q[(r + 1u + i + j) % TZR_SCR_Q] : 0u;
            n += 4u;
        }
        TZR_SCR_PUBLISH();
        tzr_scr_qr = r + 1u + len;
        tzr_scr_sent++;
        return n;
    }
    tick = 0;
    if (!cpos) {
        if (n + 4u > 64u)
            return n;
        ep[n] = TZR_SCR_CABLE | 0xBu; ep[n + 1u] = 0xBEu; ep[n + 2u] = 0x66u; ep[n + 3u] = (uint8_t)(len - 2u);
        n += 4u;
        cpos = 1u;
    }
    while (cpos && n + 4u <= 64u) {
        uint32_t at = cpos - 1u, clen = len - 2u;         /* the bytes between F0 and F7 */
        ep[n] = TZR_SCR_CABLE | 0xAu; ep[n + 1u] = 0xAEu;
        ep[n + 2u] = tzr_scr_q[(r + 2u + at) % TZR_SCR_Q];
        ep[n + 3u] = at + 1u < clen ? tzr_scr_q[(r + 3u + at) % TZR_SCR_Q] : 0u;
        n += 4u;
        cpos += 2u;
        if (cpos - 1u >= clen) {
            TZR_SCR_PUBLISH();
            tzr_scr_qr = r + 1u + len;
            tzr_scr_sent++;
            cpos = 0;
        }
    }
    return n;
}
#define TZR_SCR_PENDING() (tzr_scr_on && tzr_scr_qr != tzr_scr_qw)

#endif /* X0X_TZR_SCREEN */
#endif /* TZR_SCREEN_H */
