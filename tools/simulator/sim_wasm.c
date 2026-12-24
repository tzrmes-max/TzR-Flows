/* SPDX-License-Identifier: GPL-3.0-only */
/* LOOP.Y Flow in the browser: the firmware's host build (host/x0x_host.c: the UI, project, engine, sequencer and
 * synths of the app) compiled to WebAssembly, driven from the page instead of a script. */
#define main x0x_host_script_main
#include "../../host/x0x_host.c"
#undef main
#undef __attribute__
extern FILE *wl_log_file(void);
#define EXPORT(n) __attribute__((export_name(n), used))

static int16_t audio_out[2 * 4096];
static uint32_t audio_w;
/* the simulator's start: NOTES OUT on, both drum parts on MIDI channel 16 (as on the user's keyboard), 110 BPM,
 * and a groove on the first drum part so that PLAY plays something */
static const char *const SIM_GROOVE[11] = {
    "X...x...X...x...", "....x.......x..x", "..............x.", ".............x..", "................",
    "...x......x.....", "....x.......x...", "x.x.x.x.x.x.x.x.", "..x...x...x...x.", "x...............",
    "................",
};
EXPORT("sim_init") void sim_init(void)
{
    pattern_t *pt;
    int v, st;
    midi_log = wl_log_file();            /* MIDI out lines go to the page */
    boot();
    pt = &proj.pat[0];
    memset(pt->drum[PART_909].hit, 0, sizeof pt->drum[PART_909].hit);
    memset(pt->drum[PART_909].accent, 0, sizeof pt->drum[PART_909].accent);
    pt->drum[PART_909].len = 16;
    for (v = 0; v < 11; v++)
        for (st = 0; st < 16; st++)
            if (SIM_GROOVE[v][st] != '.') {
                sm_set(pt->drum[PART_909].hit[v], st);
                if (SIM_GROOVE[v][st] == 'X')
                    sm_set(pt->drum[PART_909].accent, st);
            }
    proj.set.notes_out = 1;
    proj.set.midi_ch[0] = 16;
    proj.set.midi_ch[1] = 16;
    proj.set.bpm_x10 = 1100;
    seq.bpm = 110.0f;
    project_apply_io();
    ui_init();
}
extern FILE *wl_audio_file(void);
/* the page's sound: the engine's output goes to the page's ring while on (and AUDIO is on, as GLO > AUDIO) */
EXPORT("sim_audio_on") void sim_audio_on(int on) { tzr_audio = (uint8_t)!!on; wav = on ? wl_audio_file() : 0; }
EXPORT("sim_audio_is_on") int sim_audio_is_on(void) { return tzr_audio; }
EXPORT("sim_run") void sim_run(uint32_t ms) { run_ms(ms); }
EXPORT("sim_fb") uint16_t *sim_fb(void) { return fb; }
EXPORT("sim_enc") void sim_enc(int e, int n) { if ((unsigned)e < NE) enc_acc[e] += n; }
EXPORT("sim_master") void sim_master(int v) { master = (uint32_t)(v < 0 ? 0 : v > 4096 ? 4096 : v); }
EXPORT("sim_midi_in") void sim_midi_in(int s, int d1, int d2)
{
    uint32_t cin = (uint32_t)s >= 0xF0 ? 0x0F : (uint32_t)s >> 4;
    host_midi_put(cin | (uint32_t)s << 8 | (uint32_t)d1 << 16 | (uint32_t)d2 << 24);
}
EXPORT("sim_lit_btn") uint32_t sim_lit_btn(void) { return lit_btn; }
EXPORT("sim_lit_keys") uint32_t sim_lit_keys(void) { return lit_keys; }
EXPORT("sim_dim_keys") uint32_t sim_dim_keys(void) { return dim_keys; }
EXPORT("sim_playing") int sim_playing(void) { return seq.playing; }
EXPORT("sim_bpm") int sim_bpm(void) { return (int)(seq_tempo(&seq) + 0.5f); }

#if BOARD_SMK37
/* The SMK-37's board layer (main_fm1.c) is not in the host build. Its clip mode (Loopy) is: the same cut-outs of
 * main_fm1.c as tests/host/tzr_loopy_rec_test.sh (build.sh cuts them), with the board input they read. */
#define X0X_BLE 0
#define SMK_BIG
#define fm1_ms now_ms
/* hal/smk_input.h: the fields of fm1_in that the clip code reads, filled from the page */
#define FM1_NKEY 37u
#define FM1_NENC 8u
#define SMK_NPAD 16u
#define SMK_KEY_F3 5u              /* keybed key 5 = F3: the 27 keys on the page are keys 5..31 */
enum { SMK_BTN_KNOB_BANK = 0, SMK_BTN_FADER_BANK = 1, SMK_BTN_LEFT = 2, SMK_BTN_RIGHT = 3 };
#define SMK_ENC_MASTER 0u
static struct {
    uint32_t notes, knotes, pnotes, buttons;
    uint64_t keys;
    uint8_t key_vel[FM1_NKEY];
    int16_t enc_steps[FM1_NENC];
    uint8_t pad_vel[SMK_NPAD];
    uint8_t pad_press[SMK_NPAD];   /* (1.0.10: a held pad's pressure, from the page: sim_pad_press) */
    uint16_t pad_hits;             /* (1.0.11: a hit, latched: smk_input.h) */
    uint8_t fader[4];
    uint32_t frames;
} fm1_in;
static int32_t fm1_enc_take(uint32_t e) { int32_t d = fm1_in.enc_steps[e]; fm1_in.enc_steps[e] = 0; return d; }
/* panel.c PANEL_DEFAULT: the matrix button of each label, the encoder of each role (K1 = encoder 0, MASTER) */
static const struct { uint32_t magic; uint8_t btn[NB], enc[NE]; int8_t dir[NE]; } panel = {
    0, {14, 8, 9, 7, 13, 10, 12, 11, 6, 15, 16, 17, 4, 5}, {1, 2, 3, 4, 5, 6, 7}, {1, 1, 1, 1, 1, 1, 1}};
static void smk_trs_put(uint32_t pkt) { (void)pkt; }
static uint32_t sim_ctl_q[1024], sim_ctl_w, sim_ctl_r;       /* what goes out on LOOP.Y Control (to the page's Loopy) */
static void midi_out_event(uint32_t p)
{
#if TZR_MON_ON
    tzr_mon_put(p);                      /* the MIDI monitor and lines (1.0.9), as usb.c */
#endif
    sim_ctl_q[sim_ctl_w++ & 1023u] = p;
    if (midi_log)
        fprintf(midi_log, "C %u ms: %02X %02X %02X\n", now_ms, (p >> 8) & 0xFF, (p >> 16) & 0xFF, (p >> 24) & 0xFF);
}
static void fm1_padled_send(const void *p, uint32_t n) { (void)p; (void)n; }
static void fm1_lcd_wait(void) {}
static void fm1_padled_done(void) {}
static uint8_t smk_pad_grid = 1, smk_pad_piano;
#define SMK_PAD_OF_WHITE(w) (smk_pad_grid ? (w) : (w) < 8u ? (w) + 8u : (w) - 8u)
#include "padled.inc"
#include "app/smk_apc40.h"
#include "app/apc40_lcd565.h"
#include "app/apc40_lcd_idle.h"
#include "app/smk_clip_colour.h"
static uint32_t irq_save(void) { return 0u; }
static void irq_restore(uint32_t f) { (void)f; }
#include "fm1_opt.h"
#undef FM1_BASE
#define FM1_BASE(p) ((void)(p))   /* (a code-size hint for the device's compiler) */
#include "apc_a.inc"
#include "app/smk_clip_keys.h"
static volatile uint8_t ck_start_req;
void smk_ck_midi_stop(void);
static uint8_t knob_bank_prev;
void smk_inlog(uint32_t src, uint32_t pkt) { (void)src; (void)pkt; }
#pragma push_macro("BOARD_SMK37")
#undef BOARD_SMK37
#define BOARD_SMK37 0      /* apc_b.inc's BOARD_SMK37 part is the inbound recorder (a debug log): not here */
#include "apc_b.inc"
#pragma pop_macro("BOARD_SMK37")
static const uint8_t SMK_WHITE_NOTE[16] = {0, 2, 4, 6, 7, 9, 11, 12, 14, 16, 18, 19, 21, 23, 24, 26};   /* hal/smk_input.h */
#include "apc_t.inc"       /* Loopy Undo / Redo, PLAY and REC as the APC40 notes, the PLAY note outside clip mode,
                            * PADS: DRUMS (1.0.9) */
#include "apc_c.inc"       /* the pad lights in clip mode */
#include "apc_f.inc"       /* FADER BANK: a short press, and a hold for PADS: DRUMS (1.0.9; 1.0.10: in Loopy too) */
#define smk_project_reset sim_ck_project_reset     /* (the host has its own) */
#define smk_project_active sim_ck_project_active
#include "ck.inc"          /* the clip keybed: SCALE, CHORD, ARP, the KEYS panel, the knob CCs */
#undef smk_project_reset
#undef smk_project_active
#include "apc_m.inc"       /* clip mode on and off: a KNOB BANK hold; a short press: the knob bank */
enum { FM1_BTN_OCT_DOWN = 4, FM1_BTN_OCT_UP = 5 };
#include "apc_o.inc"       /* main_fm1.c smk_frame: OCT- / OCT+ in clip mode (a tap: the keybed octave; a hold: the pads' rows) */
/* the SMC mixer (an external controller): not connected */
int smc_ui_active(void) { return 0; }
void smc_ui_cancel(void) {}
void smc_ui_draw(void) {}
void smc_ui_clip_show(int n, const char *name, const char *value) { (void)n; (void)name; (void)value; }
void smc_frame(void) {}
int smc_project_active(void) { return 0; }
void smc_project_reset(void) {}
int smc_connected(void) { return 0; }
int smc_midi_host(uint32_t pkt) { (void)pkt; return 0; }
void smc_poll(void) {}

/* ---- the page's SMK-37 ---- */
static uint32_t sim_extra_btn;     /* KNOB BANK, FADER BANK, <, > (matrix buttons 0-3) */
static uint32_t sim_btn_raw;       /* the page's labelled buttons (B_*) */
EXPORT("sim_btn") void sim_btn(int b, int down)
{
    if ((unsigned)b >= NB) return;
    if (down) sim_btn_raw |= 1u << b; else sim_btn_raw &= ~(1u << b);
}
static uint8_t sim_fbank, sim_pad_note[16], sim_pad_hit[16];
static void sim_sync_in(void)      /* the matrix buttons from the page's labels (panel.c), as the board scans them */
{
    uint32_t b = sim_extra_btn, i, out = 0;
    for (i = 0; i < NB; i++)
        if (sim_btn_raw >> i & 1u)
            b |= 1u << panel.btn[i];
    fm1_in.buttons = b;
    for (i = 0; i < NB; i++)                        /* plat_fm1.c plat_buttons: what the X0X UI gets */
        if (b & (1u << panel.btn[i])) {
            if (clip_grid_mode && panel.btn[i] <= FM1_BTN_OCT_UP)
                continue;                           /* APC navigation: no X0X page or octave action */
            if (clip_grid_mode && (i == B_SEL || i == B_ENV || i == B_ARP || i == B_LFO))
                continue;                           /* SCALE, CHORD, ARP, NOTE REPEAT: the clip keys */
            out |= 1u << i;
        }
    held_btn = out;
    fm1_in.frames = 1000u;
    clip_on = clip_grid_mode;      /* the host's arrows (smk_arrows.h) route as in clip mode */
}
EXPORT("sim_clip") int sim_clip(void) { return clip_grid_mode; }
/* LOOP.Y Flow 1.0.19: in Loopy mode SCALE, CHORD and ARP are lit while they're on (bits 0-2), as the board's own
 * plat_leds (plat_fm1.c) lights them; the host's plat_leds has only the X0X UI's lights. -1 outside Loopy mode. */
EXPORT("sim_ck_on") int sim_ck_on(void) { return clip_grid_mode ? (int)smk_ck_stage_on() : -1; }
EXPORT("sim_knobs_owned") int sim_knobs_owned(void) { return smk_ck_knobs_owned(); }
EXPORT("sim_kbank_lit") int sim_kbank_lit(void) { return smk_kbank_lit(); }
EXPORT("sim_fbank") int sim_fbank_get(void) { return sim_fbank; }
EXPORT("sim_xbtn") void sim_xbtn(int b, int down)          /* 0 KNOB BANK, 1 FADER BANK, 2 <, 3 > */
{
    if ((unsigned)b > 3u) return;
    if (down) sim_extra_btn |= 1u << b; else sim_extra_btn &= ~(1u << b);
    if (b >= 2) {
        if (down) arrows_held |= 1u << (b - 2); else arrows_held &= ~(1u << (b - 2));
    }
}
static void sim_fader_bank(void)                            /* FADER BANK, each frame (main_fm1.c smk_faders) */
{
    static uint32_t held;
    uint32_t down = (sim_extra_btn >> 1) & 1u, tap = tzr_fbank_tap(down, held);
    held = down;
    if (!tap)
        return;
    sim_fbank ^= 1u;
    if (clip_grid_mode || X0X_TZR_NOSOUND) {
        say(sim_fbank ? "FADERS: CC 28-31" : "FADERS: CC 24-27", 0);
        tzr_fader_bank = sim_fbank;
        tzr_toast_set(TZR_TOAST_MAP, 0u, 0u, 0u, sim_fbank);
    } else {                                               /* as main_fm1.c smk_faders says it */
        char names[28], *q = put_s(names, "FADERS: ");
        uint32_t i;
        if (sim_fbank) put_s(put_s(q, part_s(part_at(4))), " REV DLY FILTER");
        else for (i = 0; i < 4u; i++) {
            if (i) q = put_s(q, " ");
            q = put_s(q, part_s(part_at((int)i)));
        }
        say(names, 0);
    }
}
EXPORT("sim_pad_drums") int sim_pad_drums(void) { return tzr_drums_on(); }
/* a knob: K1..K8 = 0..7, d detents. Clip mode with no menu: the clip code takes it (the CCs); else the UI. */
EXPORT("sim_knob") void sim_knob(int k, int d)
{
    if ((unsigned)k >= 8u || !d) return;
    if (smk_ck_knobs_owned()) {
        fm1_in.enc_steps[k] += (int16_t)d;
        return;
    }
    if (k) enc_acc[k - 1] += d;
}
EXPORT("sim_key") void sim_key(int k, int down, int vel)  /* a keybed key (0..26 = F3..G5) */
{
    if ((unsigned)k >= NKEYS) return;
    vel = vel < 1 ? 1 : vel > 127 ? 127 : vel;
    key_velocity[k] = (uint8_t)vel;
    fm1_in.key_vel[k + SMK_KEY_F3] = (uint8_t)vel;
    if (down) {
        held_keys |= 1u << k;
        fm1_in.keys |= (uint64_t)1u << (k + SMK_KEY_F3);
    } else {
        held_keys &= ~(1u << k);
        fm1_in.keys &= ~((uint64_t)1u << (k + SMK_KEY_F3));
    }
}
static const int SIM_WHITE_K[16] = {0, 2, 4, 6, 7, 9, 11, 12, 14, 16, 18, 19, 21, 23, 24, 26};
EXPORT("sim_pad") void sim_pad(int i, int down, int vel)  /* pad i (0-7 top row): main_fm1.c smk_frame */
{
    uint32_t bit;
    if ((unsigned)i >= 16u) return;
    vel = vel < 1 ? 1 : vel > 127 ? 127 : vel;
    bit = 1u << SIM_WHITE_K[i];
    fm1_in.pad_vel[i] = (uint8_t)vel;
    fm1_in.pad_press[i] = 0;                               /* (a drag on the page presses: sim_pad_press) */
    if (down) fm1_in.pad_hits |= (uint16_t)(1u << i);
    if (down) fm1_in.pnotes |= bit; else fm1_in.pnotes &= ~bit;
    if (!down && sim_pad_hit[i]) {                         /* a clip pad's release (also after a switch to the drums) */
        sim_pad_hit[i] = 0;
        apc_note(sim_pad_note[i], 0u);
    }
    if (clip_grid_mode && !tzr_loopy_drums) {               /* a pad sends its clip's APC40 note */
        if (down) {
            uint8_t logical = smk_apc40_logical_pad_for_physical((uint8_t)i);
            uint8_t note = smk_apc40_note_for_pad_view(apc_cols, apc_rows, apc_origin_col, apc_origin_row,
                                                        apc_view, logical);
            if (note != 0xFFu && apc_led_velocity[note] != 0u) {
                sim_pad_note[i] = note;
                sim_pad_hit[i] = 1;
                apc_note(note, (uint32_t)vel);
            }
        }
        return;
    }
    if (tzr_drums_on())                                     /* PADS: DRUMS: tzr_pad_drum_frame plays it (1.0.10: in Loopy too) */
        return;
    key_velocity[SIM_WHITE_K[i]] = (uint8_t)vel;           /* outside clip mode a pad is its white key */
    if (down) held_keys |= 1u << SIM_WHITE_K[i]; else held_keys &= ~(1u << SIM_WHITE_K[i]);
}
EXPORT("sim_pad_press") void sim_pad_press(int i, int p)   /* a held pad's pressure 0..127 (smk_input.h pad_press) */
{
    if ((unsigned)i >= 16u || !(fm1_in.pnotes >> SIM_WHITE_K[i] & 1u)) return;
    fm1_in.pad_press[i] = (uint8_t)(p < 0 ? 0 : p > 127 ? 127 : p);
}
EXPORT("sim_fader") void sim_fader(int f, int v)           /* clip mode: CC 24-27 / 28-31 on channel 16 */
{
    uint8_t cc;
    if ((unsigned)f >= 4u) return;
    v = v < 0 ? 0 : v > 127 ? 127 : v;
    fm1_in.fader[f] = (uint8_t)v;
    if (!clip_grid_mode && !X0X_TZR_NOSOUND) return;     /* (1.0.11: the MIDI package's faders send CCs in the drum machine too) */
    tzr_fader_val[f] = (uint8_t)v;
    cc = (uint8_t)((sim_fbank ? 28u : 24u) + (uint32_t)f);
    tzr_fader_bank = sim_fbank;
    apc_out(0xBu | (uint32_t)TZR_CC_STATUS << 8 | (uint32_t)cc << 16 | (uint32_t)v << 24);
    tzr_toast_set(TZR_TOAST_FADER, (uint8_t)f, cc, (uint8_t)v, sim_fbank);
}
EXPORT("sim_apc_in") void sim_apc_in(int s, int d1, int d2)  /* Loopy (the page) to LOOP.Y Control, as usb.c */
{
    uint32_t cin = (uint32_t)s >= 0xF0 ? 0x0F : (uint32_t)s >> 4;
    uint32_t pkt = cin | (uint32_t)s << 8 | (uint32_t)d1 << 16 | (uint32_t)d2 << 24;
    smk_apc_host_seen();
    if ((cin == 8u || cin == 9u || cin == 0xBu) && smk_apc_usb_event(pkt))
        return;
    host_midi_put(pkt);
}
EXPORT("sim_ctl_take") uint32_t sim_ctl_take(void) { return sim_ctl_r != sim_ctl_w ? sim_ctl_q[sim_ctl_r++ & 1023u] : 0u; }
EXPORT("sim_padled") const uint32_t *sim_padled(void) { return (const uint32_t *)padled_rgb; }
EXPORT("sim_padled_n") int sim_padled_n(void) { return (int)sizeof padled_rgb; }
/* the board's main loop for ms milliseconds: its input, the clip keybed, the app, the USB tick; then the pads */
EXPORT("sim_tick") void sim_tick(uint32_t ms)
{
    while (ms--) {
        sim_sync_in();
        smk_clip_mode_poll();
        ck_knob1();
        run_ms(1);
        smk_apc_usb_tick();
        smk_ck_poll();
        if (!(now_ms & 15u)) {                      /* each frame, as main_fm1.c smk_frame */
            (void)smk_clip_map_refresh();
            sim_oct_view();
            sim_fader_bank();
        }
        tzr_pad_drum_frame((uint32_t)(!clip_grid_mode || tzr_loopy_drums));   /* (1.0.11: each main loop pass, smk_pad_poll) */
    }
    if (tzr_drums_on())
        tzr_pad_drum_leds();
    else
        smk_pads();
}
/* the boot screen (main_fm1.c): the flower's first frame and the text, then its frames (gfx.c tzr_flower_frame) for
 * about 1.2 s, then a black screen and the UI */
EXPORT("sim_boot_screen") void sim_boot_screen(void) { lcd_fill(0, 0, 240, 240, C_BLACK); draw_boot_screen(0); }
EXPORT("sim_boot_frame") void sim_boot_frame(uint32_t t) { tzr_flower_frame(t); }
EXPORT("sim_boot_end") void sim_boot_end(void) { lcd_fill(0, 0, 240, 240, C_BLACK); ui_init(); }
#ifdef TZR_MOCK
/* ---- design examples (not firmware): drawn over the real screen with the firmware's fonts and colours ---- */
static void mk_pill(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t fill, const felucca_font_t *f, const char *t,
                    uint16_t ink)
{
    rbox(x, y, w, h, h / 2, fill);
    text_c(x + w / 2, vc(f, y, h), f, t, ink);
}
/* the drum screen's top bar: the part as a coral pill, the pattern, the pads' mode; the tempo, play, REC, the clock */
EXPORT("mock_drum_header") void mock_drum_header(int pads)
{
    char t[24];
    int32_t x;
    cv_begin(240, HDR_H, TZR_BG);
    cv_rect(0, HDR_H - 1, 240, 1, TZR_LINE);
    x = tw(&FONT_S, "DRUM MACHINE") + 14;
    mk_pill(3, 2, x, 15, TZR_CORAL, &FONT_S, "DRUM MACHINE", C_BLACK);
    x += 7;
    mk_pill(x, 2, 26, 15, TZR_BAND, &FONT_S, "P1", TZR_TXT);
    x += 32;
    cv_text(x, vc(&FONT_T, 2, 15), &FONT_T, pads ? "PADS: DRUMS" : "STEPS", pads ? RGB(255, 210, 63) : TZR_MUTED);
    put_i(t, 110);
    text_r(203, vc(&FONT_B, 1, 17), &FONT_B, t, TZR_TXT);
    cv_text(206, vc(&FONT_T, 2, 15), &FONT_T, "EXT", TZR_CORAL);
    play_icon(228, 5, TZR_TEAL);
    cv_blit(0, 0);
}
/* the drum screen's bottom panel: the knob page as rings, then what goes out as MIDI */
EXPORT("mock_drum_panel") void mock_drum_panel(void)
{
    static const char *const NAME[4] = {"LENGTH", "RATE", "SWING", "SHIFT"};
    static const char *const VAL[4] = {"16", "1/16", "54%", "0"};
    static const uint8_t FILL[4] = {100, 40, 54, 0};
    int32_t k;
    cv_begin(240, 82, TZR_BG);
    cv_rect(0, 0, 240, 1, TZR_LINE);
    cv_text(6, vc(&FONT_T, 3, 11), &FONT_T, "SEQUENCE", TZR_GREY);
    text_r(234, vc(&FONT_T, 3, 11), &FONT_T, "PAGE 1/3", TZR_MUTED);
    rbox(3, 15, 234, 41, 7, TZR_BAND);
    rframe(3, 15, 234, 41, 7, TZR_BAND_LINE);
    for (k = 0; k < 4; k++) {
        float cx = 24.0f + 58.0f * (float)k, cy = 31.0f;
        tzr_ring(cx, cy, 9.0f, 3.0f, TZR_LINE, 256u, 1.0f, 0u);
        if (FILL[k])
            tzr_ring(cx, cy, 9.0f, 3.0f, TZR_CORAL, 256u, (float)FILL[k] / 100.0f, 0u);
        cv_text((int32_t)cx + 14, vc(&FONT_T, 21, 9), &FONT_T, NAME[k], TZR_GREY);
        cv_text((int32_t)cx + 14, vc(&FONT_S, 30, 12), &FONT_S, VAL[k], TZR_TXT);
    }
    rbox(3, 60, 234, 19, 7, RGB(12, 15, 22));                /* MIDI out: the last notes */
    cv_text(9, vc(&FONT_T, 60, 19), &FONT_T, "MIDI OUT", TZR_MUTED);
    cv_text(52, vc(&FONT_XS, 60, 19), &FONT_XS, "CH16", TZR_GREY);
    mk_pill(78, 64, 46, 11, RGB(255, 93, 108), &FONT_T, "BD 36 100", C_BLACK);
    mk_pill(128, 64, 44, 11, RGB(255, 154, 61), &FONT_T, "SD 38 88", C_BLACK);
    mk_pill(176, 64, 44, 11, TZR_BLUE, &FONT_T, "CH 42 70", C_BLACK);
    cv_blit(0, KNOB_Y);
}
/* the Loopy screen's bottom panel (style 1, the keybed) with a line of what goes out as MIDI */
EXPORT("mock_loopy_panel") void mock_loopy_panel(void)
{
    uint16_t kb[CK_NKEY];
    uint32_t k;
    static const uint8_t LIT[] = {5, 9, 12, 26};
    cv_begin(240, 82, TZR_BG);
    cv_rect(0, 0, 240, 1, TZR_LINE);
    k = (uint32_t)cv_text(6, vc(&FONT_S, 2, 14), &FONT_S, "C MAJOR", CK_MODE_C[0]);
    cv_text((int32_t)k + 8, vc(&FONT_S, 2, 14), &FONT_S, "Fadd9", CK_MODE_C[1]);
    text_r(234, vc(&FONT_T, 2, 14), &FONT_T, "CH 2  OCT 0", TZR_GREY);
    for (k = 0; k < CK_NKEY; k++)
        kb[k] = CK_BLK(k) ? (k < 12u ? RGB(150, 88, 28) : RGB(118, 122, 136)) : (k < 12u ? RGB(255, 205, 150) : RGB(236, 234, 228));
    for (k = 0; k < sizeof LIT; k++)
        kb[LIT[k]] = TZR_CORAL;
    ck_kbd(9, 17, 10, 31, CK_NKEY, kb);
    for (k = 0; k < CK_NKEY; k += 12u)
        cv_rect(ck_key_x(k, 9, 10) + 2, 50, 5, 2, CK_MODE_C[0]);
    rbox(3, 53, 234, 12, 6, RGB(12, 15, 22));               /* MIDI out */
    cv_text(9, vc(&FONT_T, 53, 12), &FONT_T, "MIDI OUT", TZR_MUTED);
    cv_text(52, vc(&FONT_T, 53, 12), &FONT_T, "CH2  F3 A3 C4 D5  V100", TZR_CORAL);
    text_r(232, vc(&FONT_T, 53, 12), &FONT_T, "CC104 69", TZR_BLUE);
    {
        static const char *const P[4] = {"SCALE", "CHORD", "ARP", "LATCH"};
        int32_t i;
        for (i = 0; i < 4; i++) {
            uint16_t c = i < 3 ? CK_MODE_C[i] : C_AMB;
            int on = i < 2;
            rbox(5 + i * 45, 68, 42, 13, 6, on ? c : TZR_BAND);
            text_c(5 + i * 45 + 21, vc(&FONT_T, 68, 13), &FONT_T, P[i], on ? C_BLACK : dim(c, 12));
        }
    }
    cv_blit(0, KNOB_Y);
}
/* a MIDI monitor page: the last messages out and in, with the port, the channel and the data */
EXPORT("mock_midi_page") void mock_midi_page(void)
{
    static const char *const ROW[8][4] = {
        {"OUT", "DRUMS", "CH16", "NOTE BD 36   VEL 100"}, {"OUT", "DRUMS", "CH16", "NOTE SD 38   VEL 88"},
        {"OUT", "CTRL", "CH2", "NOTE C4 60   VEL 96"}, {"OUT", "CTRL", "CH16", "CC 104 = 69  (K3)"},
        {"OUT", "CTRL", "CH1", "NOTE 32  CLIP R1 C1"}, {"IN", "CTRL", "", "CLOCK 110 BPM  START"},
        {"IN", "CTRL", "CH1", "LED 32 = 5  RED BLINK"}, {"OUT", "DRUMS", "CH16", "NOTE CH 42   VEL 70"}};
    int32_t r;
    cv_begin(240, 2 * BAND_H, TZR_BG);
    cv_text(6, vc(&FONT_S, 2, 14), &FONT_S, "MIDI MONITOR", TZR_TXT);
    text_r(234, vc(&FONT_T, 2, 14), &FONT_T, "NEWEST FIRST", TZR_MUTED);
    for (r = 0; r < 8; r++) {
        int32_t y = 19 + r * 14, in = ROW[r][0][0] == 'I';
        if (!(r & 1))
            cv_rect(3, y, 234, 14, RGB(14, 17, 25));
        mk_pill(5, y + 2, 26, 10, in ? TZR_TEAL : TZR_CORAL, &FONT_T, ROW[r][0], C_BLACK);
        cv_text(36, vc(&FONT_T, y, 14), &FONT_T, ROW[r][1], TZR_GREY);
        cv_text(70, vc(&FONT_T, y, 14), &FONT_T, ROW[r][2], TZR_MUTED);
        cv_text(96, vc(&FONT_T, y, 14), &FONT_T, ROW[r][3], TZR_TXT);
    }
    cv_blit(0, MAIN_Y);
}
#endif
/* the board's start: LOOP.Y Flow starts in Loopy mode (main_fm1.c, after ui_init) */
EXPORT("sim_start") void sim_start(void) { smk_clip_set(1u); }
#if X0X_TZR_SCREEN
/* LOOP.Y Flow 1.0.17: the screen version (firmware/src/app/tzr_screen.h): the viewer's words, and the main loop and
 * one USB batch of ep1_tx, its packets in sim_scr_ep (tests: screen_e2e_test.mjs) */
static uint8_t sim_scr_ep_buf[64];
EXPORT("sim_scr_cmd") void sim_scr_cmd(int op, int arg, int mode, int flags) { tzr_scr_cmd((uint8_t)op, (uint8_t)arg, (uint8_t)mode, (uint8_t)flags); }
EXPORT("sim_scr_pump") int sim_scr_pump(uint32_t now) { tzr_scr_poll(now, TZR_VERSION); return (int)tzr_scr_take(sim_scr_ep_buf, 0); }
EXPORT("sim_scr_ep") uint8_t *sim_scr_ep(void) { return sim_scr_ep_buf; }
#endif
EXPORT("sim_pad_cell") int sim_pad_cell(int i)            /* the Loopy cell (APC note) of pad i, or 255 */
{
    if ((unsigned)i >= 16u) return 255;
    return smk_apc40_note_for_pad_view(apc_cols, apc_rows, apc_origin_col, apc_origin_row, apc_view,
                                       smk_apc40_logical_pad_for_physical((uint8_t)i));
}
#endif
