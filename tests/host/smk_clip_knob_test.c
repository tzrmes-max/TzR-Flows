/* SPDX-License-Identifier: GPL-3.0-only */
/* Owner report 2026-10-17 02:49 on c6bf44a (rel): in clip mode the knobs do nothing. On f9bcc46 they sent
 * to Loopy. In clip mode with no menu, knobs 2-8 send CC 48-54 (relative) to USB and Bluetooth
 * (main_fm1.c ck_controls, apc_out; BEHAVIOR.md).
 * It runs the REAL clip keybed code (smk_ck_poll, ck_controls), the REAL clip feedback code (apc_out, the
 * CLP-18 link code) and the REAL usb.c (usb_poll at 2 kHz, ep1_rx, ep1_tx) on a model of the SIE registers
 * (smk_clip_knob_fake_usb.h). The script cuts the code out of main_fm1.c and lcd.c.
 * The host sends what Loopy sends: the APC40 introduction (modes 0x41 and 0x40), the clip colours, and the
 * link events (Mac asleep, cable out, Bluetooth drop). After each event a knob turn must send its CC. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define RING_PUBLISH() __asm__ volatile("" ::: "memory")
#define FM1_IRQ_TIMER5 63u
static uint32_t fm1_irq_mask_save(unsigned n) { (void)n; return 0; }
static void fm1_irq_mask_restore(unsigned n, uint32_t s) { (void)n; (void)s; }
#define BOARD_SMK37 1
#define X0X_BLE 0
#define SMK_BIG
#define FM1_TICKS_PER_US 24u
static uint32_t fm1_ticks(void) { return 0; }
static void fm1_delay_ms(uint32_t ms) { (void)ms; }
#include "src/usb.c"
void smc_mmc_host(uint8_t cmd, uint8_t src) { (void)cmd; (void)src; }
#undef BOARD_SMK37
#define X0X_HOST 1
#include "app/plat.h"
typedef struct {                    /* the clip keys fields of settings_t (app/x0x.h) */
    uint8_t ck_ch, ck_root, ck_scale, ck_snap, ck_chord, ck_inv, ck_ord, ck_rate, ck_oct, ck_gate, ck_x1, ck_x2;
    uint8_t autosave_off;
} settings_t;
static struct { settings_t set; } proj;
seq_t seq;                          /* usb.c (LIVE-A update guard) sees the real seq_t through app/engine.h */
int engine_project_notes(void) { return 0; }   /* no live notes in this fixture */
static uint8_t project_busy;
static int ui_project_busy(void) { return project_busy; }
/* This clip/MIDI fixture has no active boot capture or maintenance lease. */
int ui_boot_flash_busy(void) { return 0; }
#include "fm1_opt.h"
#define SMK_KEY_F3 5u
#define SMK_BTN_KNOB_BANK 0
#define SMK_BTN_FADER_BANK 1
#define SMK_BTN_LEFT 2
#define SMK_BTN_RIGHT 3   /* (LOOP.Y Flow 1.0.19: > for redo, K18) */
static volatile uint32_t fm1_ms;
uint32_t plat_ms(void) { return fm1_ms; }
static uint8_t bt_up, bt_notify;   /* the Bluetooth link (ble.c gives it each poll) */
int plat_ble_state(void) { return bt_up ? PLAT_BLE_CONNECTED : 0; }
#define C_BLACK 0
#define C_WHITE 0xFFFF
#define C_DIM 0x4208
#define RGB(r, g, b) ((uint16_t)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3)))
static void cv_begin(uint32_t w, uint32_t h, uint16_t c) { (void)w; (void)h; (void)c; }
static void cv_band(int32_t a, int32_t b) { (void)a; (void)b; }
static void cv_rect(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c) { (void)x; (void)y; (void)w; (void)h; (void)c; }
enum { O_NONE, O_LIST, O_ASK };
static struct { uint8_t overlay, help, rec, last_autosave, save_failed; uint32_t act_t, saved_t, dirty; } ui;
static void mark_dirty(void) { ui.dirty++; }
static struct { uint8_t btn[NB], enc[NE]; int8_t dir[NE]; } panel;
static volatile struct {
    uint32_t pnotes, buttons;
    uint64_t keys;
    uint8_t key_vel[40];
    int16_t enc_steps[8];
} fm1_in;
static int32_t fm1_enc_take(uint32_t e) { int32_t s = fm1_in.enc_steps[e]; fm1_in.enc_steps[e] = 0; return s; }
static const int8_t KEY_WHITE[NKEYS] = {0, -1, 1, -1, 2, -1, 3, 4, -1, 5, -1, 6, 7, -1, 8, -1, 9, -1, 10, 11, -1, 12, -1, 13, 14, -1, 15};
static void ui_say(const char *a, const char *b) { (void)a; (void)b; }
static char *put_s(char *d, const char *s) { while (*s) *d++ = *s++; *d = 0; return d; }
static char *put_i(char *d, int v) { return d + sprintf(d, "%d", v); }
static void lcd_sync(void) {}
static void fm1_padled_send(const void *p, uint32_t n) { (void)p; (void)n; }
static void fm1_lcd_wait(void) {}
static void fm1_padled_done(void) {}
static uint8_t smk_pad_grid = 1;
#include "padled.inc"
#include "app/smk_apc40.h"
#include "app/apc40_lcd565.h"
#if __has_include("app/apc40_lcd_idle.h")
#include "app/apc40_lcd_idle.h"
#include "app/smk_clip_colour.h"
#endif
static uint32_t ble_tx[256];        /* what goes to Bluetooth (ble.c ble_out) */
static unsigned ble_tx_n;
static void ble_out(uint32_t p) { if (ble_tx_n < 256u) ble_tx[ble_tx_n++] = p; }
static uint32_t irq_save(void) { return 0u; }
static void irq_restore(uint32_t f) { (void)f; }
#undef X0X_BLE
#define X0X_BLE 1
#include "apc_a.inc"
#include "app/smk_clip_keys.h"
static volatile uint8_t ck_start_req;
void smk_ck_midi_stop(void);
void smk_inlog(uint32_t src, uint32_t pkt) { (void)src; (void)pkt; }
static uint32_t trs_tx[64];         /* Tzr Flows: what goes to the TRS jack (smk_trs_out.c is not in this fixture) */
static unsigned trs_tx_n;
void smk_trs_put(uint32_t pkt) { if (trs_tx_n < 64u) trs_tx[trs_tx_n++] = pkt; }
#include "apc_b.inc"
/* ck_a.inc calls production SMC clip popup helpers; this fixture owns MIDI/CC
 * and chord-screen behaviour, not presentation — same stub class as
 * smc_clip_visibility_test.c (#453), different harness. */
static void smc_ui_clip_show(int n, const char *name, const char *value)
{
    (void)n;
    (void)name;
    (void)value;
}
static void smc_ui_cancel(void) {}
/* LOOP.Y Flow 1.0.19: < and > call PATCH + SEQ REC / SEQ PLAY's undo and redo (main_fm1.c, outside this fixture) */
static unsigned hist_on[2], hist_off[2];
uint8_t smk_clip_history_button(uint8_t button, uint8_t pressed, uint8_t patch_held)
{
    unsigned r = button == B_PLAY;
    (void)patch_held;
    if (pressed)
        hist_on[r]++;
    else
        hist_off[r]++;
    return 1u;
}
#include "ck_a.inc"
#include "ck_b.inc"
static void ck_page_draw(void) {}
static uint8_t save_wait;
static uint32_t save_calls;
static uint8_t perf_testing(void) { return 0u; }
static uint8_t perf_save_busy(void) { return 0u; }
static int project_save(void) { save_calls++; return 0; }
static void say(const char *s, uint32_t t) { (void)s; (void)t; }
static void save_project(void) { save_wait = 0u; project_save(); }
#define BOARD_SMK37 1
int project_storage_unsupported(void) { return 0; }   /* #810 autosave guard: supported storage here */
#include "autosave.inc"
#undef BOARD_SMK37

static uint8_t host;                /* 1: a host is on the cable and awake (SOF each 1 ms) */
static void run(uint32_t ms)        /* usb_poll at 2 kHz, ble.c link poll and the main loop smk_ck_poll each 1 ms */
{
    while (ms--) {
        fm1_ms++;
        if (host) {
            fake_frame = (uint16_t)((fake_frame + 1u) & 0x7FFu);
            fake_sof = 1u;
        }
        usb_poll();
        smk_apc_ble_link(bt_up, bt_notify);
        usb_poll();
        smk_ck_poll();
    }
}
static void usb_packet(const uint32_t *pkt, unsigned n)   /* one EP1 OUT packet from the host */
{
    unsigned i;
    for (i = 0; i < n; i++)
        memcpy(ep1rx + 4u * i, &pkt[i], 4u);
    fake_reg[1][22] = (uint8_t)(4u * n);
    fake_reg[1][23] = 0u;
    fake_rx = 1u;
    run(1);
}
static void usb_intro(uint32_t mode)   /* Loopy: F0 47 7F 29 60 00 04 mode 01 00 00 F7 (USB-MIDI CIN 4, 4, 4, 7) */
{
    uint32_t p[4] = {0x7F47F004u, 0x00602904u, 0x01000404u | mode << 24, 0xF7000007u};
    usb_packet(p, 4u);
    run(20);
}
static void usb_inquiry(void)       /* Universal Device Inquiry F0 7E 7F 06 01 F7 */
{
    uint32_t p[2] = {0x7F7EF004u, 0xF7010606u};
    usb_packet(p, 2u);
    run(20);
}
static void plug(void)              /* enumerated: usb.c SET_CONFIGURATION 1, then Loopy's handshake */
{
    host = 1u;
    usb.up = 1u;
    usb.config = 1u;
    ep1_config();
    run(200);
    usb_inquiry();
    usb_intro(0x41u);
}
static void colours(void)           /* Loopy's clip colours: cells 0-3 over USB, cells 8-11 over Bluetooth */
{
    uint32_t n, p[4];
    for (n = 0; n < 4u; n++) {
        p[n] = 9u | 0x90u << 8 | n << 16 | 0x0Bu << 24;
        if (bt_up)
            (void)smk_apc_ble_event(9u | 0x90u << 8 | (8u + n) << 16 | 0x31u << 24, bt_notify);
    }
    usb_packet(p, 4u);
    run(500);
}
static unsigned cc_in(const uint32_t *q, unsigned n, uint32_t cc)   /* CC cc on channel 16 in a packet list */
{
    unsigned i, k = 0;
    for (i = 0; i < n; i++)
        k += ((q[i] >> 8) & 0xFFu) == 0xBFu && ((q[i] >> 16) & 0x7Fu) == cc;   /* LOOP.Y Flow 1.0.1: channel 16 */
    return k;
}
static int fails;
static void knob(const char *what, int want_usb)   /* turn knob 2 (role 0) 3 detents, then role 3: CC 48, CC 51 */
{
    unsigned u0 = fake_tx_n, b0 = ble_tx_n, u48, u51, b48, b51;
    fm1_in.enc_steps[0] = 3;
    run(20);
    fm1_in.enc_steps[3] = -2;
    run(20);
    u48 = cc_in(fake_tx + u0, fake_tx_n - u0, 111u);   /* LOOP.Y Flow 1.0.12: knob 2 is CC 111, knob 5 CC 114 (bank A) */
    u51 = cc_in(fake_tx + u0, fake_tx_n - u0, 114u);
    b48 = cc_in(ble_tx + b0, ble_tx_n - b0, 111u);
    b51 = cc_in(ble_tx + b0, ble_tx_n - b0, 114u);
    {
        int ok = b48 == 1u && b51 == 1u && (want_usb < 0 || (want_usb ? u48 == 1u && u51 == 1u : u48 + u51 == 0u)) &&
                 smk_ck_knobs_owned();
        printf("%s %s (USB CC48 %u CC51 %u, BT CC48 %u CC51 %u, clip %u owned %u)\n", ok ? "PASS" : "FAIL", what,
               u48, u51, b48, b51, clip_grid_mode, smk_ck_knobs_owned());
        fails += !ok;
    }
    if (fake_tx_n > 200u) fake_tx_n = 0;
    if (ble_tx_n > 200u) ble_tx_n = 0;
}

/* K9: tap a stage button (SCALE B_SEL, CHORD B_ENV, ARP B_ARP): down 50 ms, up, then 400 ms */
static void tap(uint32_t role)
{
    fm1_in.buttons |= 1u << panel.btn[role];
    run(50);
    fm1_in.buttons &= ~(1u << panel.btn[role]);
    run(400);
}
/* turn knob role r (0 = knob 2) by d detents; check that field *fld goes from its value to want, and that no
 * knob CC goes out (want_cc 0) or that the CC goes out and the field stays (want_cc 1) */
static void knob_edit(const char *what, uint32_t r, int32_t d, const uint8_t *fld, uint32_t want, int want_cc)
{
    unsigned u0 = fake_tx_n, b0 = ble_tx_n, k;
    uint32_t was = *fld;
    fm1_in.enc_steps[r] = (int16_t)d;
    run(20);
    k = cc_in(fake_tx + u0, fake_tx_n - u0, 111u + r) + cc_in(ble_tx + b0, ble_tx_n - b0, 111u + r);
    {
        int ok = *fld == want && (want_cc ? k != 0u : k == 0u);
        printf("%s %s (field %u -> %u, want %u; CC %u)\n", ok ? "PASS" : "FAIL", what, was, *fld, want, k);
        fails += !ok;
    }
    if (fake_tx_n > 200u) fake_tx_n = 0;
    if (ble_tx_n > 200u) ble_tx_n = 0;
}

/* K10: press keybed key k for 20 ms; return the note-ons on the CLIP KEYS channel (ch 2) on Bluetooth, the
 * lowest note in *lo */
static unsigned key_notes(uint32_t k, uint32_t *lo)
{
    unsigned i, n = 0;
    ble_tx_n = 0;
    fm1_in.keys |= (uint64_t)1u << k;
    run(20);
    *lo = 128u;
    for (i = 0; i < ble_tx_n; i++)
        if (((ble_tx[i] >> 8) & 0xFFu) == 0x91u && (ble_tx[i] >> 24)) {
            n++;
            if (((ble_tx[i] >> 16) & 0x7Fu) < *lo)
                *lo = (ble_tx[i] >> 16) & 0x7Fu;
        }
    fm1_in.keys &= ~((uint64_t)1u << k);
    run(50);
    ble_tx_n = 0;
    return n;
}
static void fader_bank(void)        /* FADER BANK: a pinned page closes */
{
    fm1_in.buttons |= 1u << SMK_BTN_FADER_BANK;
    run(30);
    fm1_in.buttons &= ~(1u << SMK_BTN_FADER_BANK);
    run(30);
}
static void check(const char *what, int ok)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    fails += !ok;
}
#define B_SCALE_ROLE B_SEL
int main(void)
{
    uint32_t i;
    tzr_knob_sens = TZR_KSENS_FINE;   /* LOOP.Y Flow 1.0.12: one step a detent, as before KNOB SENS, so the
                                       * turns here (no time passes) never take a knob from 64 to its end */
    for (i = 0; i < NE; i++) {
        panel.enc[i] = (uint8_t)i;
        panel.dir[i] = 1;
    }
    for (i = 0; i < NB; i++)
        panel.btn[i] = (uint8_t)(4u + i);   /* (no button is down) */
    proj.set.ck_ch = 2u;
    clip_grid_mode = 1u;
    run(100);
    knob("K0 clip mode, no host: the knobs send on Bluetooth", 0);
    plug();
    knob("K1 Loopy on the Mac (USB, mode 0x41): the knobs send CC 48 and CC 51", 1);
    bt_up = bt_notify = 1u;
    run(50);
    colours();
    knob("K2 both links up, clip colours on both: the knobs send", 1);
    run(5000);
    knob("K2 5 s later: the knobs send", 1);
    usb_intro(0x42u);
    knob("K3 the introduction with mode 0x42: the knobs send", 1);
    usb_intro(0x40u);
    knob("K4 the introduction with mode 0x40 (generic): the knobs send", 1);
    usb_intro(0x41u);
    colours();
    bt_notify = 0u;
    run(1000);
    knob("K5 Bluetooth notify off (Loopy closed on the iPhone): the knobs send", 1);
    bt_up = 0u;
    run(1000);
    knob("K5 Bluetooth link end: the knobs send", 1);
    bt_up = bt_notify = 1u;
    run(50);
    colours();
    host = 0u;                      /* the Mac sleeps: no SOF, the suspend interrupt */
    fake_intrusb = 0x01u;
    run(1000);
    knob("K6 the Mac sleeps (USB suspend): the knobs send on Bluetooth", -1);   /* (USB: usb.c queues while configured) */
    host = 1u;                      /* the Mac wakes: SOF again (resume) */
    fake_intrusb = 0x02u;
    run(100);
    knob("K6 the Mac wakes (resume): the knobs send on USB again", 1);
    host = 0u;                      /* the cable out, then in again: bus reset, a new enumeration */
    fake_intrusb = 0x01u;
    run(1000);
    host = 1u;
    fake_intrusb = 0x04u;
    run(100);
    plug();
    colours();
    knob("K7 the cable in again (bus reset, enumeration): the knobs send", 1);
    run(10000);
    knob("K7 10 s later: the knobs send", 1);
    /* K8 (the control: the test sees a knob that sends nothing). A menu or a help card on the screen takes
     * the knobs (smk_ck_knobs_owned 0): no CC. */
    {
        unsigned u0 = fake_tx_n, b0 = ble_tx_n, k;
        ui.overlay = O_LIST;
        fm1_in.enc_steps[0] = 3;
        run(20);
        ui.overlay = O_NONE;
        ui.help = 1u;
        fm1_in.enc_steps[3] = 3;
        run(20);
        ui.help = 0u;
        k = cc_in(fake_tx + u0, fake_tx_n - u0, 111u) + cc_in(fake_tx + u0, fake_tx_n - u0, 114u) +
            cc_in(ble_tx + b0, ble_tx_n - b0, 111u) + cc_in(ble_tx + b0, ble_tx_n - b0, 114u);
        printf("%s K8 a menu or a help card on the screen: the knobs send no CC (%u CC)\n", k ? "FAIL" : "PASS", k);
        fails += k != 0u;
        fm1_in.enc_steps[0] = fm1_in.enc_steps[3] = 0;
    }
    knob("K8 the menu and the help card closed: the knobs send again", 1);
    /* K9: stage buttons show settings without switching the stage on. */
    tap(B_ARP);
    check("K9 ARP opens on a press and stays off", (ck.pg & 3u) == 3u && !(ck.on & CK_M_ARP));
    check("K9 ON is selected", (ck.pg >> 4) == CK_E_ON);
    fm1_in.enc_steps[1] = 1;           /* knob 3: stage ON */
    run(20);
    check("K9 knob 3 enables ARP", (ck.on & CK_M_ARP) != 0u);
    fm1_in.enc_steps[0] = 1;           /* knob 2: next field (ORDER) */
    run(20);
    check("K9 knob 2 selects ORDER", (ck.pg >> 4) == CK_E_ORD);
    knob_edit("K9 knob 3 edits ORDER", 1u, 1, &proj.set.ck_ord, 1u, 0);
    fm1_in.buttons |= 1u << (SMK_BTN_LEFT + 1u);
    run(20);
    check("K9 > steps selected ORDER", proj.set.ck_ord == 2u);
    fm1_in.buttons &= ~(1u << (SMK_BTN_LEFT + 1u));
    run(20);
    fm1_in.buttons |= 1u << SMK_BTN_LEFT;
    run(20);
    check("K9 < steps selected ORDER", proj.set.ck_ord == 1u);
    fm1_in.buttons &= ~(1u << SMK_BTN_LEFT);
    run(20);
    tap(B_ARP);
    check("K9 second press closes page and keeps ARP on", !(ck.pg & 3u) && (ck.on & CK_M_ARP));
    tap(B_ARP);
    fm1_in.enc_steps[1] = -1;         /* ARP off so a key sounds at once */
    run(20);
    tap(B_ARP);
    tap(B_SCALE_ROLE);
    check("K9 SCALE opens without enabling", (ck.pg & 3u) == 1u && !(ck.on & CK_M_SCALE));
    fm1_in.enc_steps[1] = 1;
    run(20);
    check("K9 SCALE ON can be edited", (ck.on & CK_M_SCALE) != 0u);
    { unsigned n; uint32_t lo;
      n = key_notes(1u, &lo);
      check("K9 keybed still plays while SCALE page is open", n == 1u);
    }
    tap(B_ENV);
    check("K9 CHORD replaces SCALE page, stages unchanged", (ck.pg & 3u) == 2u && !(ck.on & CK_M_CHORD) && (ck.on & CK_M_SCALE));
    tap(B_ENV);
    check("K9 CHORD page closes", !(ck.pg & 3u));
    knob("K9 no page: CC controls resume", 1);
    /* A clip performance must not enter flash erase while the raw outer keybed is held. The first
     * check runs before smk_ck_poll, as ui_frame does on display frames. */
    save_calls = 0u;
    ui.dirty = 1u;
    ui.saved_t = 0u;
    run(AUTOSAVE_QUIET + 1u);
    fm1_in.keys |= (uint64_t)1u << 36;
    autosave();
    check("K11 outer C6 blocks autosave before key polling", save_calls == 0u);
    run(AUTOSAVE_QUIET + 1u);
    autosave();
    check("K11 held outer C6 keeps autosave quiet", save_calls == 0u && ui.act_t == fm1_ms);
    fm1_in.keys &= ~((uint64_t)1u << 36);
    run(1);
    autosave();
    check("K11 release starts the quiet interval", save_calls == 0u && ui.act_t == fm1_ms);
    run(AUTOSAVE_QUIET);
    autosave();
    check("K11 autosave resumes after the quiet interval", save_calls == 1u);
    ui.dirty = 1u;
    ui.saved_t = 0u;
    run(AUTOSAVE_QUIET + 1u);
    fm1_in.enc_steps[0] = 1;                         /* CC 48, with no stage page open */
    run(1);
    autosave();
    check("K11 clip CC turn starts the quiet interval", save_calls == 1u && ui.act_t == fm1_ms);
    run(AUTOSAVE_QUIET);
    autosave();
    check("K11 autosave resumes after the CC turn", save_calls == 2u);
    fm1_in.keys |= (uint64_t)1u << 36;
    save_wait = 1u;                                  /* manual SAVE requested during playback */
    autosave();
    check("K11 queued SAVE waits during a held clip note", save_calls == 2u && save_wait);
    run(AUTOSAVE_QUIET + 1u);
    autosave();
    check("K11 queued SAVE remains pending through the held note", save_calls == 2u && save_wait);
    fm1_in.keys &= ~((uint64_t)1u << 36);
    run(1);
    autosave();
    check("K11 queued SAVE waits after key release", save_calls == 2u && save_wait);
    run(AUTOSAVE_QUIET);
    fm1_in.enc_steps[0] = 1;                         /* new CC turn, before the next clip poll */
    autosave();
    check("K11 queued SAVE waits for a pending clip CC turn", save_calls == 2u && save_wait);
    run(1);
    autosave();
    check("K11 queued SAVE waits after the CC turn", save_calls == 2u && save_wait);
    run(AUTOSAVE_QUIET);
    autosave();
    check("K11 queued SAVE runs once performance is quiet", save_calls == 3u && !save_wait);
    {
        settings_t saved = proj.set;
        unsigned u0 = fake_tx_n, b0 = ble_tx_n;
        uint8_t page = ck.pg, on = ck.on;
        project_busy = 1;
        ck_start_req = 1;
        fm1_in.keys = (uint64_t)1u << 36;
        fm1_in.buttons = 1u << panel.btn[B_ARP];
        fm1_in.enc_steps[0] = 3;
        run(20);
        check("K12 project hold suppresses key, stage and knob MIDI/edits",
              !memcmp(&saved, &proj.set, sizeof saved) && ck.pg == page && ck.on == on &&
              fake_tx_n == u0 && ble_tx_n == b0);
        check("K12 project hold consumes raw key edges and stale start",
              ck.keys[1] == 16u && ck.btn_prev == 0x7Fu && !ck_start_req && ck.ext_seen == (uint8_t)apc_clock_count);
        save_wait = 1;
        autosave();
        check("K12 project hold blocks queued SAVE", save_calls == 3u && save_wait);
        /* The production UI drains encoders separately while held; this fixture only polls clip keys. */
        for (i = 0; i < NE; i++)
            (void)fm1_enc_take(panel.enc[i]);
        project_busy = 0;
        run(20);
        check("K12 held key and stage button do not retrigger on release",
              !ck.snd[0] && !ck.snd[1] && ck.pg == page && ck.on == on);
        fm1_in.keys = fm1_in.buttons = 0;
        run(20);
        knob("K12 fresh knob turns resume after project hold", 1);
    }
    {   /* K13 (LOOP.Y Flow 1.0.19, 23.12.2026): a key note 94-103 (A#6-G7) goes to Loopy one octave lower,
         * never as the APC40's arrows or the buttons above them (Loopy read an ARP's B6, 95, as BANK DOWN), and so
         * does its note-off, through
         * ck_send and the HUMAN queue (ck_q_run). Other notes go as played; the TRS jack gets every note as played. */
        unsigned i, u0, b0, arrows = 0, on83 = 0, off83 = 0, on84 = 0, off84 = 0, on93 = 0, ble_arrows = 0, trs95 = 0,
                 trs96 = 0, on87 = 0, on92 = 0, on104 = 0;
        uint32_t ch = ck.ch;
        run(20);
        fake_tx_n = 0;
        ble_tx_n = 0;
        trs_tx_n = 0;
        u0 = fake_tx_n;
        b0 = ble_tx_n;
        ck_send(0x90u | ch, 95u, 100u);                                     /* B6 */
        ck_send(0x80u | ch, 95u, 0u);
        ck_qe[0] = (uint16_t)(96u | 90u << 7);                              /* a waiting C7 (HUMAN) */
        ck_qt[0] = (uint8_t)fm1_ms;
        ck_qn = 1u;
        ck_q_run(0x100u);
        ck_send(0x80u | ch, 96u, 0u);
        ck_send(0x90u | ch, 93u, 100u);                                     /* A6: no arrow, as played */
        ck_send(0x80u | ch, 93u, 0u);
        ck_send(0x90u | ch, 99u, 100u);                                     /* D#7, TAP TEMPO: as D#6 (87) */
        ck_send(0x80u | ch, 99u, 0u);
        ck_send(0x90u | ch, 104u, 100u);                                    /* G#7: no APC button, as played */
        ck_send(0x80u | ch, 104u, 0u);
        ck_send(0x90u | ch, 103u, 100u);                                    /* G7, BANK: as G6 (91) */
        ck_send(0x80u | ch, 103u, 0u);
        run(20);
        for (i = u0; i < fake_tx_n; i++) {
            uint32_t st = (fake_tx[i] >> 8) & 0xFFu, n = (fake_tx[i] >> 16) & 0x7Fu, v = fake_tx[i] >> 24;
            uint32_t on = (st & 0xF0u) == 0x90u && v;
            if ((st & 0x0Fu) != ch || (st & 0xE0u) != 0x80u)
                continue;
            arrows += n >= 94u && n <= 103u;
            on87 += n == 87u && on;
            on92 += n == 91u && on;
            on104 += n == 104u && on;
            on83 += n == 83u && on;
            off83 += n == 83u && !on;
            on84 += n == 84u && on;
            off84 += n == 84u && !on;
            on93 += n == 93u && on;
        }
        for (i = b0; i < ble_tx_n; i++) {
            uint32_t n = (ble_tx[i] >> 16) & 0x7Fu;
            ble_arrows += (((ble_tx[i] >> 8) & 0xE0u) == 0x80u) && n >= 94u && n <= 103u;
        }
        for (i = 0; i < trs_tx_n; i++) {
            trs95 += ((trs_tx[i] >> 16) & 0x7Fu) == 95u;
            trs96 += ((trs_tx[i] >> 16) & 0x7Fu) == 96u;
        }
        printf("K13 USB: arrows %u, 83 on %u off %u, 84 on %u off %u, 93 on %u; Bluetooth arrows %u; TRS 95 %u, 96 %u\n",
               arrows, on83, off83, on84, off84, on93, ble_arrows, trs95, trs96);
        check("K13 no key note 94-103 goes to Loopy (USB, Bluetooth)", !arrows && !ble_arrows);
        check("K13 D#7 (99) goes out as D#6 (87), G7 (103) as G6 (91)", on87 == 1u && on92 == 1u);
        check("K13 G#7 (104), above the APC40's buttons, goes as played", on104 == 1u);
        check("K13 B6 (95) goes out as B5 (83), on and off", on83 == 1u && off83 == 1u);
        check("K13 a waiting C7 (96) goes out as C6 (84), on and off", on84 == 1u && off84 == 1u);
        check("K13 A6 (93) goes as played", on93 == 1u);
        check("K13 the TRS jack gets the notes as played", trs95 == 2u && trs96 == 2u);
    }
    {   /* K14 (LOOP.Y Flow 1.0.19, 23.12.2026): a long press (0.6 s) on SCALE, CHORD or ARP turns it ON
         * or OFF with no page; a short press opens or closes the page when it is let go; the buttons are lit while ON;
         * ARP pressed while NOTE REPEAT is held stays LATCH. */
        uint8_t on0, fl0;
        fm1_in.keys = fm1_in.buttons = 0;
        ck.pg = 0;
        run(100);
        on0 = ck.on;
        fm1_in.buttons |= 1u << panel.btn[B_ARP];
        run(400);
        check("K14 ARP held 0.4 s: nothing yet", ck.on == on0 && !(ck.pg & 3u));
        run(300);
        check("K14 ARP held 0.7 s: ARP toggles ON/OFF, no page", (ck.on ^ on0) == 4u && !(ck.pg & 3u));
        fm1_in.buttons &= ~(1u << panel.btn[B_ARP]);
        run(100);
        check("K14 the release after a long press opens no page", !(ck.pg & 3u) && (ck.on ^ on0) == 4u);
        check("K14 the lit buttons follow ON", smk_ck_stage_on() == (ck.on & 7u));
        fm1_in.buttons |= 1u << panel.btn[B_ARP];
        run(700);
        fm1_in.buttons &= ~(1u << panel.btn[B_ARP]);
        run(100);
        check("K14 a second long press turns ARP back", ck.on == on0 && !(ck.pg & 3u));
        tap(B_ARP);
        check("K14 a short ARP press opens its page, ON unchanged", (ck.pg & 3u) == 3u && ck.on == on0);
        tap(B_ARP);
        check("K14 a short press again closes it", !(ck.pg & 3u) && ck.on == on0);
        fm1_in.buttons |= 1u << panel.btn[B_SEL];
        run(700);
        fm1_in.buttons &= ~(1u << panel.btn[B_SEL]);
        run(100);
        fm1_in.buttons |= 1u << panel.btn[B_ENV];
        run(700);
        fm1_in.buttons &= ~(1u << panel.btn[B_ENV]);
        run(100);
        check("K14 SCALE and CHORD long presses toggle their own ON", (ck.on ^ on0) == 3u && !(ck.pg & 3u) &&
              smk_ck_stage_on() == (ck.on & 7u));
        fl0 = ck.fl;
        fm1_in.buttons |= 1u << panel.btn[B_LFO];
        run(50);
        fm1_in.buttons |= 1u << panel.btn[B_ARP];
        run(700);
        fm1_in.buttons = 0;
        run(100);
        check("K14 NOTE REPEAT + ARP is LATCH: no ARP toggle, no page",
              ((ck.fl ^ fl0) & CK_F_LATCH) && (ck.on ^ on0) == 3u && !(ck.pg & 3u));
    }
    {   /* K15 (LOOP.Y Flow 1.0.19, 24.12.2026): SCALE, CHORD, ARP and LATCH stay ON when clip mode is left (the drum
         * machine) and entered again; the page closes and the notes stop, as before. */
        uint8_t on1;
        fm1_in.keys = fm1_in.buttons = 0;
        run(100);
        if (!(ck.on & 4u)) {                                  /* ARP ON (a long press) */
            fm1_in.buttons |= 1u << panel.btn[B_ARP];
            run(700);
            fm1_in.buttons = 0;
            run(100);
        }
        if (!(ck.fl & CK_F_LATCH)) {                          /* LATCH on (NOTE REPEAT + ARP) */
            fm1_in.buttons |= 1u << panel.btn[B_LFO];
            run(50);
            fm1_in.buttons |= 1u << panel.btn[B_ARP];
            run(100);
            fm1_in.buttons = 0;
            run(100);
        }
        tap(B_ENV);                                           /* the CHORD page open */
        on1 = ck.on;
        check("K15 set-up: ARP ON, LATCH on, a page open", (on1 & 4u) && (ck.fl & CK_F_LATCH) && (ck.pg & 3u));
        clip_grid_mode = 0u;
        run(100);
        check("K15 clip mode left: the modes and LATCH stay ON, the page closes, no light",
              ck.on == on1 && !(ck.pg & 3u) && (ck.fl & CK_F_LATCH) && smk_ck_stage_on() == 0u);
        clip_grid_mode = 1u;
        run(100);
        check("K15 clip mode again: the same modes ON and lit, LATCH on", ck.on == on1 && (ck.fl & CK_F_LATCH) &&
              smk_ck_stage_on() == (on1 & 7u));
    }
    {   /* K16 (LOOP.Y Flow 1.0.19, 24.12.2026): PATCH alone closes a SCALE, CHORD or ARP page; PATCH + SEQ REC (Loopy's
         * undo) does not; with a menu on the screen PATCH leaves the page (the menu closes first, ui.c). */
        fm1_in.keys = fm1_in.buttons = 0;
        ui.overlay = O_NONE;
        ck.pg = 0;
        run(100);
        tap(B_ARP);
        check("K16 set-up: the ARP page open", (ck.pg & 3u) == 3u);
        tap(B_HOME);
        check("K16 PATCH closes the ARP page", !(ck.pg & 3u));
        tap(B_ENV);
        tap(B_HOME);
        check("K16 PATCH closes the CHORD page", !(ck.pg & 3u));
        tap(B_SEL);
        check("K16 the SCALE page open", (ck.pg & 3u) == 1u);
        fm1_in.buttons |= 1u << panel.btn[B_HOME];
        run(50);
        fm1_in.buttons |= 1u << panel.btn[B_REC];
        run(50);
        fm1_in.buttons = 0;
        run(100);
        check("K16 PATCH + SEQ REC (undo) leaves the page open", (ck.pg & 3u) == 1u);
        ui.overlay = O_LIST;
        tap(B_HOME);
        check("K16 a menu on the screen: PATCH leaves the page", (ck.pg & 3u) == 1u);
        ui.overlay = O_NONE;
        tap(B_HOME);
        check("K16 then PATCH closes it", !(ck.pg & 3u));
        tap(B_HOME);
        check("K16 PATCH with no page changes nothing here", !(ck.pg & 3u));
    }
    {   /* K17 (LOOP.Y Flow 1.0.19, 24.12.2026): K8 is RATE on the ARP page (no CC); on the SCALE page it does nothing;
         * with no page it sends its CC (117, bank A) and leaves RATE */
        uint32_t r0, r1, u0, b0, k;
        int32_t d;
        fm1_in.keys = fm1_in.buttons = 0;
        ck.pg = 0;
        run(50);
        tap(B_ARP);
        r0 = ck_get(CK_E_RATE);
        d = r0 < CK_FMAX[CK_E_RATE] ? 1 : -1;
        u0 = fake_tx_n; b0 = ble_tx_n;
        fm1_in.enc_steps[6] = (int16_t)d;
        run(20);
        r1 = ck_get(CK_E_RATE);
        k = cc_in(fake_tx + u0, fake_tx_n - u0, 117u) + cc_in(ble_tx + b0, ble_tx_n - b0, 117u);
        check("K17 the ARP page: K8 steps RATE, no CC", r1 == (uint32_t)((int32_t)r0 + d) && k == 0u);
        fm1_in.enc_steps[6] = (int16_t)-d;
        run(20);
        check("K17 and back", ck_get(CK_E_RATE) == r0);
        tap(B_SEL);
        fm1_in.enc_steps[6] = (int16_t)d;
        run(20);
        check("K17 the SCALE page: K8 leaves RATE", (ck.pg & 3u) == 1u && ck_get(CK_E_RATE) == r0);
        tap(B_SEL);
        u0 = fake_tx_n; b0 = ble_tx_n;
        fm1_in.enc_steps[6] = 1;
        run(20);
        k = cc_in(fake_tx + u0, fake_tx_n - u0, 117u) + cc_in(ble_tx + b0, ble_tx_n - b0, 117u);
        check("K17 no page: K8 sends CC 117 and leaves RATE", !(ck.pg & 3u) && k != 0u && ck_get(CK_E_RATE) == r0);
        if (fake_tx_n > 200u) fake_tx_n = 0;
        if (ble_tx_n > 200u) ble_tx_n = 0;
    }
    {   /* K18 (LOOP.Y Flow 1.0.19, 24.12.2026): with no page and no menu, < is Loopy's undo and > its redo (note on at
         * the press, note off at the release); on a page they step the field; in a menu they do neither */
        uint32_t r0;
        fm1_in.keys = fm1_in.buttons = 0;
        ui.overlay = O_NONE;
        ck.pg = 0;
        run(100);
        memset(hist_on, 0, sizeof hist_on);
        memset(hist_off, 0, sizeof hist_off);
        fm1_in.buttons |= 1u << SMK_BTN_LEFT;
        run(50);
        check("K18 < down: undo on", hist_on[0] == 1u && !hist_off[0] && !hist_on[1]);
        fm1_in.buttons &= ~(1u << SMK_BTN_LEFT);
        run(50);
        check("K18 < up: undo off", hist_off[0] == 1u);
        fm1_in.buttons |= 1u << SMK_BTN_RIGHT;
        run(50);
        fm1_in.buttons &= ~(1u << SMK_BTN_RIGHT);
        run(50);
        check("K18 >: redo on and off", hist_on[1] == 1u && hist_off[1] == 1u && hist_on[0] == 1u);
        tap(B_ARP);
        r0 = ck_get(ck.pg >> 4);
        fm1_in.buttons |= 1u << SMK_BTN_RIGHT;
        run(50);
        fm1_in.buttons &= ~(1u << SMK_BTN_RIGHT);
        run(50);
        check("K18 on the ARP page > steps the field, no redo", hist_on[1] == 1u && (ck_get(ck.pg >> 4) != r0 ||
              r0 == CK_FMAX[ck.pg >> 4]));
        fm1_in.buttons |= 1u << SMK_BTN_LEFT;
        run(50);
        fm1_in.buttons &= ~(1u << SMK_BTN_LEFT);
        run(50);
        tap(B_HOME);
        ui.overlay = O_LIST;
        fm1_in.buttons |= 1u << SMK_BTN_LEFT;
        run(50);
        fm1_in.buttons &= ~(1u << SMK_BTN_LEFT);
        run(50);
        ui.overlay = O_NONE;
        check("K18 a menu on the screen: < is no undo", hist_on[0] == 1u && !(ck.pg & 3u));
    }
    printf("%s %d fail\n", fails ? "FAIL" : "PASS", fails);
    return fails != 0;
}
