/* SPDX-License-Identifier: GPL-3.0-only */
/* M-VAVE SMC-Mixer control surface. Included after ui.c in the firmware unity build.
 * DAW messages match Mackie Control; the stock User preset uses CC and MMC SysEx.
 * TIMER5 only copies complete messages. All project, sequencer and display work is in the main loop. */
#include "smc_protocol.h"
#include "panic_chord.h"
#include "smc_fx_map.h"
#include "smc_fx_strip.h"
#include "smc_mixer_edges.h"
#include "smc_fx_caption.h"

#define SMC_Q 32u
/* Preserve the decoding preset in the spare event-length bits. */
#define SMC_EVENT_USER 0x40u
#define SMC_EVENT_LEN_MASK 0x3Fu
extern int plat_ble_smc_send(const uint8_t *msg, uint8_t len);
extern int plat_ble_smc_send_slot(unsigned slot, const uint8_t *msg, uint8_t len);
/* One SMC peer by default (owner 2026-10-31); -DBLEC_TWO_PEER=1 restores two. */
#ifndef BLEC_TWO_PEER
#define BLEC_TWO_PEER 0
#endif
#if BLEC_TWO_PEER
#define SMC_PEERS 2u
#else
#define SMC_PEERS 1u
#endif
/* Main-loop context only. Interrupt producers always address their explicit slot. */
static uint8_t smc_slot;
/* Temporary mapped-page peek (SMC-12 / #737): show the real MIX/FX page of a
 * home strip, then restore. One owner peer. State lives in a byte buffer, like
 * smc_ui_raw; no extra paint cache or framebuffer. */
#define SMC_PEEK_MS 1200u
#define SMC_PEEK_MASTER (1 + NKIT)
#define SMC_PEEK_CURSORS 4u
struct smc_peek_cursor {
    uint8_t view, part_slot, page;
};
struct smc_peek_state {
    uint8_t on, view, page, mixsel, peer, part;
    uint8_t saved_view, saved_page, saved_mixsel, saved_prev, saved_part;
    /* Every mapped or locked PAGE preview must leave remembered pages intact,
     * including a per-part cursor and repeated MIX/FX peeks. */
    uint8_t n_cursors;
    struct smc_peek_cursor cursors[SMC_PEEK_CURSORS];
    /* A peek is presentation only: preserve each peer's control destinations. */
    pref_t fader[SMC_PEERS][8], knob[SMC_PEERS][8];
    uint32_t until;
};
static uint8_t smc_peek_raw[sizeof(struct smc_peek_state)];
static struct smc_peek_state *const smc_peek =
    (struct smc_peek_state *)(void *)smc_peek_raw;
static void smc_peek_cancel(void) { smc_peek->on = 0; }
/* Record the first page stored at each touched (view, part) location. The
 * same cursor may be previewed many times during one held peek. */
static int smc_peek_save_cursor(int view, int part)
{
    uint8_t slot = view == V_PART || view == V_SEQ || view == V_GEN
        ? (uint8_t)part : 0;
    for (unsigned i = 0; i < smc_peek->n_cursors; i++)
        if (smc_peek->cursors[i].view == view &&
            smc_peek->cursors[i].part_slot == slot)
            return 1;
    if (smc_peek->n_cursors >= SMC_PEEK_CURSORS) return 0;
    struct smc_peek_cursor *c = &smc_peek->cursors[smc_peek->n_cursors++];
    c->view = (uint8_t)view;
    c->part_slot = slot;
    c->page = ui.page[view][slot];
    return 1;
}
static void smc_peek_restore_cursors(void)
{
    for (unsigned i = 0; i < smc_peek->n_cursors; i++) {
        const struct smc_peek_cursor *c = &smc_peek->cursors[i];
        ui.page[c->view][c->part_slot] = c->page;
    }
}
static void smc_peek_locked_page(void);
static void smc_ui_begin(int n, int kind);
static void smc_ui_off(void);
extern uint8_t smk_clip_mode_on(void);
extern int smk_ck_smc_nav(uint8_t note);   /* main_fm1.c: clip-stage PREV/NEXT (#688/#788) */
typedef struct {
    uint8_t n, b[6];
} smc_event_t;
/* SMC spill begin: shared by host harnesses that extract the input rings. */
/* Overflow mailbox for continuous controls. A full ring used to discard the
 * newest fader sample, so a fast move stopped short of the hand's position,
 * and to discard encoder detents. Once a strip overflows, that strip's later
 * samples bypass the ring until the consumer has applied the mailbox, so a
 * strip's own order is kept. One producer and one consumer per mailbox. */
typedef struct {
    uint8_t fader[8][3];               /* newest absolute fader message */
    volatile uint8_t fader_pub[8], fader_cut[8];
    uint8_t fader_ack[8];
    uint8_t knob_st[8];                /* status byte (channel) of the turns */
    volatile uint16_t knob_sum[8];     /* running sum of signed detents */
    volatile uint8_t knob_pub[8], knob_cut[8];
    uint8_t knob_ack[8];
    uint16_t knob_sum_ack[8];
} smc_spill_t;
/* Discard a mailbox's contents (link edge or project drop). */
static __attribute__((unused)) void smc_spill_drop(smc_spill_t *s)
{
    for (int n = 0; n < 8; n++) {
        s->fader_ack[n] = s->fader_pub[n];
        s->knob_ack[n] = s->knob_pub[n];
        s->knob_sum_ack[n] = s->knob_sum[n];
    }
}
/* Strip index of a continuous control, or -1. Fader 0..7, knob 8..15.
 * Preset rules are applied later by smc_message; this only classifies. */
static __attribute__((unused)) int smc_spill_strip(const uint8_t *m, uint8_t len)
{
    if (len != 3u || ((m[1] | m[2]) & 0x80u)) return -1;
    if ((m[0] & 0xF0u) == 0xE0u && (m[0] & 15u) < 8u) return m[0] & 7u;
    if ((m[0] & 0xF0u) == 0xB0u && m[1] >= 40u && m[1] < 48u) return m[1] - 40u;
    if ((m[0] & 0xF0u) == 0xB0u && m[1] >= 16u && m[1] < 24u) return 8 + m[1] - 16u;
    return -1;
}
/* Producer side. Returns 1 when the message is held in the mailbox. */
static __attribute__((unused)) int smc_spill_put(smc_spill_t *s, const uint8_t *m, uint8_t len, uint8_t w, int full)
{
    int n = smc_spill_strip(m, len);
    if (n < 0) return 0;
    if (n < 8) {
        int pending = s->fader_pub[n] != s->fader_ack[n];
        if (!pending && !full) return 0;
        if (!pending) s->fader_cut[n] = w;
        s->fader[n][0] = m[0]; s->fader[n][1] = m[1]; s->fader[n][2] = m[2];
        __asm__ volatile("" ::: "memory");
        s->fader_pub[n] = (uint8_t)(s->fader_pub[n] + 1u);
        return 1;
    }
    n -= 8;
    if (s->knob_pub[n] == s->knob_ack[n]) {
        if (!full) return 0;
        s->knob_cut[n] = w;
        s->knob_st[n] = m[0];
    }
    s->knob_sum[n] = (uint16_t)(s->knob_sum[n] + (uint16_t)smc_relative(m[2]));
    __asm__ volatile("" ::: "memory");
    s->knob_pub[n] = (uint8_t)(s->knob_pub[n] + 1u);
    return 1;
}
static __attribute__((unused)) smc_spill_t smc_host_spill;     /* audio-ISR producer, like smc_host_q */
/* SMC spill end */
typedef struct {
    smc_event_t q[SMC_Q];
    smc_spill_t spill;
    volatile uint8_t qw, qr;
    volatile uint32_t link_published;
    uint32_t link_seen;
    /* TIMER5 publishes the link, loss watermarks and host cutoff together.
     * Only peer zero owns hosted input. Peer one never retires host events. */
    volatile uint32_t link_loss_seq, link_release_boundary[4];
    volatile uint8_t link_host_cutoff;
    uint8_t host_cutoff, host_cutoff_pending;
    volatile uint8_t enqueued, dropped, dispatched, reason;
    volatile uint32_t release_lost[4];
    uint32_t release_seen[4];
} smc_input_t;
/* Each physical peer owns ring capacity, link epoch and lost-release epochs.
 * Hosted USB/peripheral input keeps its historical association with peer zero. */
static smc_input_t smc_inputs[SMC_PEERS];
#define smc_peer_input (smc_inputs[smc_slot])
#define smc_q (smc_peer_input.q)
#define smc_qw (smc_peer_input.qw)
#define smc_qr (smc_peer_input.qr)
#define smc_link_published (smc_peer_input.link_published)
#define smc_link_seen (smc_peer_input.link_seen)
#define smc_enqueued (smc_peer_input.enqueued)
#define smc_dropped (smc_peer_input.dropped)
#define smc_dispatched (smc_peer_input.dispatched)
#define smc_reason (smc_peer_input.reason)
#define smc_release_lost (smc_peer_input.release_lost)
#define smc_release_seen (smc_peer_input.release_seen)
uint32_t smc_rx_diag(void)
{
    return (uint32_t)smc_inputs[0].enqueued | (uint32_t)smc_inputs[0].dropped << 8 |
           (uint32_t)smc_inputs[0].dispatched << 16 | (uint32_t)smc_inputs[0].reason << 24;
}
static uint8_t smc_host_q[SMC_Q][3];
static volatile uint8_t smc_host_w, smc_host_r;
static uint8_t smc_mmc_q[2][16];
static volatile uint8_t smc_mmc_w[2], smc_mmc_r[2];
/* Keep every distinct saturated STOP cutoff. A 16-command ring can have
 * at most 17 outstanding cutoffs; duplicates at one cutoff coalesce. */
#define SMC_STOP_Q 32u
static volatile uint8_t smc_mmc_stop_q[2][SMC_STOP_Q];
static volatile uint8_t smc_mmc_stop_w[2], smc_mmc_stop_r[2];
/* Separate single-writer generation counters: TIMER5 (central), audio ISR
 * (host). Main-loop snapshots never clear a producer-owned flag. */
/* Slots 0/2 belong to TIMER5; 1/3 belong to the host audio ISR. Each
 * release class retains a separate full-width generation and acknowledgment. */
#define smc_ble_solo_release_lost smc_release_lost[0]
#define smc_host_solo_release_lost smc_release_lost[1]
#define smc_ble_solo_release_seen smc_release_seen[0]
#define smc_host_solo_release_seen smc_release_seen[1]
#define smc_pause_release_lost (smc_release_lost + 2)
#define smc_pause_release_seen (smc_release_seen + 2)
/* Also recognize held REC/MUTE and transport releases when a queue overflows.
 * The latest lost key-up must never hold a button or its temporary UI forever. */
static int smc_is_solo_release(uint8_t st, uint8_t note, uint8_t velocity)
{
    uint8_t type = st & 0xF0u;
    /* Keep this function self-contained: the isolated queue test extracts it
     * without the application's C header include block. */
    return !(note & 0x80u) && !(velocity & 0x80u) &&
           (note < 32u || (note >= 0x2Eu && note <= 0x31u) ||
            (note >= 0x5Bu && note <= 0x63u)) &&
           (type == 0x80u || (type == 0x90u && !velocity));
}
typedef struct {
    uint8_t view, part, mixsel, sel[NKIT], song_sel; /* Mixer navigation, never keyboard navigation. */
    pref_t target[8];
    uint8_t value[8], last[8], seen, picked, pending;
    uint8_t up, fresh, solo, rec_part, preset_user_seen;
    uint8_t input_seen;                /* physical history survives target/pickup refresh */
    uint8_t solo_target[8];            /* physical S key: 1..5 parts, then 909/808 tracks; 0 released */
    uint16_t drum_solo[NKIT];
    uint8_t lit[128], known[128];
    uint8_t fx_restore[3];
    uint32_t knob_t;                   /* acceleration of the knob now turning, not a panel encoder */
    uint8_t knob_run, knob_i, play_down, select_down, knob_bank;
    uint8_t held[16];                /* per-peer note-down ownership; clear on lost release */
    uint8_t home_down, fx_down, fx_owned, fx_lp_hold, fx_page, fx_ready, fx_effect[SMCFX_N];
    smcfx_strip_t fx_strip; /* Independent two-page physical button mappings and hold ownership. */
    uint32_t fx_nav_t0[6]; /* Keep short-tap EXIT/LIST/MIX shortcuts on remapped keys. */
    uint8_t fx_nav_armed, fx_home_used;
    uint8_t fx_main_wait;              /* main SELECT: short-tap navigation eligible (bits 0..2) */
    uint32_t fx_main_t0[3];
    /* Exact destinations, not a copy of the temporary display or live UI. */
    pref_t lock_fader[8], lock_knob[8];
    uint8_t lock_bass_bank[2];
    uint32_t lock_song_revision, lock_t0;
    uint32_t beat_at, beat_period;     /* free-running audio sample clock, including STOP */
    float beat_internal;
    uint8_t beat_external;
    uint16_t lock_song_len;
    uint8_t locked, lock_down, lock_kit, lock_bank, lock_part, lock_view, lock_page;
    uint8_t lock_mixsel, lock_sel[NKIT];
    /* Zero initializes every mixer page. Never capture a keyboard page. */
    uint8_t mixer_page[NVIEWS][NPARTS];
} smc_state_t;
static smc_state_t smc_states[SMC_PEERS];
#define smc (smc_states[smc_slot])

int smc_project_active(void)
{
    for (unsigned i = 0; i < SMC_PEERS; i++)
        if (smc_states[i].solo || smc_states[i].drum_solo[0] || smc_states[i].drum_solo[1]) return 1;
    return 0;
}
static void smc_solo_union(void)
{
    uint8_t parts = 0;
    uint16_t drums[NKIT] = {0};
    for (unsigned i = 0; i < SMC_PEERS; i++) {
        parts |= smc_states[i].solo;
        for (int k = 0; k < NKIT; k++) drums[k] |= smc_states[i].drum_solo[k];
    }
    engine_smc_solo_targets(parts, drums[0], drums[1]);
}
static void smc_solo_clear(void)
{
    memset(smc.solo_target, 0, sizeof smc.solo_target);
    smc.solo = 0;
    smc.drum_solo[0] = smc.drum_solo[1] = 0;
    smc_solo_union();
}

static void smc_solo_publish(void)
{
    smc.solo = 0;
    smc.drum_solo[0] = smc.drum_solo[1] = 0;
    for (int i = 0; i < 8; i++) {
        int target = smc.solo_target[i];
        if (target > 0 && target <= NPARTS)
            smc.solo |= (uint8_t)(1u << (target - 1));
        else if (target > NPARTS) {
            target -= NPARTS + 1;
            smc.drum_solo[target / NDRUM] |= (uint16_t)(1u << (target % NDRUM));
        }
    }
    smc_solo_union();
}

static void smc_solo_press(int strip, int target, int mmc)
{
    if (mmc)                           /* no key-up: another press toggles, a new bank replaces this key's latch */
        smc.solo_target[strip] = smc.solo_target[strip] == target ? 0 : (uint8_t)target;
    else if (!smc.solo_target[strip])    /* repeats must not move a held key to a different bank or page */
        smc.solo_target[strip] = (uint8_t)target;
    smc_solo_publish();
}
X0X_COLD static void smc_peer_drop(void)
{
    smc_qr = smc_qw;
    smc_host_r = smc_host_w;
    smc_spill_drop(&smc_peer_input.spill);
    if (smc_slot == 0) smc_spill_drop(&smc_host_spill);
    smc_mmc_r[0] = smc_mmc_w[0];
    smc_mmc_r[1] = smc_mmc_w[1];
    smc_mmc_stop_r[0] = smc_mmc_stop_w[0];
    smc_mmc_stop_r[1] = smc_mmc_stop_w[1];
    smc_peer_input.host_cutoff_pending = 0;
    /* A reset has already cleared all held solos; do not carry stale
     * overflow releases into the new project's queued presses. */
    for (int i = 0; i < 4; i++) smc_release_seen[i] = smc_release_lost[i];
}
X0X_COLD static void smc_project_drop(void)
{
    uint8_t saved = smc_slot;
    for (smc_slot = 0; smc_slot < SMC_PEERS; smc_slot++) smc_peer_drop();
    smc_slot = saved;
}
static void smc_fx_load_page(int page);
static void smc_panic_reset(void);
X0X_COLD void smc_project_reset(void)
{
    uint8_t saved = smc_slot, up[SMC_PEERS];
    smc_ui_cancel();
    smc_project_drop();
    for (unsigned i = 0; i < SMC_PEERS; i++) up[i] = smc_states[i].up;
    /* Clear every owner before the first FX publication. Otherwise initializing
     * peer zero can transiently re-arm peer one's old-project effect. */
    memset(smc_states, 0, sizeof smc_states);
    /* Retire every old-project chord before any peer publishes new state. */
    for (smc_slot = 0; smc_slot < SMC_PEERS; smc_slot++) smc_panic_reset();
    for (smc_slot = 0; smc_slot < SMC_PEERS; smc_slot++) {
        smc.up = smc.fresh = up[smc_slot];
        smc.preset_user_seen = !!(proj.set.bt & PROJ_BT_SMC_USER);
        smc.pending = 0xFFu;
        smc_fx_load_page(0);
    }
    smc_slot = saved;
    engine_smc_solo(0);
}

void smc_ble_midi_slot(unsigned slot, const uint8_t *msg, uint8_t len)
{
    if (slot >= SMC_PEERS) return;
    smc_input_t *in = &smc_inputs[slot];
    uint8_t w = in->qw, i;
    if (!msg || !len || len > 6u) { in->dropped++; return; }
    if (smc_spill_put(&in->spill, msg, len, w, (uint8_t)(w - in->qr) >= SMC_Q)) {
        in->enqueued++;
        return;
    }
    if ((uint8_t)(w - in->qr) >= SMC_Q) {
        if (len == 3u && (proj.set.bt & PROJ_BT_SMC_CENTRAL) &&
            (in->link_published & 1u) && smc_is_solo_release(msg[0], msg[1], msg[2]) &&
            (!(msg[0] & 15u) || ((proj.set.bt & PROJ_BT_SMC_USER) && (msg[0] & 15u) == 15u))) {
            in->release_lost[0]++;
            if (msg[1] == 0x5Du) in->release_lost[2]++;
        }
        in->dropped++; return;
    }
    in->q[w % SMC_Q].n = (uint8_t)(len | ((proj.set.bt & PROJ_BT_SMC_USER) ? SMC_EVENT_USER : 0u));
    for (i = 0; i < len; i++) in->q[w % SMC_Q].b[i] = msg[i];
    __asm__ volatile("" ::: "memory");
    in->qw = (uint8_t)(w + 1u);
    in->enqueued++;
}
void smc_ble_midi(const uint8_t *msg, uint8_t len) { smc_ble_midi_slot(0, msg, len); }

void smc_ble_link_slot(unsigned slot, int up)
{
    if (slot >= SMC_PEERS) return;
    smc_input_t *in = &smc_inputs[slot];
    in->link_loss_seq++;
    __asm__ volatile("" ::: "memory");
    for (int i = 0; i < 4; i++) in->link_release_boundary[i] = in->release_lost[i];
    if (!slot) in->link_host_cutoff = smc_host_w;
    uint32_t next = (in->link_published + 0x200u) & ~0x1FFu;
    in->link_published = next | ((uint32_t)in->qw << 1) | (uint32_t)(up != 0);
    __asm__ volatile("" ::: "memory");
    in->link_loss_seq++;
}
void smc_ble_link(int up) { smc_ble_link_slot(0, up); }
int smc_ble_role_get(void) { return !!(proj.set.bt & PROJ_BT_SMC_CENTRAL); }
int smc_connected(void)
{
    if (!smc_ble_role_get()) return 0;
    for (unsigned i = 0; i < SMC_PEERS; i++)
        if (smc_states[i].up) return 1;
    return 0;
}

/* USB or peripheral BLE through the existing MIDI ring: only the explicitly enabled
 * User preset, channel 16. The separate ring has one audio-ISR producer; the BLE
 * central's TIMER5 producer never touches it. A full ring still consumes the message. */
int smc_midi_host(uint32_t pkt)
{
    uint8_t st = (uint8_t)(pkt >> 8), w = smc_host_w;
    uint8_t a = (uint8_t)(pkt >> 16), b = (uint8_t)(pkt >> 24);
    /* A malformed data byte must never be masked into an SMC button or CC.
     * In particular 0x88 must not turn into held Solo 1 (note 0x08). */
    if ((a | b) & 0x80u)
        return 0;
    if (!smc_host_accept(st, a, proj.set.bt & PROJ_BT_SMC_USER))
        return 0;
    {
        uint8_t m[3] = {st, a, b};
        if (smc_spill_put(&smc_host_spill, m, 3, w, (uint8_t)(w - smc_host_r) >= SMC_Q))
            return 1;
    }
    if ((uint8_t)(w - smc_host_r) < SMC_Q) {
        smc_host_q[w % SMC_Q][0] = st;
        smc_host_q[w % SMC_Q][1] = a;
        smc_host_q[w % SMC_Q][2] = b;
        __asm__ volatile("" ::: "memory");
        smc_host_w = (uint8_t)(w + 1u);
    } else if (smc_is_solo_release(st, a, b)) {
        smc_inputs[0].release_lost[1]++;
        if (a == 0x5Du) smc_inputs[0].release_lost[3]++;
    }
    return 1;
}

void smc_mmc_host(uint8_t cmd, uint8_t src)
{
    uint8_t w;
    if (!(proj.set.bt & PROJ_BT_SMC_USER) || src > 1u || cmd < 1u || cmd > 43u)
        return;
    w = smc_mmc_w[src];
    if ((uint8_t)(w - smc_mmc_r[src]) >= 16u) {
        /* User-preset MMC command 34 is STOP. Never drop it on overload. */
        if (cmd == 34u) {
            uint8_t stop_w = smc_mmc_stop_w[src];
            if (stop_w == smc_mmc_stop_r[src] ||
                smc_mmc_stop_q[src][(uint8_t)(stop_w - 1u) & (SMC_STOP_Q - 1u)] != w) {
                smc_mmc_stop_q[src][stop_w & (SMC_STOP_Q - 1u)] = w;
                __asm__ volatile("" ::: "memory");
                smc_mmc_stop_w[src] = (uint8_t)(stop_w + 1u);
            }
        }
        return;
    }
    smc_mmc_q[src][w % 16u] = cmd;
    __asm__ volatile("" ::: "memory");
    smc_mmc_w[src] = (uint8_t)(w + 1u);
}

static int smc_same(pref_t a, pref_t b)
{
    /* pref_t is four bytes; compare its complete packed identity. */
    _Static_assert(sizeof(pref_t) == sizeof(uint32_t), "packed parameter identity");
    union { pref_t ref; uint32_t word; } x = {a}, y = {b};
    return x.word == y.word;
}

static __attribute__((noinline)) pref_t smc_home_target(int n)
{
    static const pref_t targets[8] = {
        PR(R_ENG, T_MIX, 0, MX_LEVEL), PR(R_ENG, T_MIX, 1, MX_LEVEL),
        PR(R_ENG, T_MIX, 2, MX_LEVEL), PR(R_ENG, T_MIX, 3, MX_LEVEL),
        PR(R_ENG, T_MIX, 4, MX_LEVEL), PR(R_ENG, T_FX, 0, FX_RV_LEVEL),
        PR(R_ENG, T_FX, 0, FX_DL_LEVEL), PR(R_ENG, T_MST, 0, MST_DJF)
    };
    pref_t r = targets[n];
    if (n < NPARTS) r.b = (uint8_t)part_at(n);
    return r;
}

/* Each mixer peer owns its navigation and captured control destinations. */
static uint8_t smc_page_part(int view, int part)
{
    return view == V_PART || view == V_SEQ || view == V_GEN ? (uint8_t)part : 0u;
}

/* Resolution always receives an explicit peer context, including locked captures. */
typedef struct {
    uint8_t view, part, page, mixsel, sel[NKIT];
} smc_context_t;

static int smc_drum_mix_context(const smc_context_t *context);

static smc_context_t smc_context(void)
{
    smc_context_t context = {0};
    context.view = smc.locked ? smc.lock_view : smc.view;
    context.part = smc.locked ? smc.lock_part : smc.part;
    context.page = smc.locked ? smc.lock_page :
        smc.mixer_page[smc.view][smc_page_part(smc.view, smc.part)];
    context.mixsel = smc.locked ? smc.lock_mixsel : smc.mixsel;
    memcpy(context.sel, smc.locked ? smc.lock_sel : smc.sel, sizeof context.sel);
    if (smc.locked) {
        int kit = smc_drum_mix_context(&context);
        if (kit >= 0) context.sel[kit] = smc.lock_bank;
    }
    return context;
}

/* Two descriptor rows cover eight knobs. The count query is shared by header,
 * faders and inputs; complete context and model identities invalidate it. */
static struct {
    smc_context_t context;
    page_query_t query[2];
    uint8_t valid, revision, bass[2], count, next, overlay, help, clip;
} smc_page_caches[SMC_PEERS];
/* Every mixer keeps its descriptor cache while the frame/LED loop visits
 * the other peer. Do not share cached page ownership across mixers. */
#define smc_page_cache smc_page_caches[smc_slot]

static void smc_describe(page_query_t *out, const smc_context_t *context)
{
    describe_pages(0, out, context->view, context->part,
        context->mixsel, context->sel);
}

static page_query_t *smc_query(const smc_context_t *context, int page)
{
    uint8_t bass[2] = {engine_bass_bank(0), engine_bass_bank(1)};
    if (!smc_page_cache.valid ||
        smc_page_cache.revision != project_revision ||
        smc_page_cache.overlay != ui.overlay || smc_page_cache.help != ui.help ||
        smc_page_cache.clip != smk_clip_mode_on() ||
        memcmp(&smc_page_cache.context, context, sizeof *context) ||
        memcmp(smc_page_cache.bass, bass, sizeof bass)) {
        smc_page_cache.context = *context;
        smc_page_cache.revision = project_revision;
        smc_page_cache.overlay = ui.overlay;
        smc_page_cache.help = ui.help;
        smc_page_cache.clip = smk_clip_mode_on();
        memcpy(smc_page_cache.bass, bass, sizeof bass);
        memset(smc_page_cache.query, 0, sizeof smc_page_cache.query);
        smc_page_cache.valid = 1;
        smc_page_cache.next = 0;
        smc_describe(&smc_page_cache.query[0], context);
        smc_page_cache.count = smc_page_cache.query[0].n;
    }
    if (page < 0) return &smc_page_cache.query[0];
    for (int i = 0; i < 2; i++)
        if (smc_page_cache.query[i].n && smc_page_cache.query[i].page == page)
            return &smc_page_cache.query[i];
    int slot = smc_page_cache.next;
    smc_page_cache.next ^= 1u;
    page_query_t *out = &smc_page_cache.query[slot];
    memset(out, 0, sizeof *out);
    out->page = page;
    smc_describe(out, context);
    return out;
}

static int smc_page_count(void)
{
    smc_context_t context = smc_context();
    smc_query(&context, -1);
    return smc_page_cache.count;
}

static int smc_page_now(void)
{
    smc_context_t context = smc_context();
    smc_query(&context, -1);
    return context.page < smc_page_cache.count ? context.page : 0;
}

static void smc_page_name(int page, char name[12])
{
    smc_context_t context = smc_context();
    memcpy(name, smc_query(&context, page)->title, 12);
    name[11] = 0;
}

static void smc_rearm(int knob_bank)
{
    /* Encoder-bank changes keep acquired faders; navigation rearms pickup. */
    if (!knob_bank) smc.picked = 0;
    smc.pending = 0xffu;
    smc.knob_i = 0;
    smc_ui_begin(0, knob_bank);
}

static void smc_capture_bank(void);
static void smc_page_set(int page)
{
    int count = smc_page_count();
    if (page < 0 || page >= count) return;
    if (smc.locked) {
        smc.lock_page = (uint8_t)page;
        smc_capture_bank();
    } else {
        smc.mixer_page[smc.view][smc_page_part(smc.view, smc.part)] = (uint8_t)page;
    }
    smc_rearm(0);
}

/* Only visible cells are targets. Empty positions never fall through to another
 * page or to the selected part's mixer, which can duplicate visible controls. */
static pref_t smc_page_target_context(const smc_context_t *context, int n)
{
    smc_query(context, -1);
    int count = smc_page_cache.count;
    if (!count) return NONE;
    int page = ((context->page < count ? context->page : 0) + smc.knob_bank * 2u + n / 4u) % count;
    return smc_query(context, page)->r[n % 4];
}

static pref_t smc_page_target(int n)
{
    smc_context_t context = smc_context();
    return smc_page_target_context(&context, n);
}

static int smc_drum_mix_context(const smc_context_t *context)
{
    if (context->view == V_SEQ && context->part < NKIT) return context->part;
    int page = context->page;
    return context->view == V_MIX && page >= 1 && page <= NKIT ? page - 1 : -1;
}

static int smc_drum_mix(void)
{
    smc_context_t context = smc_context();
    return smc_drum_mix_context(&context);
}

static int smc_drum_track(int kit, int strip)
{
    int track = (smc.locked ? smc.lock_bank : (smc.sel[kit] / 8) * 8) + strip;
    return track < NDRUM ? track : -1;
}

/* Faders use the main mixer except on drum SEQ and visible drum MIX pages. The
 * sample bank follows selection, including the final three of eleven tracks. */
static pref_t smc_target_context(const smc_context_t *context, int n)
{
    int kit = smc_drum_mix_context(context);
    if (kit >= 0) {
        int track = context->sel[kit] / 8 * 8 + n;
        return track < NDRUM ? find_ref(kit ? T_808 : T_909, track, "Level") : NONE;
    }
    return smc_home_target(n);
}

static pref_t smc_target(int n)
{
    if (ui.overlay == O_ASK) return NONE;
    if (smc.locked) return smc.lock_fader[n];
    if (smc_peek->on) return smc_peek->fader[smc_slot][n];
    smc_context_t context = smc_context();
    return smc_target_context(&context, n);
}

/* One-based owner of a visible row, including cross-strip duplicates. */
static int smc_fader_of(pref_t r)
{
    for (int i = 0; i < 8; i++)
        if (r.kind != R_NONE && smc_same(r, smc_target(i))) return i + 1;
    return 0;
}

/* Faders retain levels/returns/filter; knobs add a separate useful dimension.
 * A visible list row on any active fader is parked rather than redirected. */
static pref_t smc_bind_context(const smc_context_t *context, pref_t r);
static int smc_fader_of_context(const smc_context_t *context, pref_t r)
{
    for (int i = 0; i < 8; i++)
        if (r.kind != R_NONE && smc_same(r, smc_target_context(context, i))) return i + 1;
    return 0;
}

static pref_t smc_knob_target_context(const smc_context_t *context, int n)
{
    pref_t r;
    int kit = smc_drum_mix_context(context);
    if (kit >= 0) {
        int track = context->sel[kit] / 8 * 8 + n;
        static const char *const names[] = {"Pan", "Rev", "Dly"};
        return track < NDRUM ? find_ref(kit ? T_808 : T_909, track, names[smc.knob_bank % 3u]) : NONE;
    }
    if ((context->view == V_HOME || (context->view == V_MIX && context->page == 0))) {
        static const uint8_t params[] = {MX_CUT, MX_PAN, MX_REV, MX_DLY};
        if (n < NPARTS) return PR(R_ENG, T_MIX, part_at(n), params[smc.knob_bank % 4u]);
        if (smc.knob_bank) return NONE; /* only bank one owns the 3 main FX tail controls */
        static const pref_t tail[3] = {
            PR(R_ENG, T_FX, 0, FX_RV_DECAY), PR(R_ENG, T_FX, 0, FX_DL_FDBK),
            PR(R_ENG, T_MST, 0, MST_RESO)
        };
        return tail[n - NPARTS];
    }
    r = smc_page_target_context(context, n);
    if (((context->view == V_GLO && n == 2) || (context->view == V_MIX && n == 3)) &&
        smc_same(r, PR(R_ENG, T_MST, 0, MST_DJF)))
        r = PR(R_ENG, T_MST, 0, MST_RESO);
    if (smc_fader_of_context(context, r)) return NONE;
    for (int i = 0; i < n; i++)
        if (smc_same(r, smc_page_target_context(context, i))) return NONE;
    return smc_bind_context(context, r);
}

static pref_t smc_knob_target(int n)
{
    pref_t r;
    if (ui.overlay == O_ASK) return NONE;
    if (!smc.locked && smc_peek->on)
        return smc_peek->knob[smc_slot][n];
    if (smc.locked) {
        r = smc.lock_knob[n];
        if (r.kind == R_ENG && r.a == T_303 &&
            (r.b >= 2 || smc.lock_bass_bank[r.b] != engine_bass_bank(r.b))) return NONE;
        /* A song edit may remove the captured bar. Never alias the last bar or
         * silently recreate it on a later turn. Unlock to select a new target. */
        return (r.kind == R_SPAT || r.kind == R_SREP) &&
               (smc.lock_song_revision != song_structure_revision || smc.lock_song_len != song()->len ||
                (r.b && r.b - 1u >= song()->len)) ? NONE : r;
    }
    smc_context_t context = smc_context();
    return smc_knob_target_context(&context, n);
}

/* b is unused by these normal refs. Binding includes the pattern number:
 * changing a playing pattern while locked must not redirect an editor knob. */
static pref_t smc_bind_context(const smc_context_t *context, pref_t r)
{
    int part;
    if (in_pattern(r)) {
        part = r.kind == R_SWING ? PART_909 : r.kind == R_DLEN || r.kind == R_DRATE ? r.a :
               r.kind >= R_BLEN && r.kind <= R_BTRANS ? NKIT + r.a : context->part;
        r.b = (uint8_t)(seq.ppat[part] + 1u);
    } else if (r.kind == R_SPAT || r.kind == R_SREP) {
        /* An empty song's apparent pattern is a fallback, not an existing bar. */
        if (smc.song_sel >= song()->len) return NONE;
        r.b = (uint8_t)(smc.song_sel + 1u);
    } else if (r.kind == R_SBAR) return NONE; /* changing selection is navigation */
    return r;
}


/* Captures destinations, without opening a page or retaining a display overlay.
 * Physical Pause input is owner-captured Note 0x5D; MMC STOP stays separate. */
int smc_lock_toggle(void)
{
    if (!smc.locked) {
        if (ui_project_busy() || perf_testing() || ui.overlay == O_ASK || smk_clip_mode_on()) {
            ui_say("SMC LOCK UNAVAILABLE", 0);
            return 0;
        }
        smc.lock_kit = (uint8_t)(smc_drum_mix() + 1);
        smc.lock_bank = smc.lock_kit ? (uint8_t)(smc.sel[smc.lock_kit - 1u] / 8u * 8u) : 0;
        smc.lock_part = smc.part;
        smc.lock_view = smc.view;
        smc.lock_page = (uint8_t)smc_page_now();
        smc.lock_mixsel = smc.mixsel;
        memcpy(smc.lock_sel, smc.sel, sizeof smc.lock_sel);
        smc_capture_bank();
    } else {
        smc.mixer_page[smc.lock_view][smc_page_part(smc.lock_view, smc.lock_part)] = smc.lock_page;
    }
    smc.locked ^= 1u;
    if (smc.lock_down) smc.lock_down = 1;
    smc_rearm(0);
    ui_say(smc.locked ? "SMC TARGETS LOCKED" : "SMC FOLLOWS PAGE", 0);
    return 1;
}

static int smc_lock_ready(void)
{
    return smc.lock_down == 2 && !ui_project_busy() && !perf_testing() && ui.overlay != O_ASK &&
        smc_pause_release_lost[0] == smc_pause_release_seen[0] &&
        smc_pause_release_lost[1] == smc_pause_release_seen[1] &&
        (uint32_t)(plat_ms() - smc.lock_t0) >= 900u;
}

/* A press begun while following captures immediately. Only a NEW press begun
 * locked can arm the 900 ms unlock. Repeats never rearm or extend that hold. */
int smc_lock_button(int pressed)
{
    if (!pressed) {
        /* The first poll after the deadline can contain the actual key-up. */
        int changed = smc_lock_ready() ? smc_lock_toggle() : 0;
        /* A short Pause press shows the locked page for SMC_PEEK_MS, the
         * same as a locked PAGE press. A long press that unlocked does not. */
        if (!changed && smc.lock_down && smc.locked)
            smc_peek_locked_page();
        smc.lock_down = 0;
        return changed;
    } else if (!smc.lock_down) {
        smc.lock_down = 1;
        if (!smc.locked) return smc_lock_toggle();
        smc.lock_down = 2;
        smc.lock_t0 = plat_ms();
    }
    return 0;
}

static void smc_lock_tick(void)
{
    /* Drain input/loss first. A producer may have published a newer release
     * during this poll; defer rather than unlock before its cancellation. */
    if (smc_qr == smc_qw && (smc_slot || smc_host_r == smc_host_w) && smc_lock_ready())
        smc_lock_toggle();
}

/* Follow the sequencer's accepted 24-ppqn clock, not wall time or transport.
 * Its sample counter runs while stopped. Preserve the last period/anchor when
 * clock loss resets the external beat ring; a later pickup rephases it. */
static int smc_beat_lit(void)
{
    const volatile seq_t *clock = &seq;
    uint32_t now, since, tick_period, period = smc.beat_period;
    uint8_t q;
    int external;
    float internal;
    /* The audio ISR owns these fields. Retry if it advanced during the read,
     * rather than combine a new tick count with an older elapsed timestamp. */
    do {
        now = clock->ext_now;
        since = clock->ext_since; tick_period = clock->ext_period; q = clock->ext_q;
        external = clock->ext && !clock->clk_lost; internal = clock->bpm;
    } while (now != clock->ext_now);
    if (!period || (!external && !smc.beat_external && smc.beat_internal != internal)) {
        float bpm = internal;
        if (!(bpm >= 20.0f && bpm <= 300.0f)) bpm = 125.0f;
        period = (uint32_t)((float)FS * 60.0f / bpm);
        smc.beat_at = now;
    }
    if (external) {
        if (tick_period) period = tick_period / 32u * 3u; /* Q8 tick -> beat */
        if (period < FS / 5u) period = FS / 5u;
        if (period > FS * 3u) period = FS * 3u;
        /* ext_q counts the tick just consumed: tick one is the lit downbeat. */
        uint32_t phase = (uint32_t)((q + 23u) % 24u) * period / 24u + since;
        smc.beat_at = now - phase % period;
    }
    smc.beat_period = period;
    smc.beat_internal = internal; /* loss may round internal BPM; keep the exact visual period */
    smc.beat_external = (uint8_t)external;
    uint32_t phase = (now - smc.beat_at) % period;
    smc.beat_at = now - phase; /* keep subtraction bounded across sample-counter wrap */
    return phase < period / 2u;
}

static uint8_t smc_scaled(pref_t r)
{
    const x0x_param_t *d = pref_desc(r);
    int v;
    if (!d || !d->max || r.kind == R_ACT || r.kind == R_HDR || r.kind == R_NONE)
        return 0;
    v = pref_get(r);
    return (uint8_t)((v * 127 + d->max / 2) / d->max);
}

/* Temporary presentation only: the underlying ui/clip state is never replaced or
 * restored. A navigation edge cancels this owner rather than scheduling a write. */
#define SMC_UI_MS 1200u
/* Peer-local press ownership outlives a popup's idle deadline. */
static int smc_held(const smc_state_t *state)
{
    return smc_hold_any(state->held);
}
struct smc_ui_state {
    uint32_t until, context;
    uint8_t on, kind, strip, action, peer;
    char name[24], value[24];
};
/* Byte buffer (not a naked struct): IPA-SRA must not split fields into
 * separate BSS symbols — each split field costs a 6-byte abs load on pi32.
 * Same XIP fit technique as the Stage-2 peek repair; applied to the current
 * temporary full-control screen that replaced mapped-page peek on nightly. */
_Alignas(4) static uint8_t smc_ui_raw[sizeof(struct smc_ui_state)];
#define smc_ui (*((struct smc_ui_state *)(void *)smc_ui_raw))

static uint32_t smc_ui_context(void)
{
    uint32_t hash = 2166136261u;
    smc_context_t context = smc_context();
    const uint8_t *bytes = (const uint8_t *)&context;
    for (unsigned i = 0; i < sizeof context; i++) hash = (hash ^ bytes[i]) * 16777619u;
    uint8_t flags[] = {smc.knob_bank, smc.locked, smc.mixsel, smc.sel[0], smc.sel[1], ui.overlay, ui.help,
        project_revision, smk_clip_mode_on(), engine_bass_bank(0), engine_bass_bank(1)};
    for (unsigned i = 0; i < sizeof flags; i++) hash = (hash ^ flags[i]) * 16777619u;
    return hash;
}

/* Hide the overlay and invalidate display bands; keyboard navigation is untouched. */
static void smc_ui_off(void)
{
    if (!smc_ui.on)
        return;
    smc_ui.on = 0;
    popup_knob_full_hash = 0;
    for (int i = 0; i < 4; i++) blit_hash[i] = 0;
#if BOARD_SMK37
    { extern void smk_clip_lcd_force(void); smk_clip_lcd_force(); }
#endif
}

void smc_ui_cancel(void)
{
    smc_peek_cancel();                  /* navigation or block: no restore */
    smc_ui_off();
}

int smc_ui_active(void)
{
    if (smc_ui.on) {
        uint8_t saved = smc_slot, peer = smc_ui.peer;
        if (peer >= SMC_PEERS) {
            smc_ui_cancel(); /* stale or corrupt peer must fail closed */
            return 0;
        }
        /* smc_poll() restores smc_slot to its caller. This context belongs
         * to the peer that opened the temporary screen, not that caller. */
        smc_slot = peer;
        uint32_t context = smc_ui_context();
        smc_slot = saved;
        if (ui_project_busy() || ui.help || ui.overlay == O_ASK)
            smc_ui_cancel();            /* keyboard modal retains ownership */
        else if (smc_ui.context != context ||
            !smc_ui_edge_alive(plat_ms(), smc_ui.until,
                smc_held(&smc_states[peer])))
            smc_ui_off();               /* expiry only hides the overlay */
    }
    return smc_ui.on;
}

static void smc_ui_begin(int n, int kind)
{
    if (ui.help || ui.overlay == O_ASK || ui_project_busy()) {
        smc_ui_cancel();
        return;                         /* Help keeps its card; confirmation keeps ownership. */
    }
    if (!smc_ui.on) popup_knob_full_hash = 0;
    smc_ui.on = 1;
    smc_ui.peer = smc_slot;
    smc_ui.strip = (uint8_t)n;
    smc_ui.kind = (uint8_t)kind;
    smc_ui.context = smc_ui_context();
    smc_ui.until = plat_ms() + SMC_UI_MS;
}

/* Bounded copies also cover enum text from the clip editor. */
static void smc_ui_text(char *to, const char *from)
{
    int i = 0;
    while (from && from[i] && i < 23) { to[i] = from[i]; i++; }
    to[i] = 0;
}

void smc_ui_clip_show(int n, const char *name, const char *value)
{
    smc_ui_text(smc_ui.name, name);
    smc_ui_text(smc_ui.value, value);
    smc_ui_begin(n, 2);
}

/* Include the destination when a page labels several different controls Level. */
static void smc_ui_label(pref_t r, char *text)
{
    const char *name = pref_name(r);
    char *q = text;
    if (r.kind == R_ENG && r.a == T_MIX && r.b < NPARTS) {
        q = put_s(q, part_name(r.b));
        name = r.c == MX_LEVEL ? "LEVEL" : r.c == MX_PAN ? "PAN" : r.c == MX_CUT ? "CUTOFF" : pref_name(r);
        *q++ = ' ';
    } else if (r.kind == R_ENG && (r.a == T_909 || r.a == T_808) && r.b < NDRUM) {
        q = put_s(q, engine_voice_name(r.a, r.b));
        *q++ = ' ';
    }
    if (r.kind == R_ENG && r.a == T_FX && r.c == FX_RV_DECAY) name = "REVERB DECAY";
    if (r.kind == R_ENG && r.a == T_FX && r.c == FX_DL_FDBK) name = "DELAY FEEDBACK";
    if (r.kind == R_ENG && r.a == T_MST && r.c == MST_RESO) name = "FILTER RESONANCE";
    /* Destination prefixes have at most eight bytes; keep each complete label bounded. */
    while (*name && q < text + 23) *q++ = *name++;
    *q = 0;
}


static int smc_led(int note);
static void smc_fx_publish(void);
static void smc_fx_main_tick(void);
static void smc_fx_clear(void);
static void smc_fx_main_nav(int which);
static int smc_fx_bus_now(uint8_t note);
static int smc_home_held(void);
static uint8_t smc_fx_tap_nav_once; /* Replays original nav on short FX-view taps. */
#define SMC_FX_HOLD_MS 180u
static int smc_lock_blocks(uint8_t note);
/* Shared navigation descriptors: input dispatch and screen captions read these. */
static const uint8_t SMC_VIEW[4][3] = {
    {V_FX, V_FX, V_HOME}, {V_MIX, V_MIX, V_PART},
    {0, 0, 0}, {V_FX, V_FX, V_MIX}
};
static const int8_t SMC_PAGE[4][3] = {
    {0, 1, 0}, {-1, -1, 0}, {0, 0, 0}, {0, 1, 3}
};
/* SMC navigation never calls keyboard SCALE/CHORD/ARP field exporters.
 * Their FM-1 definitions remain untouched: the keyboard owns those fields. */
static int smc_nav_key(int note)
{
    return note == 5 ? (smk_clip_mode_on() && ui.overlay == O_NONE ? B_GLO : B_SEL) :
           note == 6 ? B_HOME : note == 14 ? B_GLO : -1;
}
static int smc_clip_stage_key(int note)
{
    return !smc.locked && ui.overlay == O_NONE && smk_clip_mode_on() &&
           (note == 7 || note == 15 || note == 31);
}
#define SMC_FILL_NOTE 2u                /* BRK strip REC on the FX page */
static const char *smc_button_caption(int note)
{
    int kit = smc_drum_mix(), strip = note & 7, row = note >> 3;
    /* #688/#788: the clip grid's eighth strip steps the clip stage. */
    if (smc_clip_stage_key(note))
        return row == 1 ? "PREV" : "NEXT";
    if (kit >= 0 && smc_drum_track(kit, strip) < 0) return "--";
    if (smc_lock_blocks((uint8_t)note)) return "X";
    /* On the FX view each of the four physical buttons has its own
     * bus-suited, page-specific caption; -- is an unassigned button. */
    if (kit < 0 && row < SMCFX_BUTTONS) {
        int bus = smc_fx_bus_now((uint8_t)note);
        if (bus >= 0 && note == SMC_FILL_NOTE) return "FILL";
        if (bus >= 0) {
            if (!smc.fx_ready) smc_fx_publish();
            uint8_t fx = smcfx_strip_get(&smc.fx_strip, smc.fx_page, bus, row);
            return fx == SMCFX_EMPTY ? "--" : SMCFX_SHORT[fx];
        }
    }
    if (row == 2) return "M";
    if (row == 3 && kit >= 0) return "SEL";
    if (row == 3 && kit < 0) {
        int bus = smc_fx_bus_now((uint8_t)note);
        if (bus >= 0) {
            if (!smc.fx_ready) smc_fx_publish();
            return smcfx_select_caption(bus, smc_home_held(),
                                        (smc.fx_down >> bus) & 1u,
                                        smc.fx_effect[bus]);
        }
        if (strip == 7) return "MIX";   /* strip-8 MIX cycle, as smc_button_apply routes it */
        return "SEL";
    }
    if (kit >= 0 || strip < NPARTS) return row ? "S" : "R";
    int key = smc_nav_key(note);
    if (key == B_SEL) return "MIX";
    if (key == B_GLO) return smc.view == V_GLO ? "BACK" : "GLOB";
    if (key == B_HOME) return smc.view==V_HOME?"SONG":"HOME";
    if (strip == 7 && row == 0) return smc.view == V_HOME ? "SONG" : "HOME";
    if (strip == 7 && row == 1) return smc.view == V_PART ? "SEQ" : smc.view == V_SEQ && part_is_303(smc.part) ? "GEN" : "PART";
    if (strip == 7 && row == 3) return "MIX";
    int view = SMC_VIEW[row][strip - NPARTS];
    return view == V_HOME ? "HOME" : view == V_MIX ? "MIX" : view == V_PART ? "PART" : "FX";
}

/* Keep routing captions authoritative; only their unambiguous pictures replace ink. */
static int smc_button_symbol(int note, const char *s)
{
    /* Reuse the button caption already resolved for this grid cell. */
    if (!s[0] || s[0]=='-' || s[0]=='X') return UI_G_NONE;
    if (smc_fx_bus_now((uint8_t)note)>=0 && !strcmp_s(s,"FILL")) return UI_G_FX_STUTTER;
    if (smc_fx_bus_now((uint8_t)note)>=0 && strcmp_s(s,"CYC")) return UI_G_NONE;
    if (!s[1]) return s[0]=='R'?UI_G_RECORD:s[0]=='M'?UI_G_MUTE:s[0]=='S'?UI_G_SOLO:UI_G_NONE;
    if (!strcmp_s(s,"NEXT")) return UI_G_NEXT;
    if (!strcmp_s(s,"PREV") || !strcmp_s(s,"BACK")) return UI_G_PREV;
    if (!strcmp_s(s,"HOME")) return UI_G_HOME;
    if (!strcmp_s(s,"MIX") || !strcmp_s(s,"MST")) return UI_G_MIX;
    if (!strcmp_s(s,"SEQ")) return UI_G_PATTERN;
    if (!strcmp_s(s,"SONG")) return UI_G_SONG;
    if (!strcmp_s(s,"PART")) return UI_G_SOUND;
    if (!strcmp_s(s,"GLOB")) return UI_G_GLOBE;
    if (!strcmp_s(s,"LIST")) return UI_G_LIST;
    if (!strcmp_s(s,"SEL")) return UI_G_SELECT;
    if (!strcmp_s(s,"OK")) return UI_G_CHECK;
    if (!strcmp_s(s,"CYC")) return UI_G_CYCLE;
    return UI_G_NONE;
}

/* The encoder and fader use the same bounded native value rendering. Keeping
 * one outline avoids duplicating formatting and width trimming in every grid. */
static UI_DRAW void smc_ui_strip_value(pref_t r, int x, int y, uint16_t color)
{
    char value[32], unit[12];
    if (r.kind == R_NONE) put_s(value, "--");
    else pref_value_of(r, pref_get(r), value, unit);
    char *end = value; while (*end) end++;
    while (tw(&FONT_T, value) > 27 && end > value) *--end = 0;
    text_c(x, y, &FONT_T, value, color);
}

/* Eight physical strips, left to right: encoder above, fader left of M/S/R.
 * Keep this geometry even when a target is inactive; position is the user's map. */
static UI_DRAW void smc_ui_grid(void)
{
    static const uint8_t NOTES[4] = {16, 8, 0, 24};
    /* Strips 0..4 = part_s (PART_N / BRK); 5..7 = send/master FX. */
    static const char *const MAIN_FX[3] = {"RVB", "DLY", "FLT"};
    int kit = smc_drum_mix();
    int view = smc.locked ? smc.lock_view : smc.view;
    /* Selection follows SMC, independently of the touched control.
     * A locked bank can differ: no lane is selected if it is outside this bank.
     * LOCK in the header describes captured targets, never the title highlight. */
    int selected = kit >= 0 ? smc.sel[kit] - smc_drum_track(kit, 0) :
        view == V_FX ? 5 + smc_page_now() :
        view == V_MIX ? (smc_page_now() == 3 ? 7 : part_position(smc.mixsel)) : part_position(smc.locked ? smc.lock_part : smc.part);
    for (int n = 0; n < 8; n++) {
        pref_t f = smc_target(n), k = smc_knob_target(n);
        char name[24];
        int x = n * 30, active = smc_ui.kind < 2 && n == smc_ui.strip;
        uint16_t fc = active && smc_ui.kind == 0 ? C_HI : C_GRAY;
        uint16_t kc = active && smc_ui.kind == 1 ? C_HI : C_GRAY;
        if (n) cv_rect(x, 0, 1, 138, C_LINE);
        if (kit >= 0) {
            int track = smc_drum_track(kit, n);
            if (track < 0) put_s(name, "--");
            else if ((smc.locked ? smc.lock_view : smc.view) == V_SEQ)
                put_s(name, engine_voice_name(kit ? T_808 : T_909, track));
            else put_i(name, track + 1);
        } else put_s(name, n < NPARTS ? part_s(part_at(n)) : MAIN_FX[n - NPARTS]);
        int page_knobs = kit < 0 && view != V_HOME && !(view == V_MIX && smc_page_now() == 0);
        if (n == selected) cv_rect(x + 1, 0, 28, 13, UI_N_SELECT);
        text_c(x + 15, 1, &FONT_T, name,
               n == selected ? SOUND_INK : page_knobs ? C_DIM : C_WHITE);
        const felucca_font_t *label_font = &FONT_T;
        if (k.kind == R_NONE) put_s(name, "--");
        else {
            const char *label = pref_name(k);
            if (k.kind == R_ENG && k.a == T_MIX && k.c == MX_PAN) label = "PAN";
            if (k.kind == R_ENG && k.a == T_MIX && k.c == MX_CUT) label = "CUT";
            if (k.kind == R_ENG && k.a == T_FX && k.c == FX_RV_DECAY) label = "DECAY";
            if (k.kind == R_ENG && k.a == T_FX && k.c == FX_DL_FDBK) label = "FDBK";
            if (k.kind == R_ENG && k.a == T_MST && k.c == MST_RESO) label = "RESO";
            if (k.kind == R_BLEN || k.kind == R_DLEN) label = "LEN";
            if (k.kind == R_BDIR) label = "DIR";
            if (k.kind == R_BTRANS) label = "TRNS";
            if (k.kind == R_FREEPLAY) label = "FREE";
            smc_ui_text(name, label);
            if (tw(label_font, caps_of(name)) > 27) label_font = &FONT_XS;
        }
        text_c(x + 15, 14, label_font, caps_of(name), k.kind == R_NONE ? C_DIM : kc);
        /* Same authoritative value/arc renderer as the keyboard knob strip. */
        if (k.kind != R_NONE) {
            int bipolar = k.kind == R_BTRANS || is_pan(k) ||
                (k.kind == R_ENG && k.a == T_MST && k.c == MST_DJF);
            if (bipolar) cv_rect(x + 14, 25, 2, 3, C_WHITE);
            arc(x + 15, 36, 8, (float)smc_scaled(k) / 127.0f, C_LINE, kc, bipolar);
        } else text_c(x + 15, 30, &FONT_T, "--", C_DIM);
        smc_ui_strip_value(k, x + 15, 46, k.kind == R_NONE ? C_DIM : kc);
        cv_rect(x + 3, 64, 2, 51, f.kind == R_NONE ? C_LINE : C_DIM);
        if (f.kind != R_NONE) {
            int target = 111 - smc_scaled(f) * 45 / 127;
            /* Source #688: color the fader's destination travel, without
             * replacing its physical pickup marker or newer UI materials. */
            uint16_t travel = kit >= 0 ? PART_COL[kit] :
                n < NPARTS ? PART_COL[part_at(n)] : C_AMB;
            cv_rect(x + 3, target, 2, 115 - target, travel);
            cv_rect(x + 1, target, 6, 4, fc);
            /* A fine white marker is physical position until pickup is acquired. */
            if (!(smc.picked & (1u << n)) && seq.metro_view <= 16u)
                cv_rect(x + 1, 111 - smc.last[n] * 45 / 127, 6, 1, C_WHITE);
        }
        int fx_view = kit < 0 && smc.view == V_FX && ui.overlay == O_NONE;
        for (unsigned row = 0; row < (fx_view ? 4u : 3u); row++) {
            int y = 62 + row * 12;
            uint8_t note = (uint8_t)(NOTES[row] + n);
            int fx_held = fx_view && smc.fx_strip.key_bus[note] < SMCFX_N;
            uint16_t c = fx_held ? C_HI : fx_view ? C_GRAY :
                smc_led(note) ? C_HI : f.kind == R_NONE ? C_DIM : C_GRAY;
            const char *caption = smc_button_caption(note);
            if (caption[0] == 'X' || caption[0] == '-') c = C_DIM;
            cv_rect(x + 8, y, 22, 11, C_LINE);
            int symbol=smc_button_symbol(note,caption);
            if (symbol) {
                ui_pictogram(x+14,y+1,symbol,1,c);
                if (symbol==UI_G_RECORD || symbol==UI_G_MUTE || symbol==UI_G_SOLO) {
                    cv_rect(x+26,y+4,3,3,c);
                    if (!smc_led(note)) cv_rect(x+27,y+5,1,1,C_BLACK);
                }
            } else {
                const felucca_font_t *font = tw(&FONT_T, caption) <= 20 ? &FONT_T : &FONT_XS;
                const capm_t *cap = caps(font);
                int text_y = y + 1 + (9 - (cap->bot - cap->top + 1)) / 2 - cap->top;
                text_c(x + 19, text_y, font, caption, c);
            }
        }
        smc_ui_strip_value(f, x + 15, 122, fc);
    }
}

/* Prefer the displayed physical key; after its release, show another held key. */
static int smc_fx_header_note(void)
{
    if (smc.view != V_FX || ui.overlay != O_NONE || smk_clip_mode_on() || ui.help) return -1;
    int note = smc_ui.action;
    if (note < 32 && (smc.held[note >> 3] & (1u << (note & 7))) &&
        smc.fx_strip.key_bus[note] < SMCFX_N) return note;
    for (note = 0; note < 32; note++)
        if ((smc.held[note >> 3] & (1u << (note & 7))) &&
            smc.fx_strip.key_bus[note] < SMCFX_N) return note;
    return -1;
}

static int smc_fx_symbol(uint8_t fx)
{
    static const uint8_t symbols[SMCFX_NFX] = {
        UI_G_FX_GATE, UI_G_FX_REVERB, UI_G_FX_HIGHPASS, UI_G_FX_DELAY, UI_G_FX_LOWPASS,
        UI_G_FX_GATE8, UI_G_FX_GATE16, UI_G_FX_TRANCE, UI_G_FX_STUTTER, UI_G_FX_SHUFFLE
    };
    return fx < SMCFX_NFX ? symbols[fx] : UI_G_FX_EMPTY;
}

/* #815 item6-after-fill: left, the fill (pattern, roll, play and eight step
 * bars that light as the bar passes; amber = waiting for the bar); right, the
 * effect this key no longer throws, greyed, between the arrows. */
static void smc_fill_panel(int bus)
{
    const uint16_t amber=RGB(255,190,77), bright=RGB(145,239,246);
    const uint16_t green=RGB(152,247,160), dim_ink=RGB(45,70,72);
    int on = seq.fill_on && seq.fill_req, len = seq_part_len(&seq, TRK_DRUM);
    int lit = on && len > 0 ? (seq.t[TRK_DRUM].pos * 8) / len : -1;
    uint8_t under = smcfx_strip_get(&smc.fx_strip, smc.fx_page, bus, smcfx_button(SMC_FILL_NOTE));
    cv_rect(5,7,108,67,RGB(14,27,32));
    cv_rect(5,7,108,1,seq.fill_req?C_WHITE:dim_ink);
    cv_rect(5,73,108,1,RGB(68,76,64));
    cv_rect(125,7,110,67,RGB(15,32,37));
    cv_rect(125,7,110,1,bright);
    cv_rect(125,73,110,1,dim_ink);
    ui_pictogram(15,15,UI_G_PATTERN,2,amber);
    ui_pictogram(49,14,UI_G_FX_STUTTER,2,seq.fill_req?C_WHITE:C_GRAY);
    ui_pictogram(84,19,on?UI_G_PLAY:UI_G_HOLD,1,on?green:amber);
    for(int k=0;k<8;k++) {
        int h=(k%3==0?12:k%3==1?7:16), x=12+k*12;
        uint16_t c=on?(k<=lit?green:dim_ink):(seq.fill_req?amber:dim_ink);
        cv_rect(x,64-h,7,h,c);
        cv_rect(x,65,7,2,dim_ink);
    }
    ui_pictogram(137,25,UI_G_PREV,2,bright);
    ui_pictogram(166,21,under==SMCFX_EMPTY?UI_G_FX_EMPTY:smc_fx_symbol(under),3,C_GRAY);
    ui_pictogram(207,25,UI_G_NEXT,2,bright);
    ui_pictogram(175,54,UI_G_HOLD,1,C_GRAY);
    cv_rect(157,65,55,2,dim_ink);
    cv_rect(173,65,24,2,amber);
}

static void smc_ui_draw_peer(void)
{
    char name[24], num[32], unit[12], tag[80];
    const char *status = 0;
    int status_symbol=UI_G_CHECK, value_symbol=UI_G_NONE, action_state=-1, target_number=0;
    int held_fx=-1;   /* M6: a held FX key's effect, drawn as the approved #815 item-6 footer */
    pref_t r = smc_ui.kind == 1 ? smc_knob_target(smc_ui.strip) : smc_target(smc_ui.strip);
    int kit = smc_drum_mix();
    int fx_note = smc_fx_header_note();
    cv_begin(240, HDR_H, C_BLACK);
    {
        static const char *const main_bank[] = {"CUT+FX", "PAN+FX", "RVB+FX", "DLY+FX"};
        static const char *const drum_bank[] = {"PAN", "REVERB", "DELAY"};
        smc_context_t context = smc_context();
        char *end = put_s(tag, "");
        if (kit >= 0) {
            end = put_i(put_s(put_s(end, part_name(kit)), " B"),
                        (smc.locked ? smc.lock_bank / 8 : smc.sel[kit] / 8) + 1);
            put_s(put_s(end, " "), drum_bank[smc.knob_bank % 3u]);
        } else if (!smc.locked && smk_clip_mode_on()) {
            put_s(end, "CLIP KEYS");   /* 42de2893: clip-mode tag on the SMC header */
        } else if (context.view == V_HOME || (context.view == V_MIX && smc_page_now() == 0)) {
            put_s(end, main_bank[smc.knob_bank % 4u]);
        } else {
            int count = smc_page_count();
            int page = count ? (smc_page_now() + smc.knob_bank * 2u) % count : 0;
            char page_name[12];
            smc_page_name(page, page_name);
            if (context.view == V_PART || context.view == V_SEQ || context.view == V_GEN)
                end = put_s(put_s(end, part_s(context.part)), " ");
            end = put_i(put_s(end, "P"), page + 1);
            put_s(put_s(end, " "), page_name);
        }
        int max_width = fx_note >= 0 ? (smc.locked ? 147 : 160) : (smc.locked ? 167 : 180);
        while (tw(&FONT_XS, tag) > max_width) {
            /* Keep complete words beside the physical-control indicator. */
            char *space = tag;
            for (char *at = tag; *at; at++)
                if (*at == ' ') space = at;
            if (space == tag) {
                char *end = tag;
                while (*end) end++;
                if (end == tag) break;
                end[-1] = 0;
            } else *space = 0;
        }
    }
    if (smc.locked) ui_pictogram(5,5,UI_G_LOCK,1,C_HI);
    ui_pictogram(smc.locked?18:5,5,UI_G_KNOB,1,C_GRAY);
    cv_text(smc.locked?31:18, vc(&FONT_XS, 0, HDR_H), &FONT_XS, caps_of(tag), C_GRAY);
    if (fx_note >= 0) {
        int bus = smc.fx_strip.key_bus[fx_note];
        ui_pictogram(182,1,smc_fx_symbol(smc.fx_strip.held_fx[bus][fx_note >> 3]),2,C_HI);
    }
    int control=smc_ui.kind==3?UI_G_KEY:smc_ui.kind==1 || smc_ui.kind==2?UI_G_KNOB:UI_G_FADER;
    if (smc_ui.kind==3 && smc_ui.action>=0x5D) {
        control=smc_ui.action==0x5F?UI_G_RECORD:smc_ui.action==0x5E?UI_G_PLAY:UI_G_STOP;
        ui_pictogram(221,5,control,1,C_HI);
    } else {
        ui_pictogram(209,5,control,1,C_HI);
        put_i(tag, smc_ui.strip+1);
        text_r(235,vc(&FONT_S,0,HDR_H),&FONT_S,tag,C_HI);
    }
    cv_commit_header();
    cv_begin(240, 2 * BAND_H, C_BLACK);
    cv_band(0, 2 * BAND_H);
    smc_ui_grid();
    cv_commit_rect(1, 0, MAIN_Y);
    cv_begin(240, KNOB_H, C_BLACK);
    cv_rect(0, 0, 240, 1, C_LINE);
    if (smc_ui.kind == 2) {
        put_s(name, smc_ui.name);
        put_s(num, smc_ui.value); unit[0] = 0;
    } else if (smc_ui.kind == 3) {
        int note = smc_ui.action;
        int bus = smc_fx_bus_now((uint8_t)note);
        if (bus >= 0 && note == SMC_FILL_NOTE) {
            smc_fill_panel(bus);       /* #815 item6-after-fill */
            goto commit;
        }
        if (bus >= 0) {
            smc_fx_publish();
            int owned = note < 32 && smc.fx_strip.key_bus[note] < SMCFX_N;
            if (owned) bus = smc.fx_strip.key_bus[note];
            int page = owned ? smcfx_strip_key_page(&smc.fx_strip, (unsigned)note) : smc.fx_page;
            put_s(name, bus < NPARTS ? part_name(bus) : SMCFX_BUS_NAME[bus]);
            uint8_t fx = owned ? smc.fx_strip.held_fx[bus][note >> 3] :
                smcfx_strip_get(&smc.fx_strip, page, bus, smcfx_button((uint8_t)note));
            if (fx == SMCFX_EMPTY) put_s(num, "--");
            else put_s(num, SMCFX_LONG[fx]);
            status = SMCFX_PAGE_NAME[page];
            status_symbol=(smc.fx_down & (uint8_t)(1u<<bus))?UI_G_HOLD:UI_G_PATTERN;
            if (owned && (smc.held[note >> 3] & (1u << (note & 7)))) held_fx = fx;
        } else {
            if (note < 24) {
                if (kit < 0 && smc_ui.strip == 7) r = PR(R_ENG, T_FX, 0, FX_VOLUME);
                smc_ui_label(r, name);
                if (note >= 16) {
                    char *end = name;
                    while (*end && *end != ' ') end++;
                    *end=0; /* The picture carries MUTE; retain its destination name. */
                }
            } else name[0]=0;
            value_symbol=note>=0x5D?(note==0x5F?UI_G_RECORD:seq.playing?UI_G_PLAY:UI_G_STOP):
                note<8?UI_G_RECORD:note<16?UI_G_SOLO:UI_G_MUTE;
            action_state=note>=0x5D?(note==0x5F?ui.rec:seq.playing):note<8?ui.rec:smc_led(note);
            num[0]=0;
            status_symbol=UI_G_NONE; /* Result is shown by the positional toggle. */
        }
        unit[0] = 0;
    } else if (smc_ui.kind == 1 && r.kind == R_NONE) {
        smc_ui_label(smc_page_target(smc_ui.strip), name);
        target_number=smc_fader_of(smc_page_target(smc_ui.strip));
        put_i(num,target_number);
        value_symbol=status_symbol=UI_G_FADER;
        unit[0] = 0;
    } else {
        smc_ui_label(r, name);
        pref_value_of(r, pref_get(r), num, unit);
        if (smc_ui.kind == 0 && !(smc.picked & (1u << smc_ui.strip)))
            status_symbol=smc.last[smc_ui.strip]<smc_scaled(r)?UI_G_UP:UI_G_DOWN;
    }
    if (held_fx >= 0) {
        /* #815 item 6 (approved): one panel; HOLD + effect glyph, FX + < >, the effect name large. */
        const uint16_t bright=RGB(145,239,246), dim_ink=RGB(45,70,72), amber=RGB(255,190,77);
        int symbol = held_fx == SMCFX_EMPTY ? UI_G_FX_EMPTY : smc_fx_symbol((uint8_t)held_fx);
        cv_rect(5,5,230,72,RGB(13,31,36));
        cv_rect(5,5,230,1,bright); cv_rect(5,76,230,1,dim_ink);
        cv_rect(5,5,1,72,dim_ink); cv_rect(234,5,1,72,dim_ink);
        cv_rect(11,9,51,18,RGB(22,61,64));
        ui_pictogram(15,10,UI_G_HOLD,1,amber);
        ui_pictogram(33,10,symbol,1,bright);
        text_c(146,10,&FONT_B,"FX + < >",C_WHITE);
        cv_rect(12,30,216,1,dim_ink);
        ui_pictogram(16,42,UI_G_PREV,2,bright);
        ui_pictogram(206,42,UI_G_NEXT,2,bright);
        text_c(120,34,tw(&FONT_M,num) > 174 ? &FONT_B : &FONT_M,num,C_WHITE);
        goto commit;
    }
    text_c(120, 4, tw(&FONT_S, name) > 232 ? &FONT_XS : &FONT_S, caps_of(name), C_WHITE);
    if (action_state>=0) {
        ui_pictogram(96,23,value_symbol,2,C_HI);
        ui_state_toggle(126,28,action_state,C_HI);
    } else { const felucca_font_t *font = &FONT_M;
      int uw = unit[0] ? tw(&FONT_XS, unit) + 2 : 0;
      if (tw(font, num) + uw > 228) font = &FONT_B;
      int gw=value_symbol?22:0;
      int x = 120 - (tw(font, num) + uw + gw) / 2;
      if (value_symbol) {ui_pictogram(x,24,value_symbol,2,C_HI);x+=gw;}
      x = cv_text(x, 22, font, num, C_HI);
      if (unit[0]) cv_text(x + 2, base_y(font, 22, &FONT_XS), &FONT_XS, unit, C_GRAY);
    }
    if (status) {
        int x=120-(12+tw(&FONT_XS,status))/2;
        ui_pictogram(x,49,status_symbol,1,C_HI);
        cv_text(x+12,49,&FONT_XS,status,C_HI);
    } else if (status_symbol==UI_G_UP || status_symbol==UI_G_DOWN) {
        ui_pictogram(108,49,status_symbol,1,C_HI);
        ui_pictogram(123,49,UI_G_TARGET,1,C_WHITE);
    } else if (status_symbol) {
        ui_pictogram(target_number?108:116,49,status_symbol,1,C_HI);
        if (target_number) {put_i(tag,target_number);cv_text(121,49,&FONT_XS,tag,C_HI);}
    }
commit:
    cv_commit_popup_knobs();
}
/* Page-peek is a distinct presentation mode. Keep the full SMC overlay
 * for every other view, but let the real page paint its live meters while a
 * small control-feedback header remains visible during peek. */
void smc_ui_draw(void)
{
    uint8_t saved=smc_slot;
    smc_slot=smc_ui.peer<SMC_PEERS?smc_ui.peer:0;
    if (smc_peek->on) {
        char label[24], value[32], unit[12], banner[96], *q;
        pref_t r = smc_ui.kind == 1 ? smc_knob_target(smc_ui.strip) :
                   smc_target(smc_ui.strip);
        draw_header();
        draw_main();
        draw_knobs();
        smc_ui_label(r, label);
        q = put_i(put_s(banner, smc_ui.kind == 1 ? "SMC K" : "SMC F"),
                  smc_ui.strip + 1);
        q = put_s(put_s(q, " "), label);
        if (r.kind != R_NONE) {
            pref_value_of(r, pref_get(r), value, unit);
            q = put_s(put_s(q, " "), value);
        }
        while (q > banner && tw(&FONT_XS, banner) > 232) *--q = 0;
        /* Second header line: the same pickup / ACTIVE status as the #737
         * approved peek, so a fader that has not caught its target says so. */
        {
            const char *status = "ACTIVE";
            uint16_t sc = C_GRAY;
            if (smc_ui.kind == 0 && r.kind != R_NONE &&
                !(smc.picked & (1u << smc_ui.strip))) {
                status = smc.last[smc_ui.strip] < smc_scaled(r) ?
                         "PICKUP: MOVE UP TO TARGET" : "PICKUP: MOVE DOWN TO TARGET";
                sc = C_HI;
            }
            cv_begin(240, HDR_H, C_BLACK);
            cv_rect(0, 0, 240, HDR_H, C_BLACK);
            text_c(120, vc(&FONT_XS, 0, 10), &FONT_XS, caps_of(banner), C_HI);
            text_c(120, vc(&FONT_T, 10, 10), &FONT_T, status, sc);
            cv_commit(0, 0, 0);
        }
    } else smc_ui_draw_peer();
    smc_slot=saved;
}


/* Page peek is presentation only. The old keyboard context and both SMC
 * peers' parameter targets survive while live meters and LEDs follow the page. */
static __attribute__((noinline)) void smc_peek_page(int view, int page, int mix, int part)
{
    if (ui.overlay || ui.help || smk_clip_mode_on() || perf_testing() || ui_project_busy())
        return;
    if (smc_peek->on) {
        if (smc_peek->peer != smc_slot) return;
        if (smc_peek->view == view && smc_peek->page == page &&
            smc_peek->mixsel == mix && smc_peek->part == part) {
            smc_peek->until = plat_ms() + SMC_PEEK_MS;
            return;
        }
    } else {
        if (ui.view == view && cur_page() == page && ui.mixsel == mix && ui.part == part)
            return;  /* already there; never create a nested restore point */
        smc_peek->saved_view = ui.view;
        smc_peek->saved_page = (uint8_t)cur_page();
        smc_peek->saved_mixsel = ui.mixsel;
        smc_peek->saved_prev = ui.prev_view;
        smc_peek->saved_part = ui.part;
        smc_peek->n_cursors = 0;
        /* Cache before changing the UI; peers continue editing their
         * originally visible destinations even when the real peek page differs. */
        uint8_t saved_slot = smc_slot;
        for (unsigned peer = 0; peer < SMC_PEERS; peer++) {
            smc_slot = (uint8_t)peer;
            for (int i = 0; i < 8; i++) {
                smc_peek->fader[peer][i] = smc_target(i);
                smc_peek->knob[peer][i] = smc_knob_target(i);
            }
        }
        smc_slot = saved_slot;
        smc_peek->peer = smc_slot;
        smc_peek->on = 1;
    }
    /* Save before build_pages(), which can itself clamp the target cursor.
     * If the small bounded snapshot fills, leave the current peek unchanged. */
    if (!smc_peek_save_cursor(view, part)) return;
    ui.view = (uint8_t)view;
    ui.part = (uint8_t)part;
    ui.mixsel = (uint8_t)mix;
    build_pages();
    if (page < 0 || page >= pg.n) {
        /* The locked page's captured layout may have been invalidated. */
        ui.view = smc_peek->saved_view;
        ui.part = smc_peek->saved_part;
        ui.mixsel = smc_peek->saved_mixsel;
        ui.prev_view = smc_peek->saved_prev;
        build_pages();
        if (smc_peek->saved_page < pg.n)
            *page_of(ui.view) = smc_peek->saved_page;
        smc_peek_restore_cursors();
        smc_peek_cancel();
        return;
    }
    *page_of(view) = (uint8_t)page;
    smc_peek->view = (uint8_t)view;
    smc_peek->page = (uint8_t)page;
    smc_peek->mixsel = (uint8_t)mix;
    smc_peek->part = (uint8_t)part;
    smc_peek->until = plat_ms() + SMC_PEEK_MS;
}

/* Faders and HOME encoders open their real strip page, never the menu. */
static void smc_peek_begin(int n)
{
    static const uint8_t map[8] = {
        V_MIX, V_MIX, V_MIX, V_MIX, V_MIX,
        V_FX, V_FX | 0x10, V_MIX | (SMC_PEEK_MASTER << 4)
    };
    int mix = n < 5 ? n : ui.mixsel;
    smc_peek_page(map[n] & 15u, map[n] >> 4, mix, ui.part);
}

static void smc_peek_locked_page(void)
{
    if (!smc.locked) return;
    smc_peek_page(smc.lock_view, smc.lock_page,
        smc.lock_view == V_MIX && !smc.lock_page && smc.lock_part < NPARTS
            ? smc.lock_part : ui.mixsel, smc.lock_part);
}

/* Restore 1200 ms after the last move. A user page change drops the restore. */
static __attribute__((noinline)) void smc_peek_tick(void)
{
    if (!smc_peek->on)
        return;
    if (ui.view != smc_peek->view || cur_page() != smc_peek->page ||
        ui.part != smc_peek->part || ui.mixsel != smc_peek->mixsel) {
        smc_peek->on = 0;
        return;
    }
    if ((int32_t)(plat_ms() - smc_peek->until) < 0)
        return;
    smc_peek_restore_cursors();  /* timeout, not intentional navigation */
    ui.view = smc_peek->saved_view;
    ui.part = smc_peek->saved_part;
    ui.mixsel = smc_peek->saved_mixsel;
    ui.prev_view = smc_peek->saved_prev;
    build_pages();
    if (smc_peek->saved_page < pg.n)
        *page_of(ui.view) = smc_peek->saved_page;
    smc_peek->on = 0;
    if (smc_ui.on) {                  /* a held control keeps its overlay */
        uint8_t saved = smc_slot;
        smc_slot = smc_ui.peer;
        smc_ui.context = smc_ui_context();
        smc_slot = saved;
    }
}

static void smc_show(int n, int knob, pref_t r)
{
    if ((unsigned)n < 8u && r.kind != R_NONE &&
        (smc_same(r, smc_home_target(n)) ||
         (knob && (smc.locked ? smc.lock_view == V_HOME :
                   smc_peek->on ? smc_peek->saved_view == V_HOME : ui.view == V_HOME))))
        smc_peek_begin(n);            /* before the overlay: its context is the peek page */
    smc_ui_begin(n, knob);
}

static void smc_notice(int n)
{
    pref_t r = smc_target(n);
    uint8_t v = smc_scaled(r);
    uint8_t bit = (uint8_t)(1u << n);
    if (!smc_same(r, smc.target[n]) || v != smc.value[n]) {
        smc.target[n] = r;
        smc.value[n] = v;
        smc.picked &= (uint8_t)~bit;
        smc.pending |= bit;
    }
}

static void smc_fader(int n, uint8_t v)
{
    pref_t r;
    const x0x_param_t *d;
    uint8_t bit, old;
    int crossed, nv, moved;
    if (n < 0 || n >= 8)
        return;
    bit = (uint8_t)(1u << n);
    /* A repeated absolute sample is not a new gesture. Keep this history
     * separate from acceptance: target edits must retain crossing history. */
    moved = !(smc.input_seen & bit) || smc.last[n] != v;
    smc.input_seen |= bit;
    smc_notice(n);
    r = smc.target[n];
    d = pref_desc(r);
    if (!d || !d->max || r.kind == R_ACT || r.kind == R_HDR || r.kind == R_NONE) {
        smc.last[n] = v;
        smc.seen |= bit;
        return;
    }
    old = smc.value[n];
    crossed = smc_pickup_reached(smc.last[n], smc.seen & bit, old, v);
    smc.last[n] = v;
    smc.seen |= bit;
    if (!(smc.picked & bit)) {
        /* Like the keyboard faders: a muted level takes over at once. */
        if (!moved || (!crossed && !volume_muted(r)))
            goto show;
        smc.picked |= bit;
    } else crossed = 0;                /* acquisition must publish even an equal saved value */
    nv = (v * d->max + 63) / 127;
    if (crossed || nv != pref_get(r)) {
        pref_set(r, nv);
        if (r.kind == R_ENG)
            PARAM_TRACE(PARAM_SMC_PICKUP, r.a, r.b, r.c, pref_get(r));
        motion_touch(r);
        smc.value[n] = smc_scaled(r);
        smc.pending |= bit;
    }
show:
    if (moved) {
        smc_show(n, 0, r);
        ui.act_t = plat_ms();
    }
}

static void smc_knob(int n, int delta)
{
    uint32_t saved_t;
    uint8_t saved_run;
    if (ui.overlay == O_ASK)
        return;
    /* Resolve under the edit hold. Cache lookup checks both live bass banks,
     * so unlocked refs cannot outlive a Chicago/Miami model switch. */
    engine_bass_edit_hold(1);
    pref_t r = smc_knob_target(n);
    if (r.kind == R_NONE || r.kind == R_HDR || r.kind == R_ACT) {
        if (r.kind == R_NONE && smc_fader_of(smc_page_target(n))) smc_ui_begin(n, 1);
        engine_bass_edit_hold(0);
        return;
    }
    /* Eight strips share one acceleration slot. Keep it off the panel encoders, and
     * start again when the finger moves to another strip. */
    saved_t = ui.enc_t[EN_K1];
    saved_run = ui.enc_run[EN_K1];
    if (smc.knob_i != (uint8_t)(n + 1)) {
        ui.enc_t[EN_K1] = 0;
        ui.enc_run[EN_K1] = 0;
        smc.knob_i = (uint8_t)(n + 1);
    } else {
        ui.enc_t[EN_K1] = smc.knob_t;
        ui.enc_run[EN_K1] = smc.knob_run;
    }
    /* The panel curve (up to x8, x16 on a wide range) is too far once the
     * relative byte has already counted the detents. A slow click stays one. */
    accel_smc = 1;
    turn_ref(r, delta, EN_K1);
    accel_smc = 0;
    engine_bass_edit_hold(0);
    smc.knob_t = ui.enc_t[EN_K1];
    smc.knob_run = ui.enc_run[EN_K1];
    ui.enc_t[EN_K1] = saved_t;
    ui.enc_run[EN_K1] = saved_run;
    ui.act_t = plat_ms();
    smc_show(n, 1, r);
}

static void smc_view(int view, int page)
{
    smc_peek_cancel();                /* intentional nav: no restore */
    if (view < 0 || view >= NVIEWS) return;
    if (view == V_GEN && !part_is_303(smc.part)) view = V_PART;
    smc.view = (uint8_t)view;
    if (page >= 0) {
        smc_page_set(page);
        return;
    }
    smc_rearm(0);
}

/* Deliberate bank presses recapture destinations inside the locked SMC
 * context, never from the keyboard's live page. */
static void smc_capture_bank(void)
{
    smc_context_t context = smc_context();
    smc.lock_kit = (uint8_t)(smc_drum_mix_context(&context) + 1);
    engine_bass_edit_hold(1);
    for (int i = 0; i < 2; i++) smc.lock_bass_bank[i] = (uint8_t)engine_bass_bank(i);
    for (int i = 0; i < 8; i++) {
        smc.lock_fader[i] = smc_target_context(&context, i);
        smc.lock_knob[i] = smc_knob_target_context(&context, i);
    }
    engine_bass_edit_hold(0);
    smc.lock_song_revision = song_structure_revision;
    smc.lock_song_len = song()->len;
    smc.picked = 0; /* bank changes must reacquire the captured faders */
}

/* Use the proven mixer-UX encoder banks without modifying the keyboard page. */
static void smc_knob_bank(int delta)
{
    int kit = smc_drum_mix();
    int view = smc.locked ? smc.lock_view : smc.view;
    int pages = smc_page_count();
    int count = kit >= 0 ? 3 : (view == V_HOME || (view == V_MIX && smc_page_now() == 0)) ?
        4 : (pages + 1) / 2;
    if (count < 1) count = 1;
    smc.knob_bank = (uint8_t)((smc.knob_bank + count + delta) % count);
    if (smc.locked) smc_capture_bank(); /* rebind inside the captured context */
    smc_rearm(1);
}

static void smc_toggle_fx(int which)
{
    int param = which == 0 ? FX_RV_LEVEL : which == 1 ? FX_DL_LEVEL : FX_VOLUME;
    pref_t r = PR(R_ENG, T_FX, 0, param);
    int v = pref_get(r);
    if (v) {
        smc.fx_restore[which] = (uint8_t)v;
        pref_set(r, 0);
    } else
        pref_set(r, smc.fx_restore[which] ? smc.fx_restore[which] : 100);
}

static void smc_record_toggle(void)
{
    record_finish();                  /* queued external notes must not cross a REC boundary */
    bass_step_cancel();                /* panel REC does this before key-up changes from step to note */
    ui.rec = !ui.rec;
    /* SMC may toggle after input() has already published this frame's mask. */
    seq.rec_ext_mask = ui.rec && !project_busy && ui.overlay != O_ASK ? (uint8_t)((1u << NBASS) - 1u) : 0;
    if (ui.rec && part_is_303(smc.part))
        ui.wpos[(smc.part-PART_303A)] = 0;
    smc.rec_part = smc.part;
    say(ui.rec ? "RECORD ON" : "RECORD OFF", part_name(smc.part));
}

static void smc_select_part(int part)
{
    if (part_position(part) >= TZR_NPOS) return;   /* LOOP.Y Flow 1.0.9: BREAK is not shown (1.0.10: the basses) */
    smc.part = smc.mixsel = (uint8_t)part;
    if (smc.view == V_GEN && !part_is_303(part)) smc.view = V_PART;
    smc_rearm(0);
}

static void smc_select_drum(int kit, int track)
{
    smc.sel[kit] = (uint8_t)track;
    smc_select_part(kit);
}

static int smc_bank(uint8_t note)
{
    if ((note == 0x2E || note == 0x2F) && ui.overlay == O_NONE &&
        !smk_clip_mode_on() && smc_drum_mix() >= 0) {
        int kit = smc_drum_mix();
        smc.sel[kit] = note == 0x2E ? 0 : 8;
        if (smc.locked && smc.lock_kit == kit + 1) {
            smc.lock_bank = (uint8_t)(smc.sel[kit] / 8u * 8u);
            smc_capture_bank();        /* drum bank: the locked kit's 1-8 / 9-16 strips */
        }
        smc_select_part(kit); /* begin after capture, with the new context identity */
        return 1;
    }
    return 0;
}

static int smc_lock_blocks(uint8_t note)
{
    /* Pause captures fader/knob destinations. Buttons keep their normal
     * navigation, recording and performance actions while targets stay bound. */
    (void)note;
    return 0;
}

static void smc_fx_publish(void)
{
    if (!smc.fx_ready) {
        smcfx_strip_init(&smc.fx_strip);
        for (int i = 0; i < SMCFX_N; i++)
            smc.fx_effect[i] = smcfx_strip_get(&smc.fx_strip, 0, i, SMCFX_SELECT);
        smc.fx_page = 0;
        smc.fx_ready = 1;
    }
    /* Engine has one active effect per bus. The latest physical button
     * on each bus wins; peer zero still wins a cross-peer conflict. */
    uint8_t down = 0, effects[SMCFX_N];
    for (int bus = 0; bus < SMCFX_N; bus++) {
        effects[bus] = SMCFX_PAGE[0][bus];
        for (unsigned peer = 0; peer < SMC_PEERS; peer++)
            if (smc_states[peer].fx_down & (1u << bus)) {
                uint8_t fx = smcfx_strip_live_fx(&smc_states[peer].fx_strip, bus);
                down |= (uint8_t)(1u << bus);
                effects[bus] = fx == SMCFX_EMPTY ?
                    smc_states[peer].fx_effect[bus] : fx;
                break;
            }
    }
    engine_smc_busfx(down, effects);
}

static void smc_fx_load_page(int page)
{
    int announce = smc.fx_ready;
    if (!smc.fx_ready) smcfx_strip_init(&smc.fx_strip);
    if (page < 0) page = SMCFX_NPAGE - 1;
    if (page >= SMCFX_NPAGE) page = 0;
    smc.fx_page = (uint8_t)page;
    for (int i = 0; i < SMCFX_N; i++) {
        uint8_t assigned = smcfx_strip_get(&smc.fx_strip, page, i, SMCFX_SELECT);
        smc.fx_effect[i] = assigned == SMCFX_EMPTY ? SMCFX_PAGE[page][i] : assigned;
    }
    smc.fx_ready = 1;
    smc_fx_publish();
    if (announce) say(SMCFX_PAGE_NAME[page], "FX PAGE");
}

/* Translate physical strips only; effect IDs and held bus ownership stay stable. */
static int smc_fx_bus(uint8_t note)
{
    /* REC 0..7, SOLO 8..15, MUTE 16..23, SELECT 24..31.
     * part_at() is the authoritative physical-to-engine bus map. */
    int strip = note < 32u ? (note & 7u) : -1;
    return strip >= 0 && strip < NPARTS ? part_at(strip) : strip;
}

/* Some physical FX-row buttons doubled as navigation keys before #41.
 * A short tap still performs that navigation, but the FX runs while held. */
static int smc_fx_nav_index(uint8_t note)
{
    switch (note) {
    case 5: return 0;  /* main parts MIX shortcut */
    case 6: return 1;  /* HOME/Back outside the held-FX arrow chord */
    case 7: return 2;  /* HOME/SONG */
    case 13: return 3; /* MIX */
    case 14: return 4; /* GLOB */
    case 15: return 5; /* PART/SEQ */
    default: return -1;
    }
}

static int smc_fx_bus_now(uint8_t note)
{
    if (smc.view != V_FX || ui.overlay != O_NONE || smk_clip_mode_on() || smc_drum_mix() >= 0)
        return -1;
    return smc_fx_bus(note);
}

static int smc_home_held(void)
{
    return smc.home_down || ((plat_buttons() >> B_HOME) & 1);
}

static void smc_fx_reset_cuts(void)
{
    int p;
    for (p = 0; p < NPARTS; p++) {
        uint8_t stored = proj.sound.v[T_MIX][NPARTS][p];
        pref_set(PR(R_ENG, T_MIX, p, MX_CUT), stored ? (int)stored - 1 : 127);
    }
    say("CUTOFF RESET", 0);
}

static void smc_fx_save_preset(void)
{
    int p;
    for (p = 0; p < NPARTS; p++)
        proj.sound.v[T_MIX][NPARTS][p] = (uint8_t)(pref_get(PR(R_ENG, T_MIX, p, MX_CUT)) + 1);
    mark_dirty();
    say("CUTOFF SAVED", 0);
}

static void smc_fx_show(uint8_t note)
{
    smc_ui.action = note;
    smc_ui_begin(note & 7, 3);
}

static void smc_fx_main_nav(int which)
{
    if (which < 0 || which > 2)
        return;
    smc_view(SMC_VIEW[3][which], SMC_PAGE[3][which]);
}

static void smc_fx_main_tick(void)
{
    int changed = 0;
    if (smc_fx_bus_now(24u) < 0) {
        smc_fx_clear();
        return;
    }
    for (int i = 0; i < 3; i++) {
        uint8_t note = (uint8_t)SMCFX_NOTE[SMCFX_RVB + i];
        uint8_t sel = (uint8_t)(1u << (note - 24u));
        uint8_t bit = (uint8_t)(1u << (SMCFX_RVB + i));
        if (!(smc.fx_owned & bit)) continue;
        if (!(smc.select_down & sel)) {
            changed |= !!(smc.fx_down & bit);
            smcfx_strip_release(&smc.fx_strip, note);
            smc.fx_owned &= (uint8_t)~bit;
            smc.fx_main_wait &= (uint8_t)~(1u << i);
            smc.fx_lp_hold &= (uint8_t)~bit;
        }
        if (smcfx_strip_live_fx(&smc.fx_strip, SMCFX_RVB + i) == SMCFX_EMPTY)
            smc.fx_down &= (uint8_t)~bit;
        else
            smc.fx_down |= bit;
    }
    if (smc.fx_down || changed) smc_fx_publish();
}

/* Remap exactly the owned physical cell, even if the visible page changed. */
static void smc_fx_step_note(uint8_t note, int d)
{
    if (note >= 32u || !d || smc.fx_strip.key_bus[note] >= SMCFX_N) return;
    int bus = smc.fx_strip.key_bus[note], button = smcfx_button(note);
    int page = smcfx_strip_key_page(&smc.fx_strip, note);
    uint8_t next = smcfx_step(bus, smcfx_strip_get(&smc.fx_strip, page, bus, button), d);
    smc.fx_strip.map[page][bus][button] = next;
    if (button == SMCFX_SELECT && page == smc.fx_page) smc.fx_effect[bus] = next;
    smcfx_strip_release(&smc.fx_strip, note);
    smcfx_strip_press(&smc.fx_strip, note, bus, page);
    smc.fx_down |= (uint8_t)(1u << bus);
    smc_fx_publish();
    smc_fx_show(note);
}

/* -1 none, -2 ambiguous. MMC toggles have no physical hold and cannot remap. */
static int smc_fx_held_note(void)
{
    if (!smc.fx_ready || smc_fx_bus_now(0) < 0 || ui.help ||
        ui_project_busy() || perf_testing()) return -1;
    int held = -1;
    for (int note = 0; note < 32; note++)
        if ((smc.held[note >> 3] & (1u << (note & 7))) &&
            smc.fx_strip.key_bus[note] < SMCFX_N) {
            if (held >= 0) return -2;
            held = note;
        }
    return held;
}

/* One global physical target; several holds consume either arrow route.
 * A controller never edits a different peer's sole held key. */
static int smc_fx_arrow_owner(int d, int keyboard)
{
    uint8_t saved = smc_slot, owner = 0;
    int count = 0, target = -1;
    for (smc_slot = 0; smc_slot < SMC_PEERS; smc_slot++) {
        int note = smc_fx_held_note();
        if (note == -1) continue;
        owner = smc_slot;
        target = note;
        count += note == -2 ? 2 : 1;
    }
    if (!count || (count == 1 && !keyboard && owner != saved)) {
        smc_slot = saved;
        return 0;
    }
    if (d) {
        for (smc_slot = 0; smc_slot < SMC_PEERS; smc_slot++)
            if (smc_fx_held_note() != -1) {
                smc.fx_nav_armed = smc.fx_main_wait = 0;
                smc.fx_home_used = 1;
            }
        if (count == 1) {
            smc_slot = owner;
            smc_fx_step_note((uint8_t)target, d);
        }
    }
    smc_slot = saved;
    return 1;
}

static int smc_fx_arrow(int d) { return smc_fx_arrow_owner(d, 0); }
static int smc_fx_keyboard_arrow(int d) { return smc_fx_arrow_owner(d, 1); }

/* main_fm1.c includes smk_arrows.h after this unity unit. Standalone arrow
 * policy tests omit this optional hook and keep the pure route/repeat logic. */
#define ARW_HELD_FX_STEP(d) smc_fx_keyboard_arrow(d)

/* 1 = this note was an FX gesture (do not also run its old action). */
static int smc_fx_try(uint8_t note, int mmc)
{
    int bus, button;
    if (smc_fx_tap_nav_once) return 0;
    smc_fx_publish();
    if ((note == 0x62 || note == 0x63) && smc_fx_arrow(note == 0x63 ? 1 : -1))
        return 1;
    if (smc_home_held() && ui.overlay == O_NONE && !smk_clip_mode_on() &&
        note >= 0x60 && note <= 0x63) {
        if (note >= 0x62)
            smc_fx_load_page((int)smc.fx_page + ((note & 1) ? 1 : -1));
        else if (note == 0x60)
            smc_fx_save_preset();
        else
            smc_fx_reset_cuts();
        return 1;
    }
    bus = smc_fx_bus_now(note);
    if (bus < 0) return 0;
    if (note == SMC_FILL_NOTE && !mmc) {
        /* M6 drum fill (#815 item 6, owner 2026-11-12): BRK REC is momentary fill,
         * from the 909's next bar until release. It replaces this one FX throw. */
        seq.fill_req = 1;
        smc_fx_show(note);
        return 1;
    }
    button = smcfx_button(note);
    uint8_t bit = (uint8_t)(1u << bus);
    if (button == SMCFX_SELECT && !mmc) smc.fx_owned |= bit;
    if (button == SMCFX_SELECT && smcfx_is_main(bus) && !mmc) {
        /* FX starts now; 180 ms only distinguishes the old navigation tap. */
        int which = bus - SMCFX_RVB;
        smc.fx_main_t0[which] = plat_ms();
        smc.fx_main_wait |= (uint8_t)(1u << which);
        smc.fx_lp_hold |= bit;
    }
    if (mmc && smc.fx_strip.key_bus[note] < SMCFX_N)
        smcfx_strip_release(&smc.fx_strip, note);
    else
        smcfx_strip_press(&smc.fx_strip, note, bus, smc.fx_page);
    uint8_t active = smcfx_strip_live_fx(&smc.fx_strip, bus);
    if (active == SMCFX_EMPTY) smc.fx_down &= (uint8_t)~bit;
    else smc.fx_down |= bit;
    if (button == SMCFX_SELECT) {
        if (smc.fx_down & bit) smc.fx_lp_hold |= bit;
        else smc.fx_lp_hold &= (uint8_t)~bit;
    }
    smc_fx_publish();
    if (active != SMCFX_EMPTY) say(SMCFX_LONG[active], bus < NPARTS ? part_name(bus) : SMCFX_BUS_NAME[bus]);
    smc_fx_show(note); /* Empty buttons also need a visible held mapping target. */
    return 1;
}

static void smc_fx_release_note(uint8_t note)
{
    if (note == SMC_FILL_NOTE && seq.fill_req) {
        seq.fill_req = 0;              /* the fill stops; the next step plays the pattern */
        return;
    }
    int original = note < 32u ? smc.fx_strip.key_bus[note] : SMCFX_EMPTY;
    int bus = original < SMCFX_N ? original : smc_fx_bus(note);
    int button = smcfx_button(note);
    if (bus < 0) return;
    uint8_t bit = (uint8_t)(1u << bus);
    if (button == SMCFX_SELECT && smcfx_is_main(bus)) {
        if (!(smc.fx_owned & bit)) return;
        uint8_t tap = smc.fx_main_wait & (uint8_t)(1u << (bus - SMCFX_RVB));
        uint32_t dt = plat_ms() - smc.fx_main_t0[bus - SMCFX_RVB];
        smc.fx_owned &= (uint8_t)~bit;
        smc.fx_main_wait &= (uint8_t)~(1u << (bus - SMCFX_RVB));
        smc.fx_lp_hold &= (uint8_t)~bit;
        smcfx_strip_release(&smc.fx_strip, note);
        if (smcfx_strip_live_fx(&smc.fx_strip, bus) == SMCFX_EMPTY)
            smc.fx_down &= (uint8_t)~bit;
        else smc.fx_down |= bit;
        smc_fx_publish();
        if (tap && smc_fx_bus_now(note) >= 0 && !smc_home_held() && dt < SMC_FX_HOLD_MS)
            smc_fx_main_nav(bus - SMCFX_RVB);
        return;
    }
    if (button == SMCFX_SELECT) {
        if (!(smc.fx_owned & bit)) return;
        smc.fx_owned &= (uint8_t)~bit;
        smc.fx_lp_hold &= (uint8_t)~bit;
    }
    if (smcfx_strip_release(&smc.fx_strip, note) < 0) return;
    if (smcfx_strip_live_fx(&smc.fx_strip, bus) == SMCFX_EMPTY)
        smc.fx_down &= (uint8_t)~bit;
    else smc.fx_down |= bit;
    smc_fx_publish();
}

static void smc_fx_clear(void)
{
    seq.fill_req = 0;                  /* leaving the FX page also ends a held fill */
    if (!smc.fx_ready) return;
    int owned = 0;
    for (int note = 0; note < 32; note++) owned |= smc.fx_strip.key_bus[note] < SMCFX_N;
    if (!owned && !smc.fx_down && !smc.fx_main_wait && !smc.fx_owned && !smc.fx_lp_hold)
        return;
    smc.fx_owned = 0;
    smc.fx_down = 0;
    smc.fx_lp_hold = 0;
    smc.fx_main_wait = 0;
    smcfx_strip_clear_holds(&smc.fx_strip);
    smc.fx_nav_armed = smc.fx_home_used = 0;
    smc_fx_publish();
}

/* All four drum SEQ/MIX rows follow the visible fader/knob bank. Outside those
 * pages the strips retain their whole-part, FX and navigation functions. */
__attribute__((noinline))
static void smc_button_apply(uint8_t note, int mmc)
{
    int row, strip;
    if (ui.help && note == 6) {
        ui.help = 0;
        return;
    }
    if (ui.overlay == O_ASK) {
        if (note == 0x5E) {
            if (play_answer_question(smc_home_held())) return;
        } else {
            if (note == 5 || note == 6)
                button_tap(note == 5 ? B_SEL : B_HOME);
            return;
        }
    }
    /* Button navigation stays live while Pause holds fader/knob targets. */
    if (smc_lock_blocks(note)) {
        ui_say("SMC TARGETS LOCKED", 0);
        return;
    }
    if (smc_clip_stage_key(note)) {
        smk_ck_smc_nav(note == 15u ? 0x60u : 0x61u);
        return;                         /* #688/#788: separate clip stage and knob banks */
    }
    if (ui.overlay == O_NONE && !smk_clip_mode_on() && !smc_home_held() &&
        (note == 0x60u || note == 0x61u)) {
        smc_knob_bank(note == 0x60u ? -1 : 1);
        return;
    }
    if (smc_fx_try(note, mmc))
        return;
    if (!mmc && note >= 8u && note < 16u && smc.solo_target[note - 8u])
        return;                        /* a held Solo's repeat cannot turn into a navigation shortcut */
    if (note < 32u) {
        int kit = smc_drum_mix();
        if (kit >= 0) {
            int track = smc_drum_track(kit, note & 7);
            if (track < 0) return;      /* bank 2's empty positions never become navigation shortcuts */
            switch (note >> 3) {
            case 0:
                smc_select_drum(kit, track);
                smc_record_toggle();
                break;
            case 1:
                smc_solo_press(note & 7, NPARTS + 1 + kit * NDRUM + track, mmc);
                say(smc.drum_solo[kit] & (1u << track) ? "SOLO" : "UNSOLO",
                    engine_voice_name(kit ? T_808 : T_909, track));
                break;
            case 2:
                mute_track(kit, track);
                break;
            default:
                /* A different sound still selects it. Press its SELECT again
                 * on a drum mixer to return to the main parts mixer. */
                if (smc.view == V_MIX && smc.part == kit && smc.sel[kit] == track)
                    smc_view(V_MIX, 0);
                else smc_select_drum(kit, track);
                break;
            }
            return;
        }
    }
    int nav_key = smc_nav_key(note);
    if (nav_key >= 0) {
        /* Note 5 is the main-parts MIX shortcut; note 6 owns HOME/SONG. */
        if (nav_key == B_SEL) {
            smc_view(V_MIX, 0);
            return;
        }
        smc_view(nav_key==B_GLO?(smc.view==V_GLO?V_HOME:V_GLO):
                 nav_key==B_HOME && smc.view==V_HOME?V_SONG:V_HOME,-1);
        return;
    }
    if ((note == 0x30 || note == 0x31 ||
         ((note == 0x2E || note == 0x2F) && smc.view == V_PART && (smc.part<NKIT))) &&
        ui.overlay == O_NONE && !smk_clip_mode_on()) {
        int kit = smc_drum_mix();
        if (kit < 0 && smc.view == V_PART && (smc.part<NKIT)) kit = smc.part;
        if (kit >= 0) {
            int track = smc.sel[kit] + ((note & 1) ? 1 : -1);
            if (track >= 0 && track < NDRUM) smc_select_drum(kit, track);
            return;
        }
    }
    if (note < 32u) {
        row = note >> 3;
        strip = note & 7;
        if (strip < NPARTS) {
            int part = part_at(strip);
            if (row == 0) {             /* REC */
                smc_select_part(part);
                smc_record_toggle();
            } else if (row == 1) {      /* SOLO */
                smc_solo_press(strip, part + 1, mmc);
                say((smc.solo & (1u << part)) ? "SOLO" : "UNSOLO", part_name(part));
            } else if (row == 2)       /* MUTE */
                mute_part(part);
            else {                     /* SELECT */
                if (smc_home_held() && !smc.locked && ui.overlay == O_NONE && !ui.help &&
                    !smk_clip_mode_on() && !project_busy) {
                    ask_sound_reset(part);
                    return;
                }
                int repeat_drum = part < NKIT && smc.part == part && ui.overlay == O_NONE;
                smc_select_part(part);
                smc_view(repeat_drum ? V_MIX : V_PART, repeat_drum ? part + 1 : -1);
            }
        } else {
            int which = strip - NPARTS;
            if (row == 2)
                smc_toggle_fx(which);
            else if (strip == 7 && row == 0)
                smc_view(smc.view == V_HOME ? V_SONG : V_HOME, -1);
            else if (strip == 7 && row == 1)
                smc_view(smc.view == V_PART ? V_SEQ : smc.view == V_SEQ && part_is_303(smc.part) ? V_GEN : V_PART, -1);
            else if (strip == 7 && row == 3) {
                /* #688's MIX cycle, using #789's independent browsing context.
                 * PAGE keys may recapture; this mode action keeps lock targets. */
                smc_context_t context = {V_MIX, smc.part,
                    smc.mixer_page[V_MIX][0], smc.mixsel, {0}};
                memcpy(context.sel, smc.sel, sizeof context.sel);
                smc_query(&context, -1);
                int count = smc_page_cache.count;
                smc.mixer_page[V_MIX][0] = smc.view == V_MIX && count ?
                    (uint8_t)((context.page + 1u) % count) : 0;
                smc_view(V_MIX, -1);
            }
            else
                smc_view(SMC_VIEW[row][which], SMC_PAGE[row][which]);
        }
        return;
    }
    if (smc_bank(note)) return;
    switch (note) {
    case 0x2E: case 0x30:             /* bank / channel left: part */
        if (part_position(smc.part) > 0) smc_select_part(part_neighbor(smc.part, -1));
        break;
    case 0x2F: case 0x31:
        if (part_position(smc.part) + 1 < NPARTS) smc_select_part(part_neighbor(smc.part, 1));
        break;
    case 0x5B: case 0x5C: {            /* rewind / forward: pattern */
        int part = smc.locked ? smc.lock_part : smc.part;
        int next = smc_pattern_delta(seq.ppat[part], seq_cue_of(&seq, part),
                                     note == 0x5B ? -1 : 1, NPAT);
        if (next == -1) seq.pcue[part] = 0xFFu; /* cancel instead of retriggering the playing pattern */
        else if (next >= 0) seq_cue_part(&seq, part, next);
        char number[12];
        int cue = seq_cue_of(&seq, part);
        if (cue >= 0) put_i(number, cue + 1);
        else put_s(number, "--");
        ui_say("NEXT: PAT ", number);
        ui.msg_until = plat_ms() + 1000u;
        break;
    }
    case 0x5D: seq_stop(&seq); break;
    case 0x5E:
        /* Match the keyboard's PLAY toggle, including a queued start before
         * the audio loop sees it. STOP retains its separate existing role. */
        if ((seq.playing || seq.req_start || seq.req_cont) && !seq.req_stop)
            seq_stop(&seq);
        else {
            seq.song_start = smc.song_sel < song()->len ? smc.song_sel : 0;
            seq_start(&seq);
        }
        break;
    case 0x5F:
        smc_record_toggle();
        break;
    case 0x60: case 0x61: case 0x62: case 0x63: {
        int d = (note & 1) ? 1 : -1;
        if(note<0x62)smc_knob_bank(d);
        else {
            smc_page_set(smc_page_now()+d);
            if (smc.locked) smc_peek_locked_page();
        }
        break;
    }
    default: break;
    }
}

#define SMC_PANIC_HOOKS 1
/* Physical holds belong to one controller; two peers cannot form a chord. */
typedef struct {
    x0x_panic_chord_t chord;
    uint8_t held;
    int8_t mode_seen;
    uint8_t pending;              /* single BANK action waits for its physical release */
} smc_panic_peer_t;
static smc_panic_peer_t smc_panic_peers[SMC_PEERS] = {
    {{0, 0}, 0, -1}
#if BLEC_TWO_PEER
    , {{0, 0}, 0, -1}
#endif
};
#define smc_panic (smc_panic_peers[smc_slot].chord)
#define smc_panic_held (smc_panic_peers[smc_slot].held)
#define smc_panic_mode_seen (smc_panic_peers[smc_slot].mode_seen)
#define smc_panic_pending (smc_panic_peers[smc_slot].pending)
#define SMC_PANIC_BANK_TAP 4u

static int smc_panic_mode_now(void)
{
    int user = (proj.set.bt & PROJ_BT_SMC_USER) != 0;
    return user ? X0X_PANIC_SMC_USER : X0X_PANIC_SMC_DAW;
}

static void smc_panic_reset(void)
{
    smc_panic_held = smc_panic_pending = 0;
    smc_panic.active = 0;
    smc_panic.inhibited = 0;
    smc_panic_mode_seen = -1;
}

static void smc_panic_sync_mode(void)
{
    int mode = smc_panic_mode_now();
    if (mode == smc_panic_mode_seen)
        return;
    smc_panic_mode_seen = mode;
    smc_panic_pending = 0;
    (void)x0x_panic_chord_update(&smc_panic, smc_panic_held, mode);
}

/* Bank L is 0x2E and bank R is 0x2F. Channel arrows are not part of the chord.
 * Returns 1 when the press must not run its normal action. */
static int smc_panic_bank(uint8_t note, int down, int mmc)
{
    unsigned bit = note == 0x2Eu ? X0X_PANIC_FIRST : note == 0x2Fu ? X0X_PANIC_SECOND : 0u;
    unsigned result, was_held, tap;
    int mode;
    if (!bit) return 0;
    if (mmc) {
        smc_panic_pending = 0;
        mode = smc_panic_mode_now();
        (void)x0x_panic_chord_update(&smc_panic, smc_panic_held | bit, X0X_PANIC_SMC_MMC);
        (void)x0x_panic_chord_update(&smc_panic, smc_panic_held, mode);
        smc_panic_mode_seen = mode;
        return 0;
    }
    was_held = smc_panic_held & bit;
    tap = !down && was_held && (smc_panic_pending & bit) &&
        !smc_panic.active && !smc_panic.inhibited;
    if (down) smc_panic_held |= bit;
    else { smc_panic_held &= ~bit; smc_panic_pending &= (uint8_t)~bit; }
    /* PANIC_DAW_ONLY: first-member navigation must not escape before a chord. */
    mode = smc_panic_mode_now();
    if (mode != smc_panic_mode_seen) { smc_panic_pending = 0; tap = 0; }
    smc_panic_mode_seen = mode;
    result = x0x_panic_chord_update(&smc_panic, smc_panic_held, mode);
    if (result & X0X_PANIC_FIRE) engine_request_notes_off();
    if (result & X0X_PANIC_CONSUME) smc_panic_pending = 0;
    if (mode != X0X_PANIC_SMC_DAW) return 0;
    if (down) {
        if (!was_held && !smc_panic.active && !smc_panic.inhibited && ui.overlay != O_ASK)
            smc_panic_pending |= (uint8_t)bit;
        return 1;
    }
    return tap ? SMC_PANIC_BANK_TAP : (result & X0X_PANIC_CONSUME) != 0;
}

static void smc_button(uint8_t note, int mmc)
{
#ifdef SMC_PANIC_HOOKS
    if ((note == 0x2Eu || note == 0x2Fu) && smc_panic_bank(note, 1, mmc))
        return;
#endif
    /* A second NoteOn without its NoteOff is a repeat, not another toggle.
     * Each peer retains its own physical key owner across UI navigation. */
    if (!mmc && !smc_hold_press(smc.held, note)) return;
    if (!mmc && note == 0x5Du) {
        smc_lock_button(1);
        return;                         /* no transport action card for target lock */
    }
    if (!mmc && note == 6) {
        smc.home_down = 1;
        smc.fx_home_used = 0;
    } else if (!mmc && smc.home_down) {
        smc.fx_home_used = 1; /* suppress HOME tap after a HOME+button chord */
    }
    if (!mmc) {
        int nav = smc_fx_nav_index(note);
        if (nav >= 0) {
            uint8_t bit = (uint8_t)(1u << nav);
            smc.fx_nav_armed &= (uint8_t)~bit;
            if (smc_fx_bus_now(note) >= 0) {
                smc.fx_nav_t0[nav] = plat_ms();
                smc.fx_nav_armed |= bit;
            }
        }
    }
    if (!mmc && note >= 24u && note < 32u) {
        uint8_t bit = (uint8_t)(1u << (note - 24u));
        if (smc.select_down & bit) return;
        smc.select_down |= bit;
    }
    if (!mmc && note == 0x5Eu) {
        if (smc.play_down) return;
        smc.play_down = 1;
    }
    char saved[sizeof ui.msg];
    uint32_t until = ui.msg_until;
    int kit = smc_drum_mix();
    int action = !smc_clip_stage_key(note) && !smc_lock_blocks(note) && smc_fx_bus_now(note) < 0 &&
        (note == 0x5Fu ||
        (note < 24u && (kit >= 0 ? smc_drum_track(kit, note & 7u) >= 0 :
            (((note & 7u) < NPARTS && note != 14u) || note >= 16u))));
    memcpy(saved, ui.msg, sizeof saved);
    int fx_arrow = (note == 0x62 || note == 0x63) && smc_fx_arrow(0);
    if (!fx_arrow) {                   /* Ambiguous FX edits also keep the held screen. */
        if (smc.locked && (note == 0x62 || note == 0x63) &&
            ui.overlay == O_NONE && !smk_clip_mode_on() && !smc_home_held())
            smc_ui_off();               /* hide the previous routing epoch */
        else if (note != 0x5B && note != 0x5C)
            smc_ui_cancel();           /* other navigation owns its new screen */
    }
    smc_button_apply(note, mmc);
    if (smc_fx_bus_now(24u) < 0) smc_fx_clear(); /* queued SMC navigation also cancels holds */
    if (action) {
        memcpy(ui.msg, saved, sizeof saved);  /* Help keeps its card and the preexisting notice too. */
        ui.msg_until = until;
        smc_ui.action = note;
        smc_ui_begin(note < 32u ? note & 7u : 0, 3);
    }
}

static void smc_release(uint8_t note)
{
#ifdef SMC_PANIC_HOOKS
    if ((note == 0x2Eu || note == 0x2Fu) &&
        (smc_panic_bank(note, 0, 0) & SMC_PANIC_BANK_TAP)) {
        /* No timer: an uncombined BANK tap executes once on its real release.
         * Blocked releases use smc_panic_bank directly and never reach this action. */
        if (smc.home_down) smc.fx_home_used = 1;
        smc_ui_cancel();
        smc_button_apply(note, 0);
        if (smc_fx_bus_now(24u) < 0) smc_fx_clear();
    }
#endif
    int was_held = smc_hold_release(smc.held, note);
    int nav = smc_fx_nav_index(note), nav_tap = 0;
    if (nav >= 0) {
        uint8_t bit = (uint8_t)(1u << nav);
        nav_tap = was_held && (smc.fx_nav_armed & bit) &&
            (uint32_t)(plat_ms() - smc.fx_nav_t0[nav]) < SMC_FX_HOLD_MS &&
            smc_fx_bus_now(note) >= 0 && (note != 6u || !smc.fx_home_used);
        smc.fx_nav_armed &= (uint8_t)~bit;
    }
    if (was_held && smc_ui.on && smc_ui.peer == smc_slot &&
        !smc_hold_any(smc.held))
        smc_ui.until = plat_ms() + SMC_UI_MS;
    if (note == 0x5Du) smc_lock_button(0);
    if (note == 6) smc.home_down = 0;
    if (note == 0x5Eu) smc.play_down = 0;
    smc_fx_release_note(note);
    if (nav_tap) {
        smc_fx_tap_nav_once = 1;
        smc_button_apply(note, 0); /* replay existing navigation handler only */
        smc_fx_tap_nav_once = 0;
    }
    if (smc_fx_bus_now(24u) < 0) smc_fx_clear(); /* a main tap may have navigated out of FX */
    if (was_held && note < 32u && smc_ui.on && smc_ui.peer == smc_slot &&
        smc_ui.kind == 3 && smc_ui.action == note) {
        int remaining = smc_fx_header_note();
        if (remaining >= 0) smc_fx_show((uint8_t)remaining);
    }
    if (note >= 24u && note < 32u)
        smc.select_down &= (uint8_t)~(1u << (note - 24u));
    if (note >= 8u && note < 16u && smc.solo_target[note - 8u]) {
        smc.solo_target[note - 8u] = 0; /* release the original target, even after navigation */
        smc_solo_publish();
    }
}

/* Stock User preset commands 1..32 run M/S/R/SELECT in strip order. */
static void smc_guarded_button(uint8_t note, int mmc, int allow)
{
    if (allow && !perf_testing())
        smc_button(note, mmc);
    else if (perf_testing() && (note == 6u || note == 0x5Du || note == 0x5Eu))
        perf_test_abort();            /* STOP, PLAY and back cancel the performance test */
}

static uint8_t smc_message(const uint8_t *m, uint8_t len, int allow)
{
    uint8_t type, ch, a, b, user = !!(proj.set.bt & PROJ_BT_SMC_USER);
    if (len == 6 && user && m[0] == 0xF0 && m[1] == 0x7F && m[2] == 0x7F &&
        m[3] == 0x06 && m[5] == 0xF7) {
        a = smc_mmc_note(m[4]);
        if (a == 0xFFu) return 4;
        smc_guarded_button(a, 1, allow);
        return !allow || perf_testing() ? 1 : 0;
    }
    if (len != 3u)
        return 4;
    /* Never alias malformed BLE MIDI data bytes into SMC notes/CCs. */
    if ((m[1] | m[2]) & 0x80u)
        return 4;
    type = m[0] & 0xF0u;
    ch = m[0] & 0x0Fu;
    a = m[1] & 0x7Fu;
    b = m[2] & 0x7Fu;
    if (user && ch != 0u && ch != 15u) return 4;
    if (!allow || perf_testing()) {
#ifdef SMC_PANIC_HOOKS
        /* Releases retire physical panic ownership even while actions are blocked. */
        if ((!ch || user) && (a == 0x2Eu || a == 0x2Fu) &&
            (type == 0x80u || (type == 0x90u && !b)))
            (void)smc_panic_bank(a, 0, 0);
#endif
        if (type == 0x90u && b && (!ch || user))
            smc_guarded_button(a, 0, 0);
        return 1;                     /* restoration still owns every other queued input */
    }
    if (type == 0xE0u && !user && ch < 8u)
        smc_fader(ch, (uint8_t)(((uint16_t)b << 7 | a) >> 7));
    else if (type == 0xB0u && a >= 16u && a < 24u && (user || ch == 0u)) {
        int delta = smc_relative(b);
        if (delta) smc_knob(a - 16u, delta);
    } else if (type == 0xB0u && user && a >= 40u && a < 48u)
        smc_fader(a - 40u, b);
    else if ((type == 0x90u || type == 0x80u) && (!ch || user)) {
        if (type == 0x90u && b) smc_button(a, 0);
        else smc_release(a);
    } else return 4; /* message is outside the selected preset's input format */
    return 0;
}

/* A full ring can refill while smc_poll drains it. Apply an overflowed STOP
 * at its original FIFO boundary, not merely at this poll's 16-item limit:
 * otherwise a preceding PLAY can execute on the next poll after STOP. */
static void smc_mmc_drain_stop(int src, int allow)
{
    while (smc_mmc_stop_r[src] != smc_mmc_stop_w[src]) {
        uint8_t r = smc_mmc_stop_r[src];
        __asm__ volatile("" ::: "memory");
        uint8_t cutoff = smc_mmc_stop_q[src][r & (SMC_STOP_Q - 1u)];
        if (smc_mmc_r[src] != cutoff) break;
        __asm__ volatile("" ::: "memory");
        smc_mmc_stop_r[src] = (uint8_t)(r + 1u);
        if (proj.set.bt & PROJ_BT_SMC_USER)
            smc_guarded_button(0x5Du, 1, allow);
    }
}

/* Apply held samples once the ring has passed the point where each strip
 * overflowed. qr is the consumer's ring read index. */
static void smc_spill_apply(smc_spill_t *s, uint8_t qr, int allow)
{
    for (int n = 0; n < 8; n++) {
        uint8_t pub = s->fader_pub[n];
        if (pub != s->fader_ack[n] && (uint8_t)(qr - s->fader_cut[n]) < 0x80u) {
            uint8_t m[3];
            __asm__ volatile("" ::: "memory");
            m[0] = s->fader[n][0]; m[1] = s->fader[n][1]; m[2] = s->fader[n][2];
            s->fader_ack[n] = pub;   /* a newer sample during the copy reapplies next poll */
            smc_message(m, 3, allow);
        }
        pub = s->knob_pub[n];
        if (pub != s->knob_ack[n] && (uint8_t)(qr - s->knob_cut[n]) < 0x80u) {
            __asm__ volatile("" ::: "memory");
            uint16_t sum = s->knob_sum[n];
            int d = (int16_t)(uint16_t)(sum - s->knob_sum_ack[n]);
            s->knob_sum_ack[n] = sum;
            s->knob_ack[n] = pub;
            while (d) {                /* re-encode as sign-magnitude turns of at most 63 */
                int step = d > 63 ? 63 : d < -63 ? -63 : d;
                uint8_t m[3] = {s->knob_st[n], (uint8_t)(16 + n),
                                (uint8_t)(step < 0 ? 0x40 | -step : step)};
                smc_message(m, 3, allow);
                d -= step;
            }
        }
    }
}
static void smc_poll_peer(void)
{
    uint32_t seq, link, link_loss[4];
    uint8_t host_cutoff;
    do {
        seq = smc_peer_input.link_loss_seq;
        __asm__ volatile("" ::: "memory");
        link = smc_link_published;
        for (int i = 0; i < 4; i++) link_loss[i] = smc_peer_input.link_release_boundary[i];
        host_cutoff = smc_peer_input.link_host_cutoff;
        __asm__ volatile("" ::: "memory");
    } while ((seq & 1u) || seq != smc_peer_input.link_loss_seq);
    uint8_t r, count = 0;
    int allow = !perf_testing();
    smc_fx_main_tick();
    /* Snapshot producer generations before either input ring drains. An ISR
     * can enqueue a press then lose its release while another ring drains;
     * acknowledging that new loss in this poll would leave Solo latched. */
    uint32_t release_lost[4], release_seen[4];
    for (int i = 0; i < 4; i++) {
        release_lost[i] = smc_release_lost[i];
        release_seen[i] = smc_release_seen[i];
    }
    if (ui_project_busy()) {
        smc.lock_down = smc.play_down = smc.select_down = smc.home_down = 0;
        memset(smc.held, 0, sizeof smc.held);
        smc_fx_clear();
        if (smc_project_active()) smc_solo_clear();
        smc_project_drop();
        smc_ui_cancel();
        smc_panic_reset();
        return;
    }
    if (link != smc_link_seen) {
        /* Never clear the ISR's publication: it may already contain a newer
         * link edge than this snapshot. The next poll must still see it. */
        smc_link_seen = link;
        if (!smc_slot) {
            smc_peer_input.host_cutoff = host_cutoff;
            smc_peer_input.host_cutoff_pending = 1;
        }
        /* Retire only losses belonging to the old link. New-link losses
         * still need to clear the presses queued after this boundary. */
        for (int i = 0; i < 4; i++) {
            if ((uint32_t)(link_loss[i] - release_seen[i]) < 0x80000000u) {
                smc_release_seen[i] = link_loss[i];
                release_seen[i] = link_loss[i];
            }
        }
        /* Skip pre-edge central packets without losing packets queued on the
         * newly connected link. Never rewind if another action already drained. */
        uint8_t cutoff = (uint8_t)(link >> 1);
        if ((uint8_t)(cutoff - smc_qr) <= (uint8_t)(smc_qw - smc_qr))
            smc_qr = cutoff;
        smc.up = (uint8_t)(link & 1u);
        smc.fresh = smc.up;
        smc.lock_down = smc.play_down = smc.select_down = smc.home_down = 0; /* reconnect clears physical press edges */
        memset(smc.held, 0, sizeof smc.held);
        smc_fx_clear();
        smc_spill_drop(&smc_peer_input.spill); /* pre-edge samples never apply to the new link */
        smc.picked = smc.seen = smc.input_seen = 0;
        smc.knob_i = 0;
        smc.pending = 0xFFu;
        for (int i = 0; i < 128; i++) smc.known[i] = 0;
        smc_solo_clear();              /* also covers a down/up pair coalesced before this poll */
        smc_panic_reset();
        if (!smc.up) {
            smc_ui_cancel();
            ui_say("SMC LOST", 0);
        } else
            ui_say("SMC CONNECTED", 0);
    }
    uint8_t preset_user = !!(proj.set.bt & PROJ_BT_SMC_USER);
    if (smc.preset_user_seen != preset_user) {
        smc.preset_user_seen = preset_user;
        smc.picked = smc.seen = smc.input_seen = 0;
        smc.knob_i = 0;
        smc.lock_down = smc.play_down = smc.select_down = smc.home_down = 0;
        memset(smc.held, 0, sizeof smc.held);
        smc_fx_clear();
        smc_solo_clear();
        smc.pending = 0xFFu;
        memset(smc.known, 0, sizeof smc.known);
    }
    /* Confirmation parks pickup and solos. Help does not. */
    if (!allow || ui.overlay == O_ASK) {
        smc.lock_down = 0; /* a question cancels a pending hold-to-unlock */
        /* A question parks edits, not physical PLAY/HOME ownership. Retain
         * press edges so HOME+PLAY stays redo and held PLAY cannot retoggle. */
        if (!allow) {
            smc.lock_down = smc.play_down = smc.select_down = smc.home_down = 0;
            memset(smc.held, 0, sizeof smc.held);
        }
        smc_fx_clear();
        smc.picked = smc.seen = 0;
        smc.knob_i = 0;
        smc_ui_cancel();            /* keyboard modal keeps display ownership */
        if (smc_project_active()) smc_solo_clear();
    }
    smc_panic_sync_mode();
    while (smc_qr != smc_qw && count++ < SMC_Q) {
        r = smc_qr;
        __asm__ volatile("" ::: "memory");
        smc_event_t msg = smc_q[r % SMC_Q];
        __asm__ volatile("" ::: "memory");
        if (smc_link_published != link) break;
        /* The ISR may reuse a full ring's slot as soon as the read index moves.
         * Keep a private event before releasing it. Release before dispatch so
         * a project action can still discard the remaining queued input. */
        __asm__ volatile("" ::: "memory");
        smc_qr = (uint8_t)(r + 1u);   /* an action can replace the project and discard the remaining queue */
        if (!smc.up) smc_reason = 2;
        else if (!(proj.set.bt & PROJ_BT_SMC_CENTRAL)) smc_reason = 3;
        else if (!!(msg.n & SMC_EVENT_USER) != !!(proj.set.bt & PROJ_BT_SMC_USER)) smc_reason = 4;
        else {
            if (allow && !perf_testing()) smc_dispatched++;
            smc_reason = smc_message(msg.b, (uint8_t)(msg.n & SMC_EVENT_LEN_MASK), allow);
        }
    }
    if (smc.up && (proj.set.bt & PROJ_BT_SMC_CENTRAL))
        smc_spill_apply(&smc_peer_input.spill, smc_qr, allow);
    else smc_spill_drop(&smc_peer_input.spill);
    if (smc_slot == 0) {
    count = 0;
    while (smc_host_r != smc_host_w && count++ < SMC_Q) {
        if (smc_link_published != link) break;
        r = smc_host_r;
        uint8_t msg[3];
        __asm__ volatile("" ::: "memory");
        memcpy(msg, smc_host_q[r % SMC_Q], sizeof msg);
        __asm__ volatile("" ::: "memory");
        if (smc_link_published != link) break;
        smc_host_r = (uint8_t)(r + 1u);
        /* Keep this boundary across polls if the BLE epoch changes mid-drain. */
        if (smc_peer_input.host_cutoff_pending) {
            uint8_t delta = (uint8_t)(smc_peer_input.host_cutoff - r);
            if (!delta || delta > SMC_Q) smc_peer_input.host_cutoff_pending = 0;
            else if (smc_is_solo_release(msg[0], msg[1], msg[2]) ||
                     ((msg[0] & 0xF0u) == 0x90u && msg[1] >= 8u && msg[1] < 16u && msg[2]))
                continue;
        }
        if (proj.set.bt & PROJ_BT_SMC_USER)
            smc_message(msg, sizeof msg, allow);
    }
    if (proj.set.bt & PROJ_BT_SMC_USER) smc_spill_apply(&smc_host_spill, smc_host_r, allow);
    else smc_spill_drop(&smc_host_spill);
    for (int src = 0; src < 2; src++) {
        count = 0;
        while (smc_mmc_r[src] != smc_mmc_w[src] && count++ < 16u) {
            r = smc_mmc_r[src];
            smc_mmc_drain_stop(src, allow);
            if (smc_mmc_r[src] != r) break;
            __asm__ volatile("" ::: "memory");
            uint8_t cmd = smc_mmc_q[src][r % 16u];
            __asm__ volatile("" ::: "memory");
            smc_mmc_r[src] = (uint8_t)(r + 1u);
            if (proj.set.bt & PROJ_BT_SMC_USER)
                smc_guarded_button(smc_mmc_note(cmd), 1, allow);
        }
        /* Later cutoffs stay pending beyond this poll's command budget. */
        smc_mmc_drain_stop(src, allow);
    }
    }
    /* A dropped Solo release is effective only after all presses queued
     * before the START-of-poll snapshot have been drained. Never consume a
     * newer ISR generation: its preceding press may still be queued. A
     * project drop may already have advanced a cursor; do not rewind it. */
    uint8_t missed_solo = 0;
    for (int i = 0; i < 4; i++)
        if (smc_link_published == link && release_lost[i] != release_seen[i] &&
            smc_release_seen[i] == release_seen[i]) {
            smc_release_seen[i] = release_lost[i];
            if (i < 2) missed_solo = 1;
            else smc.lock_down = 0;
        }
    if (missed_solo) {
        smc_panic_reset(); /* A lost key-up must not leave a phantom chord member. */
        if (smc_project_active()) smc_solo_clear();
        /* The shared release-loss epoch also rearms edge-sensitive buttons.
         * Losing a key-up must never park PLAY, SELECT, or HOME until reconnect. */
        smc.play_down = smc.select_down = smc.home_down = 0;
        memset(smc.held, 0, sizeof smc.held);
        if (smc_ui.on && smc_ui.peer == smc_slot)
            smc_ui.until = plat_ms() + SMC_UI_MS;
        smc_fx_clear();
    }
    /* A disconnect/reconnect during dispatch cancels the old physical hold
     * on the next poll. Do not unlock its captured context in the meantime. */
    if (smc_link_published == link) smc_lock_tick();
    if ((perf_testing() || ui.overlay == O_ASK) && smc_project_active())
        smc_solo_clear();              /* an earlier event in this batch may have transferred ownership */
}

void smc_poll(void)
{
    uint8_t saved = smc_slot;
    for (smc_slot = 0; smc_slot < SMC_PEERS; smc_slot++) smc_poll_peer();
    smc_slot = saved;
    smc_peek_tick();
}

static int smc_led(int note)
{
    int strip = note & 7, row = note >> 3;
    int view = smc.locked ? smc.lock_view : smc.view;
    int part_selected = smc.locked ? smc.lock_part : smc.part;
    if (smc_lock_blocks((uint8_t)note)) return 0;
    if (note < 32) {
        int kit = smc_drum_mix();
        if (kit >= 0) {
            int track = smc_drum_track(kit, strip);
            if (track < 0) return 0;
            if (row == 0) return ui.rec && smc.part == kit && smc.sel[kit] == track;
            if (row == 1) return !!(smc.drum_solo[kit] & (1u << track));
            if (row == 2) return track_muted(kit, track);
            return smc.sel[kit] == track;
        }
    }
    if (note == 5) return smc.view == V_HOME;
    if (note == 6) return 0;
    if (note == 7) return view == V_HOME || view == V_SONG;
    if (note == 13) return view == V_MIX;
    if (note == 14) return view == V_GLO;
    if (note == 15) return view == V_PART;
    if (note < 32) {
        if (strip < NPARTS) {
            int part = part_at(strip);
            /* Panel REC updates ui.rec; each SMC peer retains its own part. */
            if (row == 0) return ui.rec && part_selected == part;
            if (row == 1) return !!(smc.solo & (1u << part));
            if (row == 2) return part_muted(part);
            /* SELECT feedback follows the same mode as its press action. Source
             * bus identity follows the presentation mapping, not the strip index. */
            if (row == 3 && view == V_FX && ui.overlay == O_NONE && !smk_clip_mode_on())
                return (smc.fx_down >> part) & 1;
            return part_selected == part;
        }
        /* Strips 6–8: M = mute/zero. R8/S6/S7/S8 are handled above; SELECT 6/7/8
         * open reverb, delay and master (drum SELECT was handled above). */
        if (row == 2) return pref_get(strip == 7 ? PR(R_ENG, T_FX, 0, FX_VOLUME) :
                                     smc_home_target(strip)) == 0;
        return (strip == 5 && view == V_FX && smc_page_now() == 0) ||
               (strip == 6 && view == V_FX && smc_page_now() == 1) ||
               (strip == 7 && view == V_MIX && smc_page_now() == 3);
    }
    /* Existing Mackie NoteOn feedback route; physical LED identity still
     * needs native owner verification for the captured preset. */
    if (note == 0x5D) {
        int beat = smc_beat_lit(); /* keep phase current even while locked */
        return smc.locked || (seq.metro_view ? seq.metro_view <= 16u : beat);
    }
    if (note == 0x5E) return seq.playing;
    if (note == 0x5F) return ui.rec;
    return 0;
}

static void smc_frame_peer(void)
{
    static const uint8_t global[11] = {0x2E, 0x2F, 0x5B, 0x5C, 0x5D, 0x5E, 0x5F, 0x60, 0x61, 0x62, 0x63};
    uint8_t msg[3];
    int i, n, want;
    uint32_t link = smc_link_published;
    if (ui_project_busy() || !smc.up || !(link & 1u) || link != smc_link_seen ||
        !(proj.set.bt & PROJ_BT_SMC_CENTRAL)) return;
    for (i = 0; i < 8; i++) smc_notice(i);
    for (i = 0; i < 43; i++) {
        n = i < 32 ? i : global[i - 32];
        want = smc_led(n);
        if (smc.known[n] && smc.lit[n] == want) continue;
        msg[0] = 0x90;
        msg[1] = (uint8_t)n;
        msg[2] = (uint8_t)(want ? 127 : 0);
        if (smc_link_published != link || !plat_ble_smc_send_slot(smc_slot, msg, 3)) return;
        if (smc_link_published != link) return;
        smc.known[n] = 1;
        smc.lit[n] = (uint8_t)want;
    }
    for (i = 0; i < 8; i++)
        if (smc.pending & (1u << i)) {
            msg[0] = (uint8_t)(0xE0u + i);
            msg[1] = smc.value[i];
            msg[2] = smc.value[i];
            if (smc_link_published != link || !plat_ble_smc_send_slot(smc_slot, msg, 3)) return;
            if (smc_link_published != link) return;
            smc.pending &= (uint8_t)~(1u << i);
        }
}

void smc_frame(void)
{
    uint8_t saved = smc_slot;
    for (smc_slot = 0; smc_slot < SMC_PEERS; smc_slot++) smc_frame_peer();
    smc_slot = saved;
}
