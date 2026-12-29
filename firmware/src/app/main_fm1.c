/* SPDX-License-Identifier: GPL-3.0-only
 * Boot, audio ISR and main loop adapted from Felucca's main.c / audio.c, Copyright (C) 2026
 * Leo Kuroshita (@kurogedelic), Hugelton Instruments. */
/* X0X on the FM-1: boot (WDT first, boot-loop guard, guards), LCD, input (TIMER5 10 kHz),
 * audio (ALNK0), USB; then the main loop: UI at ~60 frames/s, input polled in between. */
extern uint32_t _data_start[], _data_end[], _data_load[], _bss_start[], _bss_end[];
extern uint32_t _xpool_start[], _xpool_end[];
extern uint32_t _pool_start[], _pool_end[], _rt_start[], _rt_end[], _rt_load[], _c1_start[], _c1_end[], _c1_load[];

/* --------------------------------------------------------------- audio --- */
/* X0X: 512-frame halves (11.6 ms; Felucca 256). The render runs inside the DMA's deadline, and a
 * busy pattern averaging ~80 % ran over it about one half in 300 (a heavy step): a dropped half.
 * Twice the half averages a heavy step over twice the time, for one more half of latency. */
#define HALF_FRAMES 512u                    /* I2S half buffer: 11.6 ms at 44.1 kHz */
#define HALF_WORDS (HALF_FRAMES * 2u)
#define REND_FRAMES 256u                    /* engine_render's most per call */
#if FELUCCA_UAC
_Static_assert(REND_FRAMES == UA_HALF, "usb.c sizes the USB audio ring band for this block");
#endif
static int32_t abuf[2u * HALF_WORDS] __attribute__((aligned(4)));

#define DBG_MAGIC 0x44424731u                       /* "DBG1": read with `fm1t memr` */
struct x0x_dbg {
    uint32_t magic, halves, max_us, nested, in_audio, late, timer_irqs, ui_frames;
    uint32_t last_us, cpu_q8, boots, stage;
    uint32_t crash_seen;                            /* the crash count already reported at a boot */
} x0x_dbg __attribute__((section(".noinit")));
static uint8_t safe_mode;
#if X0X_DEBUG
/* development: the slowest block since boot, taken apart (read over USB: tools/fm1_debug.py) */
extern volatile uint32_t eng_dbg_wait, eng_dbg_nsub;
static volatile uint32_t dbg_tmr;                   /* 24 MHz ticks of TIMER5 nested in the render */
struct x0x_worst_s {
    uint32_t magic, us, wait, tmr, nsub, half_no, over90, over100, blocks, late_in;
} x0x_worst;
#endif                           /* two failed boots: no audio, USB on (safe_main) */

static void render_block(int32_t *o)                /* ALNK0: one half, measured */
{
    uint32_t t0 = fm1_ticks(), us, budget = HALF_FRAMES * 1000000u / FS;
    x0x_dbg.in_audio = 1;
#if FELUCCA_UAC
    uac_render_start();
#endif
    {
        uint32_t k;
        for (k = 0; k < HALF_FRAMES; k += REND_FRAMES) {
#if X0X_DIAG_STATE_TRACE
            engine_diag_render_offset = k;
#endif
            engine_render(o + 2u * k, REND_FRAMES);
#if FELUCCA_UAC
            uac_tap(o + 2u * k, REND_FRAMES);       /* the USB audio input: the same master output */
#endif
            engine_volume(o + 2u * k, REND_FRAMES);     /* USB AUDIO FULL: the MASTER knob after the tap */
#if FELUCCA_UAC
            uac_out_mix(o + 2u * k, REND_FRAMES);   /* USB audio from the host, after the tap and MASTER */
#endif
        }
    }
#if X0X_DIAG_STATE_TRACE
    engine_diag_half(x0x_dbg.halves, x0x_dbg.late);
#endif
    us = (fm1_ticks() - t0) / FM1_TICKS_PER_US;
#if X0X_LCD_TRACE
    lcd_trace_record(LCD_T_AUDIO, us);
#endif
#if X0X_DEBUG
    x0x_worst.magic = 0x57525354u;                  /* "WRST" */
    x0x_worst.blocks++;
    if (us * 100u > budget * 90u)
        x0x_worst.over90++;
    if (us > budget)
        x0x_worst.over100++;
    if (us > x0x_worst.us) {
        x0x_worst.us = us;
        x0x_worst.wait = eng_dbg_wait;
        x0x_worst.tmr = dbg_tmr;
        x0x_worst.nsub = eng_dbg_nsub;
        x0x_worst.half_no = x0x_dbg.halves;
    }
    eng_dbg_wait = eng_dbg_nsub = 0;
    dbg_tmr = 0;
#endif
    x0x_dbg.cpu_q8 = (x0x_dbg.cpu_q8 * 15u + (us * 256u) / budget) / 16u;
    audio_cpu_pct = (x0x_dbg.cpu_q8 * 100u) >> 8;
    if (us * 100u / budget > audio_peak_pct)
        audio_peak_pct = us * 100u / budget;        /* the PERF screen's peak (read and reset) */
    engine_load(us * 100u / budget, HALF_FRAMES);
    x0x_dbg.halves++;
    x0x_dbg.last_us = us;
    if (us > x0x_dbg.max_us)
        x0x_dbg.max_us = us;
    x0x_dbg.in_audio = 0;
}

void fm1_alnk0_irq(void)                            /* via isr_alnk0 (hal/fm1_isr.S) */
{
    uint8_t p = fm1_audio_pending();
    fm1_audio_ack_aux(p);
    if (p & FM1_AUDIO_HALF) {
        uint32_t half = fm1_audio_free_half();
        render_block(&abuf[half * HALF_WORDS]);
        fm1_audio_ack_half();
        if (fm1_audio_free_half() != half) {
#if X0X_DEBUG
            x0x_worst.late_in++;
#endif
            x0x_dbg.late++;                         /* the DMA moved on while we rendered */
            audio_xruns++;
        }
    }
}
extern void isr_alnk0(void);

static void audio_init(void)
{
    uint32_t i;
    for (i = 0; i < 2u * HALF_WORDS; i++)
        abuf[i] = 0;
    fm1_audio_init(abuf, HALF_WORDS, isr_alnk0, 3);
}

static void audio_silence(void)                     /* IRQs off (flash erase): the DMA would loop stale audio */
{
    uint32_t i;
    for (i = 0; i < sizeof abuf / sizeof abuf[0]; i++)
        abuf[i] = 0;
}

/* ------------------------------------------------------------ timer --- */
static uint8_t usb_due;
void fm1_timer5_irq(void)
{
    static uint32_t sub;
#if X0X_LCD_TRACE
    uint32_t lcd_t5_started = fm1_ticks();
#endif
#if X0X_DEBUG
    uint32_t tt0 = fm1_ticks();
#endif
    fm1_timer5_ack();
#if X0X_BLE
    fm1_t5w_begin();                                /* test 22: who changes this frame */
#endif
    x0x_dbg.timer_irqs++;
    if (x0x_dbg.in_audio)
        x0x_dbg.nested++;
    fm1_input_tick();
#if X0X_TRS_OUT
    smk_trs_tick();                                 /* Tzr Flows: the TRS jack's MIDI OUT, one byte a tick */
#endif
#if X0X_LCD_TRACE && BOARD_SMK37
    lcd_trace_input_tick(fm1_in.keys, fm1_in.notes, mi_w);
#endif
#if X0X_BLE
    fm1_t5w_check(1u, fm1_ms);
#endif
    /* 2 kHz: all USB SIE traffic lives here. This ISR now nests into the audio render (so the key
     * matrix keeps its rhythm, below); USB shares the MIDI queues with the audio ISR, so a poll that
     * falls inside the render waits for the first tick outside it, as it did before the nesting. */
    if (sub % 5u == 0u) {
        usb_due = 1;
#if FELUCCA_UAC
        /* the USB audio stream cannot wait for the render (one packet per 1 ms frame, a render takes
         * up to ~11.6 ms): it runs nested too. It touches only EP4 (INDEX is set on every access) and
         * the consumer side of its ring, and usb_poll never runs nested, so the two never interleave */
        if (x0x_dbg.in_audio)
            uac_service();
#endif
    }
    if (usb_due && !x0x_dbg.in_audio) {
        usb_due = 0;
        usb_poll();
#if X0X_TRS
        uart_midi_poll();                           /* the TRS jack: same context, same queue */
#endif
#if X0X_BLE
        fm1_t5w_check(2u, fm1_ms);
        ble_service();                              /* Bluetooth MIDI: same context, same queue */
        fm1_t5w_check(3u, fm1_ms);
#endif
    }
    if (++sub == 10u)
        sub = 0;
    {
        static uint32_t last, acc;
        uint32_t now = fm1_ticks();
        acc += now - last;
        last = now;
        while (acc >= 1000u * FM1_TICKS_PER_US) {
            acc -= 1000u * FM1_TICKS_PER_US;
            fm1_ms++;
        }
    }
#if X0X_BLE
    fm1_t5w_check(4u, fm1_ms);
    fm1_t5w_end(fm1_ms);
#endif
#if X0X_DEBUG
    if (x0x_dbg.in_audio)
        dbg_tmr += fm1_ticks() - tt0;
#endif
#if X0X_LCD_TRACE
    lcd_trace_record(LCD_T_TIMER5, (fm1_ticks() - lcd_t5_started) / FM1_TICKS_PER_US);
#endif
}
extern void isr_timer5(void);

#if BOARD_SMK37
#include "app/smk_apc40.h"
#include "app/tzr_brand.h"        /* LOOP.Y Flow */
#include "app/apc40_lcd565.h"   /* APC40_LCD565[128]: the LCD clip colours (tools/apc_pad_colors.py) */
#include "app/apc40_lcd_idle.h"   /* APC40_LCD_IDLE565: the LCD idle clip squares (CLP-05) */
#include "app/smk_clip_colour.h"
#if X0X_DEV_PADCAL                      /* dev builds only: a release build has no pad calibration */
#include "app/smk_padcal.h"      /* the pad calibration (CLP-79) */
#include "app/apc40_pad_gamma.h"     /* its start rule (tools/apc_pad_colors.py --gamma-h) */
#include "app/apc40_pad_names.h"     /* the entry names (tools/apc_pad_colors.py --names-h) */
static smk_padcal_t padcal;           /* in .bss: RAM only, no settings byte, no flash save */
static uint32_t padcal_btn, padcal_pads, padcal_sig;   /* the last frame: buttons, pads (edges), LCD */
uint8_t smk_padcal_on(void) { return padcal.on; }
#endif
/* ------------------------------------------------------------ SMK-37 Pro --- */
/* What the SMK-37 Pro has beyond the FM-1's panel (smk_input.h), after the UI (ui.c) in this unity build.
 * The pads: the 16 white keys' lights (plat_fm1.c plat_leds) in the colour of the part on screen, lit half
 * bright, dim an eighth, else dark; sent between LCD transfers (lcd.c padled_flush). */
static volatile uint8_t clip_grid_mode;   /* APC40 mkII compatibility; KNOB BANK hold toggles (LOOP.Y Flow) */
volatile uint8_t tzr_loopy_drums;         /* LOOP.Y Flow 1.0.10: Loopy mode's PADS: DRUMS (a FADER BANK hold, tzr_fbank_tap) */
/* LOOP.Y Flow: the knob bank of clip mode. A (0): knobs 1-8 CC 110-117, B (1): CC 102-109, on channel 16 (1.0.12:
 * swapped, tzr_loopy_screen.h TZR_KNOB_CC0)
 * (tzr_knob_cc). A short KNOB BANK press in clip mode toggles it; the KNOB BANK light is on in bank B
 * (plat_fm1.c plat_leds). */
static uint8_t smk_kbank;
/* LOOP.Y Flow: GLO > KEYS + SCREEN > IDLE PADS, 0-8 (ui.c R_IDLEPADS): how bright an idle clip pad glows
 * (smk_pads, smk_clip_colour.h smk_clip_pad_glow). 8 = a lit pad, 4 = half of it, 0 = dark. Not saved: each
 * power-on starts at 2 (1.0.3: 4, 1.0.7: 3, 1.0.15: 2, owner 19.12.2026). */
volatile uint8_t tzr_idle_pads = 2u;
uint8_t smk_kbank_lit(void) { return (uint8_t)(clip_grid_mode && smk_kbank); }
static volatile uint8_t apc_host_on;      /* bit 0 USB, bit 1 Bluetooth: APC handshake on that input */
/* attempt 30: what clip mode sends to the APC40 host goes to USB and to a Bluetooth MIDI connection
 * (Loopy Pro on the BLE port). ble_out has one producer (the audio ISR): IRQs off around it here. */
static void apc_out(uint32_t pkt)
{
    uint32_t f = irq_save();
    midi_out_event(pkt);
#if X0X_BLE
    ble_out(pkt);
#endif
    irq_restore(f);
}
static void apc_note(uint32_t note, uint32_t vel)
{
    uint32_t on = vel != 0u;
    apc_out((on ? 0x09u : 0x08u) | (on ? 0x90u : 0x80u) << 8 | (note & 0x7Fu) << 16 | (on ? vel : 0x7Fu) << 24);
}
#include "app/smk_clip_keys.h"
#include "app/smk_arrows.h"
#include "app/original_sound.h"
static volatile uint8_t ck_start_req;   /* (set in an interrupt; smk_ck_poll clears it) */
void smk_ck_midi_stop(void);            /* all notes off: ck_t off_req (in the pool) */
static uint8_t knob_bank_prev;
static uint32_t clip_pad_keys;
static uint8_t clip_pad_note[SMK_APC40_PAD_COUNT], clip_pad_active;
static volatile uint8_t apc_led_velocity[SMK_APC40_CLIP_COUNT];
static volatile uint8_t apc_cell_flags[SMK_APC40_CLIP_COUNT];   /* off pending, queued */
static volatile uint8_t apc_led_channel[SMK_APC40_CLIP_COUNT];
static volatile uint8_t apc_cell_tick[SMK_APC40_CLIP_COUNT];    /* 16 ms ticks */
/* LOOP.Y Flow 1.0.1: in clip mode the knobs and faders send CCs that the APC40 mkII does not use, on channel 16,
 * so Loopy maps none of them by itself and MIDI Learn ties each to what you choose. Knobs: absolute 0-127,
 * bank A CC 110-117, bank B (KNOB BANK tap) CC 102-109 (1.0.12: swapped). Faders: bank A CC 24-27, bank B (FADER
 * BANK) CC 28-31. */
#define TZR_CC_STATUS 0xBFu                         /* control change, channel 16 */
static uint8_t tzr_knob_val[2][8] = {{64, 64, 64, 64, 64, 64, 64, 64}, {64, 64, 64, 64, 64, 64, 64, 64}};
#include "app/tzr_knob_sens.h"    /* (here: the host tests cut this part of the file) */
/* LOOP.Y Flow 1.0.12: GLO > KEYS + SCREEN > KNOB SENS (ui.c R_KNOBSENS, tzr_knob_sens.h): FINE, NORMAL, FAST or
 * MAX. Not saved: each power-on starts at FAST. tzr_knob_cc keeps each knob's last detent time and its quick run. */
volatile uint8_t tzr_knob_sens = TZR_KSENS_FAST;
static uint32_t tzr_knob_t[8];
static uint8_t tzr_knob_run[8];
static volatile uint8_t apc_play_feedback, apc_record_feedback;
static volatile uint32_t apc_clock_count, apc_clock_last_ms, apc_clock_period_ms;
static volatile uint8_t apc_clock_seen;
/* LOOP.Y Flow: the Loopy screen (app/tzr_loopy_screen.h). Loopy's clock pulses since power-on; the pulse where the
 * loop starts (MIDI Start, Song Position, or a first recording); the loop's length, measured from the first
 * recording in whole bars (0: not yet); the recording now (a red, blinking clip: tzr_rec_track); the CC toast
 * and map; the keys' channel and the faders as the map shows them. */
#include "app/tzr_loopy_screen.h"
static uint8_t was_on;   /* 0: the next smk_clip_lcd_draw draws at once */
static volatile uint32_t tzr_ticks, tzr_anchor, tzr_loop_len, tzr_rec_t0, tzr_rec_t1;
/* LOOP.Y Flow 1.0.18: Loopy's transport. Loopy may go on sending clock while it is stopped: after MIDI Stop the
 * bars on the Loopy screen stay where they stopped (tzr_stop_at), Start begins them again from the downbeat, and
 * Continue goes on from where they stopped. */
static volatile uint8_t tzr_run = 1u;
static volatile uint32_t tzr_stop_at;
static volatile uint8_t tzr_rec, tzr_rec_first, tzr_rec_gone;
/* LOOP.Y Flow 1.0.19 (owner, 22.12.2026: a clip with a recording that does not play must show it): bit n: cell n holds a
 * clip. Loopy sends the same darkest shade for an empty slot and for a clip that does not play (BEHAVIOR.md LIM-03), so
 * the keyboard remembers a cell that it saw play or record, until the cell goes dark, a new page comes (a snapshot), the
 * link ends, or a double press on its pad (Loopy deletes the clip). A clip deleted on the iPad keeps the mark until then. */
static volatile uint64_t tzr_has_clip;
static volatile uint8_t tzr_del_note = 0xFFu;          /* the cell of the last double press, and when (ms) */
static volatile uint32_t tzr_del_ms;
#define TZR_DOUBLE_PRESS_MS 400u
static uint8_t tzr_toast, tzr_toast_idx, tzr_toast_cc, tzr_toast_val, tzr_toast_bank, tzr_fader_bank;
static uint8_t tzr_keys_ch = 2u, tzr_fader_val[4];
static uint32_t tzr_toast_until;
volatile uint8_t tzr_loop_bars;   /* GLO > KEYS + SCREEN > LOOP BARS (ui.c): 0 AUTO, 1-5 = 1, 2, 4, 8, 16 bars */
static void tzr_toast_set(uint8_t kind, uint8_t idx, uint8_t cc, uint8_t val, uint8_t bank)
{
    tzr_toast = kind;
    tzr_toast_idx = idx;
    tzr_toast_cc = cc;
    tzr_toast_val = val;
    tzr_toast_bank = bank;
    tzr_toast_until = fm1_ms + (kind == TZR_TOAST_MAP ? 2500u : 1500u);
}   /* (the screen shows it at its next frame, within 64 ms: a fader that moves does not redraw it each scan) */
static uint8_t apc_cols = SMK_APC40_SOURCE_COLS;
static uint8_t apc_rows = 2u;
static uint8_t apc_origin_col, apc_origin_row;
static uint8_t apc_view_has_clips;
static volatile uint8_t apc_layout_locked, apc_layout_pending;
static volatile uint32_t apc_layout_deadline;
static uint8_t apc_view;   /* local 8x2 view of the latched footprint */
static uint64_t apc_burst_mask;   /* cells touched by the current feedback burst */
static uint8_t apc_burst_count;
static volatile uint32_t apc_burst_last_ms;
/* Close the current feedback burst. A page snapshot clears stale cells of the old
 * Loopy page and makes the layout latch again from the new page only. */
static void smk_apc_burst_close(void)
{
    if (!apc_burst_count)
        return;
    if (smk_apc40_burst_finish(apc_led_velocity, apc_led_channel, &apc_burst_mask,
                               &apc_burst_count)) {
        tzr_has_clip = 0u;                         /* 1.0.19: a new page: its clips are not known yet */
        apc_layout_locked = 0u;
        apc_layout_pending = 1u;
        apc_layout_deadline = fm1_ms;
    }
}
#define SMK_APC40_LAYOUT_SETTLE_MS 250u
/* The pad colour of each APC40 velocity: the owner-calibrated table (tools/apc_pad_colors.py --pad-name
 * APC40_PAD_OWNER, from the owner export of 2026-10-17). Dev and release builds use it (BEHAVIOR.md CLP-13). */
#include "app/apc40_pad_owner.h"
/* CLP-18: the link that wrote each clip cell last. Bit n set: Bluetooth wrote cell n last; bit n clear: USB.
 * Bits 40 and 41: the same for the PLAY and REC LED feedback.
 * The last writer owns the cell: when its link ends, the cell clears, and the cells of the other link stay.
 * smk_apc_ble_event sets apc_in_ble while it stores a Bluetooth message (the same interrupt as usb.c). */
#define APC_OWN_PLAY 40u
static uint64_t apc_ble_owned;
static uint8_t apc_in_ble;
static volatile uint8_t apc_link_host;    /* CLP-80: bit 0 USB, bit 1 Bluetooth: its host sent clip feedback */
static void apc_own(uint32_t bit)
{
    apc_link_host |= (uint8_t)(1u << apc_in_ble);   /* CLP-80: this link has a Loopy host */
    apc_ble_owned = (apc_ble_owned & ~((uint64_t)1u << bit)) | (uint64_t)apc_in_ble << bit;
}
/* LOOP.Y Flow 1.0.19: bit n: cell n's own colour is red. Loopy sends a clip that does not play (and an empty slot) as
 * the darkest shade of its colour, and a clip that records as steady red: in a red column, red is also the colour
 * of a clip that plays, so only there a steady red is not a recording (tzr_cell_state, TZR_CELL_HOME_RED). */
static volatile uint64_t tzr_home_red;
static uint8_t tzr_home_flag(uint8_t note)
{
    return (uint8_t)(((tzr_home_red >> note) & 1u) ? TZR_CELL_HOME_RED : 0u);
}
void smk_apc_led_set(uint8_t note, uint8_t type, uint8_t velocity)
{
    if (note >= SMK_APC40_CLIP_COUNT)
        return;
    velocity &= 0x7Fu;
    if (smk_clip_idle_shade(velocity) || tzr_white_idle(velocity)) {    /* 1.0.19: the cell's own colour */
        uint64_t bit = (uint64_t)1u << note;
        if (tzr_red565(APC40_LCD565[tzr_idle_full(velocity)]))
            tzr_home_red |= bit;
        else
            tzr_home_red &= ~bit;
    }
    apc_own(note);
    if (apc_burst_count && fm1_ms - apc_burst_last_ms > SMK_APC40_BURST_GAP_MS)
        smk_apc_burst_close();
    apc_burst_last_ms = fm1_ms;
    smk_apc40_burst_touch(&apc_burst_mask, &apc_burst_count, note);
    if (smk_apc40_cell_event(apc_led_velocity, apc_led_channel, apc_cell_flags, apc_cell_tick,
                             note, (uint8_t)(type & 0x0Fu), velocity, (uint8_t)(fm1_ms >> 4)) &&
        !apc_layout_locked && !apc_layout_pending) {
        /* Let the initial multi-cell feedback burst settle before we infer
         * dimensions. Cue-state updates cannot resize a latched viewport. */
        apc_layout_pending = 1u;
        apc_layout_deadline = fm1_ms + SMK_APC40_LAYOUT_SETTLE_MS;
    }
}
/* Called from the USB receive interrupt for each MIDI event. APC clip and transport
 * feedback is applied here, before the 64-event input queue. A Loopy refresh is
 * about 240 events in one burst; queue overflow dropped some of them, and old
 * colors stayed on the pads. Return 1 when the event must not go to the queue. */
void smk_apc_transport_led_set(uint8_t note, uint8_t velocity);
uint8_t smk_apc_usb_event(uint32_t pkt)
{
    uint8_t st = (uint8_t)(pkt >> 8), d1 = (uint8_t)((pkt >> 16) & 0x7Fu);
    uint8_t d2 = (uint8_t)((pkt >> 24) & 0x7Fu), ty = st & 0xF0u;
    /* Store feedback on either link. Outside clip mode, only a link that completed
     * the APC handshake owns these messages; the other link still plays notes. */
    uint8_t owned = (uint8_t)(clip_grid_mode || (apc_host_on & (1u << apc_in_ble)));
    if (ty == 0xB0u)                    /* attempt 35: APC40 knob LED rings (CC 16-31, 48-63) */
        return (uint8_t)(owned && ((d1 >= 16u && d1 <= 31u) || (d1 >= 48u && d1 <= 63u)));
    if (ty != 0x90u && ty != 0x80u)
        return 0u;
    if (ty == 0x80u)
        d2 = 0u;
    if (d1 < SMK_APC40_CLIP_COUNT) {
        smk_apc_led_set(d1, (uint8_t)(st & 0x0Fu), d2);
        return owned;
    }
    if (smk_apc40_transport_feedback_note(d1)) {
        apc_own(APC_OWN_PLAY + (d1 == SMK_APC40_RECORD_NOTE));   /* CLP-18: bit 40 PLAY, bit 41 REC */
        smk_apc_transport_led_set(d1, d2);
        return owned;
    }
    /* attempt 35: the other APC40 mkII LED notes (track, scene, device and bank buttons, notes 0-98,
     * any channel: blink and pulse rates come on channels 2-16): kept from the sound engine in clip mode */
    if (d1 <= 98u)
        return owned;
    return 0u;
}
#if BOARD_SMK37
/* a76: the inbound recorder (app/smk_inlog.h). usb.c and ble.c give it each APC40 LED message that
 * came in. ble.c also gives it the link and notify edges. */
#include "app/smk_inlog.h"
static smk_inlog_t smk_inlog_g;   /* in .bss: the Elite pool keeps its 8 KiB headroom (the gate) */
void smk_inlog(uint32_t src, uint32_t pkt)
{
    smk_inlog_put(&smk_inlog_g, fm1_ms, src, pkt);
}
static void smk_inlog_w(uint32_t v, uint32_t nb)   /* one word, nb x 7 bits, low bits first */
{
    while (nb--) {
        ed_b(v);
        v >>= 7;
    }
}
/* INLOG 6: the CPU0 main loop copies existing input state without masking IRQs.
 * Only its TIMER5 ISR writes these samples. That ISR completes before the main
 * loop resumes and increments adc_ok or adc_miss before updating inputs. Reject
 * a copy crossed by a tick, at most three times. Copy 176 bytes to the existing
 * call-scoped editor scratch; serialize later, outside the short coherence window.
 * The scratch is not shared with the ISR (x0x.c), and curves are boot-immutable.
 * Latest mux samples are not simultaneous analog measurements. No scan-path work
 * or persistent RAM is added. The 521-byte payload fits the existing ed_out. */
static void smk_pad_inputs_reply(void)
{
    uint8_t *s = ed_smp_buf;
    uint32_t attempt, i, j, ok = 0, miss = 0, frames = 0, now = 0, notes = 0;
    _Static_assert(SMK_NPAD == 16u, "pad snapshot v1 requires 16 pads");
    _Static_assert(176u <= ED_SMP_BUF_SIZE, "pad snapshot fits the call-scoped editor scratch");
    for (attempt = 0; attempt < 3u; attempt++) {
        ok = fm1_in.adc_ok;
        miss = fm1_in.adc_miss;
        frames = fm1_in.frames;
        RING_PUBLISH();
        now = fm1_ms;
        notes = fm1_in.pnotes;
        for (i = 0; i < SMK_NPAD; i++) {
            uint32_t at = i * 10u;
            uint16_t raw = fm1_in.pad_raw[i], base = fm1_in.pad_base[i], peak = fm1_in.pad_peak[i];
            s[at] = (uint8_t)raw;
            s[at + 1u] = (uint8_t)(raw >> 8);
            s[at + 2u] = (uint8_t)base;
            s[at + 3u] = (uint8_t)(base >> 8);
            s[at + 4u] = (uint8_t)peak;
            s[at + 5u] = (uint8_t)(peak >> 8);
            s[at + 6u] = fm1_in.pad_st[i];
            s[at + 7u] = fm1_in.pad_vel[i];
            s[at + 8u] = fm1_in.pad_press[i];
            s[at + 9u] = smk_pad_note[i];
        }
        for (i = 0; i < 8u; i++) {
            uint16_t v = i < 4u ? fm1_in.fad_raw[i] : i < 6u ? fm1_in.wheel[i - 4u]
                                                      : i == 6u ? fm1_in.pedal : fm1_in.batt;
            s[160u + 2u * i] = (uint8_t)v;
            s[161u + 2u * i] = (uint8_t)(v >> 8);
        }
        RING_PUBLISH();
        if (ok == fm1_in.adc_ok && miss == fm1_in.adc_miss && frames == fm1_in.frames)
            break;
    }
    ed_b(6u);
    ed_b(1u);                                      /* schema version */
    ed_b(attempt == 3u);                            /* status: snapshot / busy */
    if (attempt == 3u)
        return;                                    /* no torn/partial measurements */
    ed_b(SMK_NPAD);
    ed_b(smk_pad_grid | (uint32_t)smk_pad_piano << 1);
    ed_b(SMK_PAD_ON);
    ed_b(SMK_PAD_OFF);
    ed_b(SMK_PAD_PEAKN);
    smk_inlog_w(now, 5u);
    smk_inlog_w(frames, 5u);
    smk_inlog_w(ok, 5u);
    smk_inlog_w(miss, 5u);
    smk_inlog_w(notes, 5u);
    for (i = 0; i < 8u; i++)
        smk_inlog_w(s[160u + 2u * i] | (uint32_t)s[161u + 2u * i] << 8, 3u);
    for (i = 0; i < SMK_NPAD; i++) {
        const uint8_t *p = s + i * 10u;
        for (j = 0; j < 3u; j++)                   /* raw, base, peak */
            smk_inlog_w(p[2u * j] | (uint32_t)p[2u * j + 1u] << 8, 3u);
        smk_inlog_w(p[6], 2u);                     /* state */
        ed_b(p[7]);                               /* last velocity */
        ed_b(p[8]);                               /* pressure */
        ed_b(p[9]);                               /* mapped note + 1, or 0 */
        for (j = 0; j < 5u; j++)
            smk_inlog_w(smk_trim_pad[i][j], 3u);    /* active curves, not a flash read */
    }
}
/* The reply of editor command 38 INLOG (editor.c, web/EDITOR_PROTOCOL.md). Arg 1: the pad LED output
 * (lcd.c): the colour to send and the last frame sent. Args 2-5: the pad calibration export (CLP-79).
 * Arg 6: the read-only pad input snapshot. Else: the entries and the stored clip cells. */
static void smk_inlog_reply(uint32_t arg)
{
    uint32_t i;
    if (arg == 6u) {
        smk_pad_inputs_reply();
        return;
    }
#if X0X_DEV_PADCAL
    if (arg - 2u < 128u / SMK_PADCAL_CHUNK) {     /* args 2-5: the pad calibration, 32 entries each (CLP-79) */
        const uint8_t *c = padcal.rgb[(arg - 2u) * SMK_PADCAL_CHUNK];
        ed_b(arg);
        for (i = 0; i < 3u * SMK_PADCAL_CHUNK; i++)     /* R, G, B of each entry, 2 x 7 bits */
            smk_inlog_w(c[i], 2u);
        for (i = 0; i < SMK_PADCAL_CHUNK / 8u; i++)     /* then the ok bits of the 32 entries */
            smk_inlog_w(padcal.ok[(arg - 2u) * (SMK_PADCAL_CHUNK / 8u) + i], 2u);
        smk_inlog_w(padcal.tl, 2u);                  /* the orientation correction */
        return;
    }
#endif
    if (arg == 1u) {
        ed_b(1u);
        ed_b(padled_dirty);
        for (i = 0; i < 2u * PADLED_N; i++)
            smk_inlog_w(i < PADLED_N ? padled_rgb[i] : padled_sent(i - PADLED_N), 4u);
        return;
    }
    ed_b(smk_inlog_g.n);
    smk_inlog_w(fm1_ms, 5u);
    for (i = 0; i < 2u * smk_inlog_g.n; i++)
        smk_inlog_w(smk_inlog_at(&smk_inlog_g, i), 5u);
    for (i = 0; i < 2u * SMK_APC40_CLIP_COUNT; i++)
        ed_b(i < SMK_APC40_CLIP_COUNT ? apc_led_velocity[i] : apc_led_channel[i - SMK_APC40_CLIP_COUNT]);
}
#endif
/* a76: ble.c gives each Bluetooth note and CC here. While notify is off, a note for a clip cell
 * (the pad colours) does not change the cell (BEHAVIOR.md CLP-18). It gets the same answer as
 * before, so X0X does not drop the note. All other messages go to smk_apc_usb_event as before. */
uint8_t smk_apc_ble_event(uint32_t pkt, uint8_t notifying)
{
    uint8_t r;
    if (smk_apc40_ble_colour_unheard(pkt, notifying)) {
        smk_inlog(3u, pkt);
        return (uint8_t)(clip_grid_mode || (apc_host_on & 2u));
    }
    smk_inlog(1u, pkt);
    apc_in_ble = 1u;
    r = smk_apc_usb_event(pkt);
    apc_in_ble = 0u;
    return r;
}
/* MIDI Start: count clock pulses from the downbeat. */
void smk_apc_clock_start(void)
{
    apc_clock_count = 0u;
    tzr_anchor = tzr_ticks;                     /* LOOP.Y Flow: Loopy's loop starts again */
    tzr_run = 1u;                               /* LOOP.Y Flow 1.0.18: and the bars run */
    ck_start_req = 1;
}
/* Called for each incoming MIDI Clock pulse (24 pulses per quarter note). */
void smk_apc_clock_position(uint32_t sixteenths)
{
    apc_clock_count = sixteenths * 6u;   /* the blink phase follows the song position */
    tzr_anchor = tzr_ticks - sixteenths * 6u;   /* LOOP.Y Flow: and the loop position */
    tzr_stop_at = tzr_ticks;                    /* LOOP.Y Flow 1.0.18: stopped, the bars show that position */
}
/* LOOP.Y Flow 1.0.18: MIDI Stop and Continue (engine.c, from the input that owns the clock) */
void smk_apc_clock_stop(void)
{
    if (tzr_run) {
        tzr_stop_at = tzr_ticks;
        tzr_run = 0u;
    }
}
void smk_apc_clock_continue(void)
{
    if (!tzr_run) {
        tzr_anchor += tzr_ticks - tzr_stop_at;  /* the pulses while stopped do not count */
        tzr_run = 1u;
    }
}
void smk_apc_clock_tick(void)
{
    uint32_t now = fm1_ms;
    if (apc_clock_seen) {
        uint32_t interval = now - apc_clock_last_ms;
        if (interval >= 4u && interval <= 250u)
            apc_clock_period_ms = apc_clock_period_ms
                                      ? (apc_clock_period_ms * 3u + interval) / 4u
                                      : interval;
        else if (interval > 250u)
            apc_clock_period_ms = 0u;
    }
    apc_clock_last_ms = now;
    apc_clock_count++;
    tzr_ticks++;
    apc_clock_seen = 1u;
}
static uint8_t smk_apc_led_brightness(uint8_t channel, uint8_t queued)
{
    uint32_t now = fm1_ms, period_ms = apc_clock_period_ms;
    uint8_t clock_mode = (uint8_t)(queued || smk_apc40_is_queued(channel));
    uint8_t phase;
    if (!clock_mode)
        return 255u;
    if (!apc_clock_seen || !period_ms || now - apc_clock_last_ms > 500u)
        return (now / 250u) & 1u ? 0u : 255u;   /* no clock: 250 ms on, 250 ms off (120 BPM beat) */
    /* One cycle per beat (24 ticks), phase-locked to the clock count. MIDI Start
     * resets the count, so the lit half starts on the beat. */
    phase = smk_apc40_beat_phase(apc_clock_count);
    return phase < 128u ? 255u : 0u;   /* half a beat on, half a beat off */
}
void smk_apc_transport_led_set(uint8_t note, uint8_t velocity)
{
    if (note == SMK_APC40_PLAY_NOTE)
        apc_play_feedback = smk_apc40_transport_feedback_on(velocity);
    else if (note == SMK_APC40_RECORD_NOTE)
        apc_record_feedback = smk_apc40_transport_feedback_on(velocity);
}
uint8_t smk_apc_transport_led_state(uint8_t note)
{
    if (note == SMK_APC40_PLAY_NOTE) {
        /* Clock is live when a tick came in the last 500 ms. MIDI Start resets the
         * count (smk_apc_clock_start), so the blink follows the Loopy beat. */
        uint8_t live = (uint8_t)(apc_clock_seen && fm1_ms - apc_clock_last_ms <= 500u);
        return smk_apc40_play_led(apc_play_feedback, live, apc_clock_count);
    }
    if (note == SMK_APC40_RECORD_NOTE)
        return apc_record_feedback;
    return 0u;
}
uint8_t smk_clip_mode_on(void)
{
    return clip_grid_mode;
}
/* Track the handshake by input link. A USB Loopy session must not consume notes
 * arriving from a Bluetooth instrument, or vice versa. */
void smk_apc_host_seen(void)
{
    apc_host_on |= 1u;
}
void smk_apc_ble_host_seen(void) { apc_host_on |= 2u; }
/* CLP-18: clear the clip cells and the PLAY and REC LED feedback of one link (ble 1: those that Bluetooth
 * wrote last, 0: those of USB), and the feedback burst. If a cell stays lit, the latched layout stays, so the pads of the other link do not move,
 * and the next frame draws them. If no cell stays lit, new feedback latches the layout again, and the pad
 * colour store (lcd.c padled_rgb) goes dark. Return 1 if a cell stays lit. */
static uint8_t smk_apc_link_clear(uint8_t ble)
{
    uint32_t i, left = 0u;
    uint64_t m = ble ? apc_ble_owned : ~apc_ble_owned;
    apc_link_host &= (uint8_t)~(1u << ble);       /* CLP-80: this link has no Loopy host now */
    smk_apc40_cells_clear_mask(apc_led_velocity, apc_led_channel, apc_cell_flags, apc_cell_tick, m);
    tzr_has_clip &= ~m;                            /* 1.0.19: the clips that link showed */
    if ((m >> APC_OWN_PLAY) & 1u)
        apc_play_feedback = 0u;
    if ((m >> (APC_OWN_PLAY + 1u)) & 1u)
        apc_record_feedback = 0u;
    apc_burst_mask = 0u;
    apc_burst_count = 0u;
    for (i = 0; i < SMK_APC40_CLIP_COUNT; i++)
        left |= apc_led_velocity[i];
    if (!left) {
        apc_layout_locked = apc_layout_pending = 0u;   /* new feedback latches the layout again */
        for (i = 0; i < PADLED_N; i++)
            padled_rgb[i] = 0u;                    /* the next frame sends dark pads */
        padled_dirty = 1u;
    }
    return (uint8_t)(left != 0u);
}
void smk_apc_host_lost(void)
{
    apc_host_on &= (uint8_t)~1u;
    smk_ck_midi_stop();                              /* clip keys: all notes off (smk_ck_poll) */
    apc_clock_count = apc_clock_last_ms = apc_clock_period_ms = 0u;
    apc_clock_seen = 0u;
    if (!smk_apc_link_clear(0u)) {                   /* CLP-18: only the USB cells, PLAY and REC */
        apc_cols = SMK_APC40_SOURCE_COLS;
        apc_rows = 2u;
        apc_origin_col = apc_origin_row = 0u;
        apc_view_has_clips = 0u;
        apc_view = 0u;
    }
}
/* usb.c usb_poll calls this each poll with the USB link state (configured, not suspended). When the link
 * ends (cable out, the host sleeps), the cells that USB wrote clear (CLP-18). apc_host_on and the notes do
 * not change here. tests/host/smk_clip_usb_clear_test.sh */
void smk_apc_usb_link(uint8_t up)
{
    static uint8_t was;
    if (was && !up)
        (void)smk_apc_link_clear(0u);
    was = up;
}
/* CLP-18: the APC40 mkII introduction with mode 0x40 (generic mode, F0 47 7F 29 60 00 04 40 .. F7) gives the
 * controller back to its own LED control: the LED feedback of that host ends. usb.c (ble 0) and ble.c (ble 1)
 * call this; the cells of that link clear. Feedback after it shows as before. */
void smk_apc_host_generic(uint8_t ble)
{
    (void)smk_apc_link_clear(ble);
}
/* ble.c ble_service calls this after each event poll (the same interrupt context as the cell
 * stores). If the Bluetooth link ended or the central turned notify off, clear the clip feedback that
 * Bluetooth wrote: those pads and LCD cells go dark and no such clip blinks. The USB cells stay (CLP-18).
 * Clip mode and the sequencer do not change.
 * a76: the clear runs again 300 ms later (smk_apc40_lost_step). tests/smk_clip_dark_test.sh */
void smk_apc_ble_link(uint8_t connected, uint8_t notifying)
{
    static smk_apc40_lost_t lost;
    if (!smk_apc40_lost_step(&lost, connected, notifying, fm1_ms))
        return;
    apc_host_on &= (uint8_t)~2u;
    (void)smk_apc_link_clear(1u);                    /* CLP-18: only the Bluetooth cells, PLAY and REC */
}
/* Clip grid on the LCD (main loop only, from ui.c draw_main). LOOP.Y Flow: the Loopy screen of
 * app/tzr_loopy_screen.h: the 8x5 APC cells as rings (idle, playing, queued, recording), the rows on the
 * 16 pads in a band, the status strip (REC, the loop's progress), a CC toast and the CC map. It redraws
 * when what it shows changes (the loop position in sixteenths), at most every 64 ms.
 * It uses the existing canvas (gfx.c cv_px): no new RAM buffer. */
#define SMK_CLIP_LCD_MIN_MS 64u
static uint32_t ck_rpt_st;   /* < >: the next repeat and the arm bit (ck_rpt) */
void smk_clip_lcd_force(void) { was_on = 0u; }
static uint32_t ck_page_on(void);
/* CLP-80: 1 = no link has a Loopy host and no clip keys page shows: ui.c draw_main shows the waiting
 * screen, not the clip grid. A link has a host from the first clip or PLAY / REC feedback message on it
 * (apc_own) until smk_apc_link_clear for that link (link end, generic mode, USB host lost). */
uint8_t smk_clip_wait(void)
{
    return (uint8_t)(!apc_link_host && !ck_page_on());
}
static void ck_page_draw(void);
uint8_t smk_clip_lcd_draw(uint32_t w, uint32_t h)
{
    static uint32_t last_ms, last_sig;
    static tzr_loopy_t s;                           /* (not on the stack: 200 bytes) */
    uint32_t sig = 2166136261u, note, since, i;
    uint8_t pad;
    if (ck_page_on()) {                             /* the SCALE / CHORD / ARP page is over the grid */
        if (fm1_ms - last_ms < SMK_CLIP_LCD_MIN_MS)
            return 0u;
        last_ms = fm1_ms;
        was_on = 0u;                                /* (the grid draws at once when the page closes) */
        cv_begin(w, h, C_BLACK);
        cv_band(0, (int32_t)h);
        ck_page_draw();
        return 1u;
    }
    /* LOOP.Y Flow: the Loopy screen (app/tzr_loopy_screen.h) from a snapshot of the clip state */
    memset(&s, 0, sizeof s);
    for (note = 0; note < SMK_APC40_CLIP_COUNT; note++) {
        s.vel[note] = apc_led_velocity[note];
        s.ch[note] = apc_led_channel[note];
        s.flags[note] = (uint8_t)((apc_cell_flags[note] & SMK_APC40_CELL_QUEUED) | tzr_home_flag(note) |
                                  (((tzr_has_clip >> note) & 1u) ? TZR_CELL_HAS_CLIP : 0u));
    }
    for (pad = 0; pad < SMK_APC40_PAD_COUNT; pad++) {
        uint8_t n = smk_apc40_note_for_pad_view(apc_cols, apc_rows, apc_origin_col,
                                                apc_origin_row, apc_view, pad);
        if (n < SMK_APC40_CLIP_COUNT)
            s.in_view[n] = 1u;
    }
    s.clock = (uint8_t)(apc_clock_seen && fm1_ms - apc_clock_last_ms <= 500u);
    s.blink = (uint8_t)(s.clock ? smk_apc40_beat_phase(apc_clock_count) < 128u : !((fm1_ms / 250u) & 1u));
    s.rec = tzr_rec;
    since = (tzr_run ? tzr_ticks : tzr_stop_at) - tzr_anchor;   /* 1.0.18: stopped, the bars stand still */
    s.since = s.pos = since;
    s.len = tzr_loop_bars ? (1u << (tzr_loop_bars - 1u)) * 96u : tzr_loop_len;
    if (tzr_toast && (int32_t)(tzr_toast_until - fm1_ms) > 0) {
        s.toast = tzr_toast;
        s.t_idx = tzr_toast_idx;
        s.t_cc = tzr_toast_cc;
        s.t_val = tzr_toast_val;
        s.t_bank = tzr_toast_bank;
    } else {
        tzr_toast = TZR_TOAST_NONE;
    }
    s.knob_bank = smk_kbank;
    s.fader_bank = tzr_fader_bank;
    s.keys_ch = tzr_keys_ch;
    for (i = 0; i < 8u; i++)
        s.knob_val[i] = tzr_knob_val[smk_kbank ? 1 : 0][i];
    for (i = 0; i < 4u; i++)
        s.fader_val[i] = tzr_fader_val[i];
    /* what is on the screen: all of it, with the loop position in sixteenths (6 pulses) */
    s.since = s.pos = s.clock ? since / 6u : 0u;
    for (i = 0; i < sizeof s; i++)
        sig = (sig ^ ((const uint8_t *)&s)[i]) * 16777619u;
    s.since = s.pos = since;
    if (was_on && sig == last_sig && fm1_ms - last_ms < 1000u)
        return 0u;                                  /* nothing changed (1 s refresh anyway) */
    if (was_on && fm1_ms - last_ms < SMK_CLIP_LCD_MIN_MS)
        return 0u;                                  /* rate limit */
    was_on = 1u;
    last_sig = sig;
    last_ms = fm1_ms;
    cv_begin(w, h, C_BLACK);
    cv_band(0, (int32_t)h);
    tzr_loopy_draw(&s);
    return 1u;
}
/* LOOP.Y Flow: a recording starts when a cell turns red and blinking (tzr_cell_state) and ends 200 ms after the
 * last such cell stops. One that began with no clip playing is a first loop: its length in whole bars is the
 * loop's (LOOP BARS AUTO), and the loop starts where it began. From smk_apc_usb_tick, every 16 ms.
 * 1.0.8: while no length is known, any recording measures it. A recording begins where its cell turned red, not
 * where the blinking was seen: Loopy's own flash shows only after its second on (about 0.4 s), and the loop's
 * start (and the bar count) came that late. */
static uint16_t tzr_red_at[SMK_APC40_CLIP_COUNT];   /* the pulse (low 16 bits) where each cell turned red */
static uint64_t tzr_red_was;                         /* bit n: cell n was red at the last look */
static void tzr_rec_track(void)
{
    uint8_t n, rec = 0u, plays = 0u;
    uint32_t now = tzr_ticks, t0 = now;
    for (n = 0; n < SMK_APC40_CLIP_COUNT; n++) {
        uint8_t v = apc_led_velocity[n] & 127u;
        uint8_t st = tzr_cell_state(v, APC40_LCD565[v], apc_led_channel[n],
                                    (uint8_t)((apc_cell_flags[n] & SMK_APC40_CELL_QUEUED) | tzr_home_flag(n)));
        uint64_t bit = (uint64_t)1u << n;
        if (!v || !tzr_red565(APC40_LCD565[v]))
            tzr_red_was &= ~bit;
        else if (!(tzr_red_was & bit)) {
            tzr_red_was |= bit;
            tzr_red_at[n] = (uint16_t)now;
        }
        if (!v)
            tzr_has_clip &= ~bit;                   /* 1.0.19: a dark cell holds no clip */
        else if ((st == TZR_CELL_PLAY || st == TZR_CELL_REC) &&
                 !(n == tzr_del_note && fm1_ms - tzr_del_ms < 2u * TZR_DOUBLE_PRESS_MS))
            tzr_has_clip |= bit;                    /* it plays or records: it holds a clip (not just deleted) */
        if (st == TZR_CELL_REC) {
            uint32_t at = now - (uint16_t)((uint16_t)now - tzr_red_at[n]);
            if (!rec || (int32_t)(at - t0) < 0)
                t0 = at;                            /* the earliest red of the cells that record */
            rec = 1u;
        }
        plays |= (uint8_t)(st == TZR_CELL_PLAY);
    }
    if (rec) {
        tzr_rec_gone = 0u;
        tzr_rec_t1 = now;
        if (!tzr_rec) {
            tzr_rec = 1u;
            tzr_rec_t0 = t0;
            tzr_rec_first = (uint8_t)(!plays || !tzr_loop_len);
            if (tzr_rec_first)
                tzr_anchor = t0;
        }
    } else if (tzr_rec && ++tzr_rec_gone >= 13u) {
        uint32_t d = tzr_rec_t1 - tzr_rec_t0, bars = (d + 48u) / 96u;
        tzr_rec = 0u;
        if (tzr_rec_first && d >= 48u) {
            tzr_loop_len = (bars ? bars : 1u) * 96u;
            tzr_anchor = tzr_rec_t0;
        }
    }
}
/* Called from the USB interrupt (usb_poll, 2 kHz). The cell state and the burst
 * state change only in this interrupt, so the main loop only reads them. */
void smk_apc_usb_tick(void)
{
    static uint8_t last;
    uint8_t now = (uint8_t)(fm1_ms >> 4);
    if (now == last)
        return;
    last = now;
    (void)smk_apc40_cells_age(apc_led_velocity, apc_led_channel, apc_cell_flags, apc_cell_tick, now);
    tzr_rec_track();
    if (apc_burst_count && fm1_ms - apc_burst_last_ms > SMK_APC40_BURST_GAP_MS)
        smk_apc_burst_close();
}
/* Clip mode entry: latch the layout from the stored feedback at once and show view 0.
 * Feedback is stored also outside clip mode, so the pads light on entry. */
void smk_apc_clip_entered(void)
{
    apc_layout_locked = 0u;
    apc_layout_pending = 1u;
    apc_layout_deadline = fm1_ms;
    apc_view = 0u;
}
static uint8_t smk_clip_map_refresh(void)
{
    uint8_t feedback[SMK_APC40_CLIP_COUNT], i, changed;
    uint8_t old_cols = apc_cols, old_rows = apc_rows;
    uint8_t old_origin_col = apc_origin_col, old_origin_row = apc_origin_row;
    uint8_t old_has_clips = apc_view_has_clips;
    uint8_t any_clip = 0u;

    for (i = 0; i < SMK_APC40_CLIP_COUNT; i++)
        if ((feedback[i] = apc_led_velocity[i]) != 0u)
            any_clip = 1u;
    apc_view_has_clips = any_clip;
    if (!apc_layout_locked && apc_layout_pending && (int32_t)(fm1_ms - apc_layout_deadline) >= 0) {
        (void)smk_apc40_latch_layout(feedback, &apc_cols, &apc_rows,
                                     &apc_origin_col, &apc_origin_row, &apc_layout_locked);
        apc_layout_pending = 0u;
        apc_view = smk_apc40_view_after_move(apc_cols, apc_rows, apc_view, 0);
    } else if (apc_layout_locked) {
        uint8_t c, r, oc, orow, has;
        smk_apc40_build_layout(feedback, &c, &r, &oc, &orow, &has);
        if (has && smk_apc40_layout_grows(apc_cols, apc_rows, apc_origin_col, apc_origin_row,
                                          c, r, oc, orow)) {
            apc_cols = c;
            apc_rows = r;
            apc_origin_col = oc;
            apc_origin_row = orow;
            apc_view = smk_apc40_view_after_move(apc_cols, apc_rows, apc_view, 0);
        }
    }
    changed = (uint8_t)(old_cols != apc_cols || old_rows != apc_rows ||
                        old_origin_col != apc_origin_col || old_origin_row != apc_origin_row ||
                        old_has_clips != apc_view_has_clips);
    return changed;
}
/* Loopy Undo / Redo in clip mode: PATCH held + SEQ REC / SEQ PLAY. Return 1 when the
 * button event is used here (then no APC transport note is sent). A press sends note on.
 * The release of the same button sends note off, also if PATCH was let go first. */
uint8_t smk_clip_history_button(uint8_t button, uint8_t pressed, uint8_t patch_held)
{
    static uint8_t sent;   /* bit 0: undo note is on, bit 1: redo note is on */
    uint8_t redo, bit;
    if (button == B_REC)
        redo = 0u;
    else if (button == B_PLAY)
        redo = 1u;
    else
        return 0u;
    bit = (uint8_t)(1u << redo);
    if (pressed) {
        if (!clip_grid_mode || !patch_held)
            return 0u;
        uint32_t f = irq_save();
        midi_out_event(smk_apc40_history_packet(redo, 1u));   /* USB only (the APC40 view) */
        irq_restore(f);
        sent |= bit;
        say(redo ? "LOOPY REDO" : "LOOPY UNDO", 0);
        return 1u;
    }
    if (!(sent & bit))
        return 0u;
    uint32_t f = irq_save();
    midi_out_event(smk_apc40_history_packet(redo, 0u));
    irq_restore(f);
    sent &= (uint8_t)~bit;
    return 1u;
}
uint8_t smk_clip_transport_button(uint8_t button, uint8_t pressed)
{
    static uint8_t play_sent, record_sent;
    uint8_t *sent, note, is_record, event;
    extern void midi_send_note(uint32_t note, uint32_t vel);

    if (button == B_PLAY) {
        sent = &play_sent;
        is_record = 0u;
    } else if (button == B_REC) {
        sent = &record_sent;
        is_record = 1u;
    } else {
        return 0u;
    }
    event = smk_apc40_transport_event(sent, clip_grid_mode, pressed);
    if (event == SMK_APC40_BUTTON_IGNORED)
        return 0u;
    if (event != SMK_APC40_BUTTON_ON && event != SMK_APC40_BUTTON_OFF)
        return 1u;
    if (event == SMK_APC40_BUTTON_ON) {
        /* Light the LED when the button triggers. Loopy feedback can override it. */
        if (is_record)
            apc_record_feedback = smk_apc40_transport_led_after_press(apc_record_feedback);
        else
            apc_play_feedback = smk_apc40_transport_led_after_press(apc_play_feedback);
    }
    note = smk_apc40_transport_note(is_record);
    apc_note(note, event == SMK_APC40_BUTTON_ON ? 127u : 0u);
    return 1u;
}
/* PLAY outside clip mode: also note 0x5B on channel 16 to USB and Bluetooth MIDI (MID-14). It does not
 * use the event: ui.c starts or stops X0X as before. NOTES OUT, CLOCK OUT and CLOCK SOURCE do not gate it.
 * LOOP.Y Flow 1.0.12 (owner 19.12.2026): only with GLO > MIDI + CLOCK > PLAY NOTE on (ui.c R_PLAYNOTE). Not saved:
 * power-on is OFF, so PLAY does not play the drums on channel 16. A Note Off only follows a Note On it sent. */
volatile uint8_t tzr_play_note;
void smk_play_note_button(uint8_t pressed, uint8_t home_held)
{
    static uint8_t sent, on;
    uint8_t event = smk_apc40_play_note_event(&sent, clip_grid_mode, home_held, pressed);
    if (event == SMK_APC40_BUTTON_ON && tzr_play_note) {
        apc_out(smk_apc40_play_note_packet(1u));
        on = 1u;
    } else if (event == SMK_APC40_BUTTON_OFF && on) {
        apc_out(smk_apc40_play_note_packet(0u));
        on = 0u;
    }
}
/* LOOP.Y Flow 1.0.9, 1.0.10 (owner 16.12.2026): PADS: DRUMS, a FADER BANK hold in the drum machine (tzr_pad_drums)
 * and in Loopy mode (tzr_loopy_drums; each mode keeps its own). All 16 pads, each its own GM note and colour: the top
 * row LT MT HT PH CB TB RB CR2, the bottom row BD SD CH OH CP RS CR RD (pads 0-7 are the top row, 8-15 the bottom row).
 * A hit plays the drum part's voice with its note (ui.c ui_pad_drum_note: the same note in both drum machines; a note
 * the part has no voice for only goes out) and sends, as a drum pad does, a Note On at the hit's velocity, the pad's
 * pressure as Polyphonic Aftertouch while it is held, and a Note Off when it is let go, on the drum part's channel to
 * LOOP.Y Drums, as the sequencer (plat_midi_out). The light: the pad's colour, steady at a lit pad's level; a hit
 * lights it brighter (towards white) while it is held, at least 120 ms (1.0.9's flash came back by itself every
 * 4.1 s: its 8-bit time wrapped) */
volatile uint8_t tzr_pad_drums;   /* (Loopy's: tzr_loopy_drums, by clip_grid_mode) */
static const uint8_t TZR_PAD_NOTE[SMK_NPAD] = {41, 45, 50, 44, 56, 54, 53, 57, 36, 38, 42, 46, 39, 37, 49, 51};
static const uint8_t TZR_PAD_COL[SMK_NPAD] = {13, 98, 8, 37, 5, 40, 57, 48, 4, 9, 45, 94, 33, 21, 53, 3};   /* APC40 */
#define TZR_PAD_FLASH_MS 120u    /* a hit's light, at least */
#define TZR_PAD_AT_MS 20u        /* pressure: at most one message a pad each 20 ms, */
#define TZR_PAD_AT_STEP 2u       /* and a change of 2 or more */
static uint32_t tzr_pad_prev;   /* the pads at the last look (no hit from a pad held at a switch) */
static uint8_t tzr_pad_ch[SMK_NPAD];       /* a held pad's MIDI channel + 1 (0: it sent no Note On) */
static uint8_t tzr_pad_at[SMK_NPAD];       /* the pressure it sent last */
static uint32_t tzr_pad_at_ms[SMK_NPAD], tzr_pad_hit_ms[SMK_NPAD];
static uint16_t tzr_pad_lit;               /* bit w: pad w was hit, its light is up */
static uint8_t tzr_drums_on(void) { return clip_grid_mode ? tzr_loopy_drums : tzr_pad_drums; }
/* 1.0.11 (owner: "not sensitive enough"): a hit's velocity on a softer curve, sqrt(v * 127): 16 -> 45, 41 -> 72,
 * 83 -> 102, 127 -> 127 (the pads' stock curve needs a hard hit for a loud note) */
static uint32_t tzr_pad_soft(uint32_t v)
{
    uint32_t s = 1u, x = (v < 1u ? 1u : v > 127u ? 127u : v) * 127u;
    while ((s + 1u) * (s + 1u) <= x)
        s++;
    return s;
}
static void tzr_pad_out(uint32_t st, uint32_t d1, uint32_t d2)   /* (main loop; the audio ISR also sends: IRQs off) */
{
    uint32_t f = irq_save();
    plat_midi_out(st >> 4 | st << 8 | d1 << 16 | d2 << 24);
    irq_restore(f);
}
static void tzr_pad_note_off(uint32_t w)    /* a pad's Note Off (its pressure to 0 first) */
{
    uint32_t ch = tzr_pad_ch[w];
    if (!ch)
        return;
    tzr_pad_ch[w] = 0;
    if (tzr_pad_at[w])
        tzr_pad_out(0xA0u | (ch - 1u), TZR_PAD_NOTE[w], 0);
    tzr_pad_at[w] = 0;
    tzr_pad_out(0x80u | (ch - 1u), TZR_PAD_NOTE[w], 0);
}
/* every frame, each way of the pads (play 0: they are not drums now, or the frame is a project's or PAD COLOURS'):
 * a pad let go sends its Note Off, also when the pads stopped being drums meanwhile (then all do) */
static void tzr_pad_drum_frame(uint32_t play)
{
    uint32_t now = fm1_in.pnotes, edge = now & ~tzr_pad_prev, w, hits, f = irq_save();
    hits = fm1_in.pad_hits;                         /* 1.0.11: also a tap that came and went between two looks */
    fm1_in.pad_hits = 0;
    irq_restore(f);
    tzr_pad_prev = now;
    play = play && tzr_drums_on();
    for (w = 0; w < SMK_NPAD; w++) {
        uint32_t held = (now >> SMK_WHITE_NOTE[w]) & 1u, hit = play && (((edge >> SMK_WHITE_NOTE[w]) | (hits >> w)) & 1u);
        if (tzr_pad_ch[w] && (!held || !play || hit))
            tzr_pad_note_off(w);
        if (!play)
            continue;
        if (hit) {                                  /* (pads are their white keys here: smk_pad_grid) */
            extern int ui_pad_drum_note(int note, int vel);
            uint32_t v = tzr_pad_soft(fm1_in.pad_vel[w]);
            int ch = ui_pad_drum_note(TZR_PAD_NOTE[w], (int)v);
            tzr_pad_hit_ms[w] = fm1_ms;
            tzr_pad_lit |= (uint16_t)(1u << w);
            if (ch >= 0) {
                tzr_pad_out(0x90u | (uint32_t)ch, TZR_PAD_NOTE[w], v < 1u ? 1u : v > 127u ? 127u : v);
                tzr_pad_ch[w] = (uint8_t)(ch + 1);
                tzr_pad_at[w] = 0;
                tzr_pad_at_ms[w] = fm1_ms;
            }
        } else if (tzr_pad_ch[w]) {                 /* held: its pressure */
            uint32_t at = fm1_in.pad_press[w] > 127u ? 127u : fm1_in.pad_press[w], last = tzr_pad_at[w];
            if ((at > last ? at - last : last - at) >= TZR_PAD_AT_STEP && fm1_ms - tzr_pad_at_ms[w] >= TZR_PAD_AT_MS) {
                tzr_pad_out(0xA0u | (tzr_pad_ch[w] - 1u), TZR_PAD_NOTE[w], at);
                tzr_pad_at[w] = (uint8_t)at;
                tzr_pad_at_ms[w] = fm1_ms;
            }
        }
    }
}
/* the pads' lights in PADS: DRUMS: each pad's colour at a lit pad's level (IDLE PADS 8); a hit pad at its colour's
 * full level, a quarter of the way to white, while it is held and at least TZR_PAD_FLASH_MS */
static void tzr_pad_drum_leds(void)
{
    uint32_t w, k, now = fm1_in.pnotes;
    for (w = 0; w < SMK_NPAD; w++) {
        const uint8_t *full = APC40_PAD_OWNER[TZR_PAD_COL[w]];
        uint8_t rgb[3];
        if ((tzr_pad_lit >> w) & 1u && !((now >> SMK_WHITE_NOTE[w]) & 1u) && fm1_ms - tzr_pad_hit_ms[w] >= TZR_PAD_FLASH_MS)
            tzr_pad_lit &= (uint16_t)~(1u << w);
        for (k = 0; k < 3u; k++)
            rgb[k] = (tzr_pad_lit >> w) & 1u ? (uint8_t)(full[k] + (255u - full[k]) / 4u) : smk_clip_pad_glow(full[k], 255u, 8u);
        padled_set(SMK_PAD_OF_WHITE(w), rgb[0], rgb[1], rgb[2]);
    }
    padled_flush();
}
static void smk_pads(void)
{
    uint32_t logical, w;
    if (clip_grid_mode && !tzr_loopy_drums) {
        for (logical = 0; logical < SMK_APC40_PAD_COUNT; logical++) {
            uint8_t note = smk_apc40_note_for_pad_view(apc_cols, apc_rows, apc_origin_col,
                                                       apc_origin_row, apc_view, (uint8_t)logical);
            uint8_t v = note < SMK_APC40_CLIP_COUNT ? apc_led_velocity[note] : 0u;
            uint8_t channel = note < SMK_APC40_CLIP_COUNT ? apc_led_channel[note] : 0u;
            const uint8_t *rgb = APC40_PAD_OWNER[v];   /* the last color from Loopy, owner-calibrated */
            uint8_t white = smk_apc40_physical_pad_for_logical((uint8_t)logical);
            uint32_t pad = SMK_PAD_OF_WHITE(white);
            uint8_t queued = note < SMK_APC40_CLIP_COUNT &&
                             (apc_cell_flags[note] & SMK_APC40_CELL_QUEUED) ? 1u : 0u;
            uint8_t brightness = v ? smk_apc_led_brightness(channel, queued) : 0u;
            /* Loopy row zero maps to the SMK's lower physical pad row. */
            if (v && SMK_CLIP_IDLE_PAD_LIFT && (smk_clip_idle_shade(v) || tzr_white_idle(v))) {
                /* LOOP.Y Flow: an idle pad (an empty slot or a clip that does not play, LIM-03) glows in its
                 * group's full shade at IDLE PADS / 16 (smk_clip_pad_glow); DnBOX sent the darkest shade's
                 * own level, about 1/64 of the full shade, which was hard to see. 1.0.8: a white idle cell
                 * (tzr_white_idle) glows white, as the other idle pads */
                const uint8_t *full = APC40_PAD_OWNER[tzr_idle_full(v)];
                uint32_t glow = tzr_idle_pads;
                padled_set(pad, smk_clip_pad_glow(full[0], brightness, glow), smk_clip_pad_glow(full[1], brightness, glow),
                           smk_clip_pad_glow(full[2], brightness, glow));
            } else if (v) padled_set(pad, smk_clip_pad_level(rgb[0], v, brightness), smk_clip_pad_level(rgb[1], v, brightness),
                              smk_clip_pad_level(rgb[2], v, brightness));   /* level / 2, idle shade full level */
            else padled_set(pad, 0, 0, 0);
        }
        padled_flush();
        return;
    }
    int drum = drum_mix_page();
    if (tzr_drums_on()) {                              /* LOOP.Y Flow 1.0.9: the drum pads (1.0.10: in Loopy too) */
        tzr_pad_drum_leds();
        return;
    }
    uint16_t c = PART_COL[drum >= 0 ? drum : ui.part % NPARTS];
    uint32_t r = (uint32_t)(c >> 11) * 255u / 31u, g = (uint32_t)((c >> 5) & 63u) * 255u / 63u,
             b = (uint32_t)(c & 31u) * 255u / 31u;
    for (w = 0; w < SMK_NPAD; w++) {
        uint32_t k = SMK_WHITE_NOTE[w], pad = SMK_PAD_OF_WHITE(w), sh;
        sh = (smk_keys_lit >> k) & 1u ? 1u : (smk_keys_dim >> k) & 1u ? 3u : 0u;
        if (sh)
            padled_set(pad, (uint8_t)(r >> sh), (uint8_t)(g >> sh), (uint8_t)(b >> sh));
        else
            padled_set(pad, 0, 0, 0);
    }
    padled_flush();
}

/* LOOP.Y Flow 1.0.9: FADER BANK. A short press switches the fader bank when it is let go, and a 0.6 s hold switches
 * the pads between the steps and the drums (PADS: STEPS / PADS: DRUMS, tzr_pad_drums). 1.0.10: in Loopy mode too,
 * between the clips and the drums (PADS: CLIPS / PADS: DRUMS, tzr_loopy_drums); 1.0.9 switched Loopy's bank at the
 * press. held: the button was down at the last look (also while a project load had the faders: that press is not a
 * new one). Return 1 when the bank switches now. */
static uint8_t tzr_fbank_tap(uint32_t down, uint32_t held)
{
    static uint8_t used = 1u;
    static uint32_t t0;
    if (down && !held) {
        t0 = fm1_ms;
        used = 0u;
        return 0u;
    }
    if (down && !used && fm1_ms - t0 >= 600u) {
        volatile uint8_t *on = clip_grid_mode ? &tzr_loopy_drums : &tzr_pad_drums;
        used = 1u;
        *on ^= 1u;
        say(*on ? "PADS: DRUMS" : clip_grid_mode ? "PADS: CLIPS" : "PADS: STEPS", 0);
    } else if (!down && held && !used) {
        used = 1u;
        return 1u;
    }
    return 0u;
}
/* The four faders follow PART_ORDER (FADER BANK LED lit on bank B): A = the first four
 * displayed parts; B = the fifth part, reverb/delay returns and master FILTER (middle off).
 * They set the same values as the knobs (saved with the project; a knob move while REC runs records motion).
 * A fader takes over when it reaches the saved value (also after a bank change). */
static void smk_faders(void)
{
    static const char *const NAME[3] = {"REV RETURN", "DLY RETURN", "FILTER"};
    /* Bit 7 of last[] means waiting for pickup; the low bits hold the last raw reading. */
    /* held bit 1 marks an unknown first sample: startup may already exceed 200 frames. */
    static uint8_t last[4] = {0x80, 0x80, 0x80, 0x80}, held = 2u;
    uint32_t bank_changed = 0;
    uint32_t i, down = (fm1_in.buttons >> SMK_BTN_FADER_BANK) & 1u;
#if defined(X0X_TZR_NOSOUND) && X0X_TZR_NOSOUND
    const uint32_t cc = 1u;   /* LOOP.Y Flow 1.0.11 (owner 16.12.2026): no sound, no levels: the faders' two CC banks in */
#else                         /* the drum machine too, as in Loopy mode */
    const uint32_t cc = clip_grid_mode;
#endif
    (void)cc;
    if ((held & 2u) || ui_project_busy()) {
        for (i = 0; i < 4u; i++)
            last[i] = (uint8_t)(0x80u | fm1_in.fader[i]);
        smk_mute_known = smk_mute_active = smk_mute_edit = 0;
        held = (uint8_t)down;
        return;
    }
    if (tzr_fbank_tap(down, held)) {                    /* FADER BANK: match the new targets before taking over */
        bank_changed = 1;
        smk_fbank ^= 1u;
        for (i = 0; i < 4u; i++)
            last[i] = (uint8_t)(0x80u | fm1_in.fader[i]);
#if X0X_CLIP_FADER_CC
        if (cc) {
            say(smk_fbank ? "FADERS: CC 28-31" : "FADERS: CC 24-27", 0);
            tzr_fader_bank = smk_fbank;
            tzr_toast_set(TZR_TOAST_MAP, 0u, 0u, 0u, smk_fbank);   /* LOOP.Y Flow: the CC map */
        } else
#endif
        {
            char names[28], *q = put_s(names, "FADERS: ");
#if X0X_TZR_HIDE_BREAK
            if (smk_fbank) put_s(q, "- REV DLY FILTER");   /* LOOP.Y Flow 1.0.9: the fifth part is BREAK, not shown */
#else
            if (smk_fbank) put_s(put_s(q, part_s(part_at(4))), " REV DLY FILTER");
#endif
            else for (i = 0; i < 4u; i++) {
                if (i) q = put_s(q, " ");
                q = put_s(q, (int)i < TZR_NPOS ? part_s(part_at((int)i)) : "-");   /* (1.0.10: - for a hidden bass) */
            }
            say(names, 0);                              /* all short part labels fit 27 chars */
        }
    }
    held = (uint8_t)down;
    smk_mute_bank = smk_fbank;
#if X0X_CLIP_FADER_CC
    {   /* Tzr Flows: in clip mode the faders are Loopy's, to MIDI-learn in Loopy Pro. LOOP.Y Flow 1.0.1: CC 24-27
         * (bank A) or CC 28-31 (bank B, FADER BANK) on channel 16, which the APC40 mkII does not use, so Loopy
         * maps none of them by itself. USB and Bluetooth (apc_out), not the TRS jack. Nothing goes out on entering clip mode or on a bank
         * change: the next move sends. X0X's own levels do not change in clip mode, and after it each one waits
         * for its fader to reach it (the pickup below). */
        static uint8_t cc_last[4], in_clip;
        if (cc) {
            tzr_fader_bank = smk_fbank;
            for (i = 0; i < 4u; i++) {
                uint32_t v = fm1_in.fader[i];
                last[i] = (uint8_t)(0x80u | v);
                tzr_fader_val[i] = (uint8_t)(v & 127u);    /* LOOP.Y Flow: for the CC map */
                if (!in_clip || bank_changed || fm1_in.frames < 200u || v == cc_last[i]) {
                    cc_last[i] = (uint8_t)v;
                    continue;
                }
                cc_last[i] = (uint8_t)v;
                apc_out(0x0Bu | TZR_CC_STATUS << 8 | ((smk_fbank ? 28u : 24u) + i) << 16 | (v & 127u) << 24);
                tzr_toast_set(TZR_TOAST_FADER, (uint8_t)i, (uint8_t)((smk_fbank ? 28u : 24u) + i), (uint8_t)(v & 127u),
                              smk_fbank);           /* LOOP.Y Flow: the screen: which CC, the value */
            }
            in_clip = 1;
            return;
        }
        in_clip = 0;
    }
#endif
    for (i = 0; i < 4u; i++) {
        uint32_t v = fm1_in.fader[i];
        pref_t r;
        char t[28], num[16], unit[8], *q;
        uint32_t n = 0;
        if (fm1_in.frames < 200u) {                    /* the first readings settle */
            last[i] = (uint8_t)(0x80u | v);
            continue;
        }
        if ((smk_fbank ? (i == 0u ? 4 : 0) : (int)i) >= TZR_NPOS) {   /* a part not shown: its fader does nothing */
            last[i] = (uint8_t)(0x80u | v);            /* (LOOP.Y Flow 1.0.9: BREAK's level, 1.0.10: the basses') */
            continue;
        }
        if (!smk_fbank)
            r = PR(R_ENG, T_MIX, part_at((int)i), MX_LEVEL);
        else if (i == 0)
            r = PR(R_ENG, T_MIX, part_at(4), MX_LEVEL);
        else if (i == 1)
            r = PR(R_ENG, T_FX, 0, FX_RV_LEVEL);
        else if (i == 2)
            r = PR(R_ENG, T_FX, 0, FX_DL_LEVEL);
        else
            r = PR(R_ENG, T_MST, 0, MST_DJF);
        uint8_t bit = (uint8_t)(1u << i);
        int level = pref_get(r), silent = volume_muted(r), mute_history = smk_mute_known & bit;
        /* Seed a new bank without inheriting the previous destination's mute
         * gesture. An external base edit ends this epoch's exception. */
        if (!(smk_mute_known & bit) || (!(smk_mute_active & bit) && silent)) smk_mute_edit |= bit;
        if (bank_changed || !silent || ((smk_mute_known & bit) && smk_mute_intended[i] != level))
            smk_mute_edit &= (uint8_t)~bit;
        smk_mute_known |= bit;
        if (silent) smk_mute_active |= bit;
        else smk_mute_active &= (uint8_t)~bit;
        smk_mute_intended[i] = (uint8_t)level;
        /* These eight fader destinations are all 0..127 pots. */
        /* A knob or loaded project can change a target while this bank stays selected. */
        if (!(last[i] & 0x80u) && pref_get(r) != (int)(last[i] & 127u))
            last[i] |= 0x80u;
        if (v == (last[i] & 127u))
            continue;
        if (last[i] & 0x80u) {
            uint32_t target = (uint32_t)pref_get(r);
            uint32_t prev = last[i] & 127u;
            uint32_t near = v + 2u >= target && v <= target + 2u;
            uint32_t crossed = (prev < target && v >= target) || (prev > target && v <= target);
            last[i] = (uint8_t)(0x80u | v);
            if (!near && !crossed && !(mute_history && (smk_mute_edit & bit))) {
                char hint[20], *p = put_s(hint, "PICK F");
                p = put_i(p, (int)i + 1);
                put_s(p, v < target ? " UP" : " DOWN");
                say(hint, 0);                         /* draw_header keeps pattern and tempo visible */
                continue;
            }
        }
        last[i] = (uint8_t)v;
        pref_set(r, (int)v);
        smk_mute_intended[i] = (uint8_t)v;
        motion_touch(r);
        ui.act_t = plat_ms();                            /* (the autosave waits for quiet) */
        pref_value(r, num, unit);
        q = r.a == T_MIX ? put_s(put_s(t, part_s(r.b)), " LEVEL ") : put_s(put_s(t, NAME[i - 1]), " ");
        while (n < 16u && num[n])
            n++;
        if (n < 8u)                                      /* NAME (<= 11) + " " + num (< 8) + unit (< 8): fits say() */
            put_s(put_s(q, num), unit);
        say(t, 0);
    }
}

/* LOOP.Y Flow 1.0.13 (owner 19.12.2026): in Loopy mode the wheels go out as MIDI on the keys' channel (CLIP KEYS
 * CH), as on a MIDI keyboard: the pitch wheel as Pitch Bend (centre 8192, 0-16383), the mod wheel as CC 1 (0 down,
 * 127 up). smk_wheels below keeps its sound targets (none in Loopy mode); this reads the same wheels in the same way,
 * with its own centre and ranges: the pitch wheel's rest is its centre (followed slowly while it rests), each range
 * grows to what the hand reaches (the mod wheel's only on two adjacent ADC readings), a dead zone round the rest,
 * and a small change is ADC jitter (Pitch Bend: under 128; CC 1: under 3), not a move. Leaving Loopy mode puts both
 * back (8192, 0) if they were moved. */
static void tzr_ck_wheel_send(uint32_t st, uint32_t d1, uint32_t d2);
CK_FN static void tzr_wheels_midi(void)
{
    enum { DEAD = 12, SPAN0 = 80, MOD_LO = 485, MOD_HI = 615, PB_JITTER = 128 };
    static int16_t pc, plo, phi, mlo, mhi, rest, mod_prev;
    static uint16_t mod_seen, pb_now = 8192u;
    static uint8_t mw_now;
    uint16_t mod_seq = fm1_in.wheel_mod_seq;
    int32_t p = fm1_in.wheel[0], m = fm1_in.wheel[1], d, pb, mw;
    if (fm1_in.frames < 300u)                         /* (the readings settle) */
        return;
    if (!pc) {
        pc = (int16_t)p;
        plo = (int16_t)(p - SPAN0);
        phi = (int16_t)(p + SPAN0);
        mlo = (int16_t)(m < MOD_LO ? m : MOD_LO);
        mhi = (int16_t)(m > MOD_HI ? m : MOD_HI);
        mod_prev = (int16_t)m;
        mod_seen = mod_seq;
    }
    plo -= p < plo;
    phi += p > phi;
    if (mod_seq != mod_seen && mod_seq == fm1_in.wheel_mod_seq) {
        int adjacent = (uint16_t)(mod_seq - mod_seen) == 1u;
        mlo -= adjacent && m < mlo && m == mod_prev;
        mhi += adjacent && m > mhi && m == mod_prev;
        mod_prev = (int16_t)m;
        mod_seen = mod_seq;
    }
    d = p - pc;
    if (d > -DEAD && d < DEAD) {
        pb = 8192;
        if (++rest > 200) {                            /* resting: the centre follows a slow drift */
            pc += d > 0 ? 1 : d < 0 ? -1 : 0;
            rest = 0;
        }
    } else {
        rest = 0;
        pb = d > 0 ? 8192 + (d - DEAD) * 8191 / (phi - pc - DEAD > 1 ? phi - pc - DEAD : 1)
                   : 8192 + (d + DEAD) * 8192 / (pc - plo - DEAD > 1 ? pc - plo - DEAD : 1);
        pb = pb < 0 ? 0 : pb > 16383 ? 16383 : pb;
    }
    mw = mhi - m <= DEAD ? 0 : (mhi - m - DEAD) * 127 / (mhi - mlo - DEAD > 1 ? mhi - mlo - DEAD : 1);
    mw = mw < 0 ? 0 : mw > 127 ? 127 : mw;
    if (pb != 8192 && pb != 0 && pb != 16383 && pb - pb_now < PB_JITTER && pb_now - pb < PB_JITTER)
        pb = pb_now;
    if (mw && mw != 127 && mw - mw_now < 3 && mw_now - mw < 3)
        mw = mw_now;
    if (!clip_grid_mode || ui_project_busy()) {      /* not Loopy mode: put both back once, then send nothing */
        pb = 8192;
        mw = 0;
    }
    if (pb != pb_now) {
        tzr_ck_wheel_send(0xE0u, (uint32_t)pb & 127u, (uint32_t)pb >> 7);
        pb_now = (uint16_t)pb;
    }
    if (mw != mw_now) {
        tzr_ck_wheel_send(0xB0u, 1u, (uint32_t)mw);
        mw_now = (uint8_t)mw;
    }
}

/* The wheels (mux C address 4 = pitch, 5 = mod), self-calibrating as in the reference port: the pitch wheel's
 * rest is its centre (taken at power-on, followed slowly while it rests), each wheel's range grows to what it
 * has reached. On a 303 (the part on screen) they play its sound without changing what is saved.
 * Pitch wheel = the selected engine's bend (Chicago CHI_PBEND / Miami W_PITCH_BEND).
 * Both span ±2 semitones; release restores that engine's own saved bend, never TUNE.
 * With REC on and playing, a pitch-wheel move records the bend motion lane.
 * Mod wheel = Chicago cutoff on native303; Miami/WBL1 wobble depth on a live WBL1 voice.
 * Chicago: replaces the cutoff knob (BASS303_CUTOFF before master). Down closes (0); up opens (127).
 * Miami: writes W_WOBBLE_DEPTH the same way. High ADC is down; that sense is not inverted.
 * It does not write MST_CUTOFF or the saved pot. A gesture keeps its original 303 until the wheel
 * returns to rest, across screen/part changes. A stationary wheel does not send a sound parameter. */
static void smk_wheels(void)
{
    enum { DEAD = 12, SPAN0 = 80, MOD_LO = 485, MOD_HI = 615 };
    /* ADC endpoints stay in -80..1103, rest reaches at most 201. Narrow the
     * bounded fields to pay for the ADC-publication history without more RAM. */
    static int16_t pc, plo, phi, mlo, mhi;
    static int16_t rest, mod_prev;
    static uint16_t mod_seen;
    static int8_t bend_part = -1, cut_part = -1;
    static int16_t bend_now, mw_now;
    uint16_t mod_seq = fm1_in.wheel_mod_seq;
    int32_t p = fm1_in.wheel[0], m = fm1_in.wheel[1], d, bend, mw, want;
    if (ui_project_busy())
        return;
    if (fm1_in.frames < 300u)                         /* (the readings settle) */
        return;
#if X0X_BASS_PRESET_PREVIEW
    /* A first physical wheel move must choose its engine and publish ownership
     * as one transaction. Otherwise the audio boundary can switch banks before
     * the command's engine-dependent parameter is selected. */
    engine_bass_edit_hold(1);
#endif
    if (!pc) {
        pc = p;
        plo = p - SPAN0;
        phi = p + SPAN0;
        mlo = m < MOD_LO ? m : MOD_LO;
        mhi = m > MOD_HI ? m : MOD_HI;
        mod_prev = (int16_t)m;
        mod_seen = mod_seq;
    }
    /* The range grows one count a call: an ADC spike (a pad or mux edge) cannot widen it at
     * once and move the rest point out of the dead zone. A real sweep holds and still reaches it. */
    plo -= p < plo;
    phi += p > phi;
    /* Confirm a stable endpoint on two adjacent ADC publications. Foreground
     * polls may read the same sample many times; they must not teach a range.
     * The IIR tail after one raw spike changes on each publication until it is
     * within three ADC counts of rest. It cannot teach that transient extreme.
     * A conversion between the snapshot reads defers learning to the next poll. */
    if (mod_seq != mod_seen && mod_seq == fm1_in.wheel_mod_seq) {
        int adjacent = (uint16_t)(mod_seq - mod_seen) == 1u;
        mlo -= adjacent && m < mlo && m == mod_prev;
        mhi += adjacent && m > mhi && m == mod_prev;
        mod_prev = (int16_t)m;
        mod_seen = mod_seq;
    }
    d = p - pc;
    if (d > -DEAD && d < DEAD) {
        bend = 0;
        if (++rest > 200) {                            /* resting: the centre follows a slow drift */
            pc += d > 0 ? 1 : d < 0 ? -1 : 0;
            rest = 0;
        }
    } else {
        rest = 0;
        bend = d > 0 ? (d - DEAD) * 63 / (phi - pc - DEAD > 1 ? phi - pc - DEAD : 1)
                     : (d + DEAD) * 63 / (pc - plo - DEAD > 1 ? pc - plo - DEAD : 1);
        bend = clamp(bend, -63, 63);
    }
    mw = mhi - m <= DEAD ? 0 : (mhi - m - DEAD) * 127 / (mhi - mlo - DEAD > 1 ? mhi - mlo - DEAD : 1);
    mw = clamp(mw, 0, 127);
    /* Hysteresis: a one-step change is ADC jitter, not a move (rest and the ends always pass).
     * Without it a resting wheel wrote cutoff / wobble depth and REC lanes by itself. */
    if (mw && mw != 127 && mw - mw_now < 2 && mw_now - mw < 2)
        mw = mw_now;
    if (bend && bend != 63 && bend != -63 && bend - bend_now < 2 && bend_now - bend < 2)
        bend = bend_now;
    /* Only physical wheel changes own sound writes. Keep each gesture's target until
     * release, so changing the visible part neither restores nor retargets a held wheel.
     * In particular, a stationary wheel must not overwrite a knob or sequencer lock. */
    if (bend != bend_now) {
        if (bend_part < 0 && bend && is_303())
            bend_part = (int8_t)bidx();
        if (bend_part < 0 && bend && ui.part == PART_BRK && !smk_clip_mode_on())
            bend_part = 2;
        if (bend_part == 2) {
            engine_brk_bend(bend < 0 ? bend * 8192 / 63 : bend * 8191 / 63);
            if (!bend) bend_part = -1;
        } else if (bend_part >= 0) {
            int param = engine_bass_is_wobble(bend_part) ?
                ORIGINAL_MIAMI_PITCH_BEND : ORIGINAL_CHICAGO_PITCH_BEND;
            PARAM_TRACE(PARAM_WHEEL_PITCH, T_303, bend_part, param,
                        bend ? ((bend + 63) * 127 + 63) / 126 : 64);
            if (bend)
                engine_set(T_303, bend_part, param, ((bend + 63) * 127 + 63) / 126);
            else
                engine_set_base(T_303, bend_part, param); /* exact factory value, including 0.5 */
            motion_touch(PR(R_ENG, T_303, bend_part, param)); /* REC on: the wheel records its lane */
            if (!bend)
                bend_part = -1;
        }
        bend_now = (int16_t)bend;
    }
    if (mw != mw_now) {
        if (cut_part < 0 && mw && is_303())
            cut_part = (int8_t)bidx();
        if (cut_part >= 0) {
            /* mw 0 is down (closed / min depth). mw 127 is up (open / max depth). */
            want = mw;
            PARAM_TRACE(PARAM_WHEEL_MOD, T_303, cut_part,
                        engine_bass_mod_param(cut_part), (int)want);
            engine_bass_mod(cut_part, (int)want);
            motion_touch(PR(R_ENG, T_303, cut_part, engine_bass_mod_param(cut_part)));
            if (!mw)
                cut_part = -1;
        }
        mw_now = (int16_t)mw;
    }
    /* External MIDI bend / CC1 on a part's channel record like the wheels. */
    for (int v = 0; v < NBASS; ++v) {
        int t = engine_bass_ext_touch(v);
        if (t & 1) motion_touch(PR(R_ENG, T_303, v, engine_bass_is_wobble(v) ?
                                   ORIGINAL_MIAMI_PITCH_BEND : ORIGINAL_CHICAGO_PITCH_BEND));
        if (t & 2) motion_touch(PR(R_ENG, T_303, v, engine_bass_mod_param(v)));
    }
#if X0X_BASS_PRESET_PREVIEW
    engine_bass_wheel_owners((uint8_t)((bend_part >= 0 && bend_part < NBASS ? 1u << bend_part : 0u) |
                                      (cut_part >= 0 ? 1u << cut_part : 0u)));
    engine_bass_edit_hold(0);
#endif
}

/* < and >: the route and the hold repeat are in smk_arrows.h. Not if HARDWARE CALIBRATION gave them an FM-1 label.
 * - A menu list is open (GLO, the list of a page; also in clip mode): the value of the selected row one step
 *   down / up, as ALGORITHM. A held arrow repeats. Action rows do not run. ck_controls masks < and > then
 *   (smk_ck_knobs_owned is 0), so one press gives one step (CLP-27).
 * - No menu, clip mode off: one detent of SELECT back / forward for each press (the page), as on the other
 *   SMK-37 Pro ports. Clip mode, no menu: smk_arrows does nothing; the clip keys page takes < and > (CLP-76),
 *   and with no page ck_controls makes them Loopy's undo and redo (LOOP.Y Flow 1.0.19, CLP-52).
 *   In clip mode < and > never move the Loopy viewport: Loopy does not report clips outside its 8x5 APC box,
 *   so a legal move cannot be known, and moves to empty areas broke the pad map.
 * - HOME held (SELECT is the tempo): nothing. */
static void smk_arrows(void)
{
    static arw_t arw;
    static uint32_t menu_id;
    uint32_t now = fm1_in.buttons >> SMK_BTN_LEFT & 3u, i, route;
    int32_t d;
    if (ui_project_busy()) {
        (void)arw_frame(&arw, now, ARW_NONE, fm1_ms);
        return;
    }
    for (i = 0; i < NB; i++)
        if (panel.btn[i] == SMK_BTN_LEFT || panel.btn[i] == SMK_BTN_RIGHT)
            now &= ~(1u << (panel.btn[i] - SMK_BTN_LEFT));
    route = arw_route((uint32_t)ui_menu_open(), clip_grid_mode, (plat_buttons() >> B_HOME) & 1u);
    i = arw_menu_id(ui.view, (uint32_t)cur_page());
    if (clip_grid_mode && route == ARW_MENU && i != menu_id)
        arw_rearm(&arw, now);                     /* CLP-82: a held arrow does not edit the new list */
    menu_id = i;
    d = arw_frame(&arw, now, route, fm1_ms);
    if (!d)
        return;
    if (route == ARW_MENU) {
        if (ui_menu_arrow(d))
            arw_rearm(&arw, now);                 /* a held > or < that changed the GLOBAL section does not edit it */
    } else {
        uint32_t l = fm1__lock();
        fm1_in.enc_steps[panel.enc[EN_SELECT]] += (int16_t)(d * panel.dir[EN_SELECT]);
        fm1__unlock(l);
    }
}

/* --------------------------------------------- clip mode keybed (Loopy Pro) --- */
/* In clip mode the keybed plays MIDI notes to Loopy only: key -> SCALE -> CHORD -> ARP -> the CLIP KEYS
 * channel (GLO > MIDI) on USB and Bluetooth (apc_out). The logic is in smk_clip_keys.h.
 * The notes of a key come from its key number and the settings (ck_key_notes). A change that changes the
 * notes first ends the notes that sound, so a release always ends exactly the notes that its key sent.
 * A note that two keys hold ends when the last of the two keys goes up. No table of notes: key bit maps. */
typedef struct {
    uint8_t on, pg, fl, vel;          /* on: CK_M_* bits; pg: page and selected field; fl: CK_F_* bits; vel: the last
                                       * key velocity */
    uint8_t arp_note, ch, btn_prev, nk;   /* arp_note: note + 1 (0 = none); ch: the channel of all notes;
                                           * nk: keys in korder. ARP off: a strum (korder[0] the key, nk - 1
                                           * notes sent, acc the ms since the press); 0 = none */
    uint8_t tick, gate_left, ext_seen;
    volatile uint8_t off_req;         /* MIDI Stop, USB reset: all notes off (set in interrupts) */
    uint16_t step, last_ms;
    uint32_t acc;                     /* the internal arp clock (600000 = one tick) */
    uint32_t keys[2], snd[2];         /* bit k: key k is down / key k has notes that sound */
    uint8_t korder[8];                /* the keys of the arp, in press order (more keys: not in the arp) */
} ck_t;
static ck_t ck SMK_BIG;
void smk_ck_midi_stop(void) { ck.off_req = 1; }
/* a base register for ck (short code: no full address for each field) */
#include "fm1_opt.h"
#define CK_BASE ck_t *cp = &ck; FM1_BASE(cp)
#define CK_SET settings_t *sp = &proj.set
enum { CK_F_LATCH = 1u, CK_F_NRUSED = 2u, CK_F_BLE = 4u, CK_F_ACTIVE = 8u };
#define CK_BIT(map, k) (((map)[(k) >> 5] >> ((k) & 31u)) & 1u)

/* HUMAN timing: the note-ons that wait (main loop only). ck_qe: note | velocity << 7; ck_qt: the low 8 bits of
 * fm1_ms when it goes out. The channel is ck.ch: a channel change first sends all (ck_all_off). */
#define CK_QN 24u
static uint16_t ck_qe[CK_QN];
static uint8_t ck_qt[CK_QN], ck_qn;
static uint32_t ck_strum_keep[4];
static uint32_t ck_clip_live[4];
static void ck_q_run(uint32_t only);
/* LOOP.Y Flow 1.0.19 (23.12.2026, the owner's report): Loopy reads notes 94-97 on LOOP.Y Control as the
 * APC40's arrows (BANK UP, DOWN, RIGHT, LEFT) on the keys' channel too. An ARP octave up turned a held B5 into B6
 * (95, BANK DOWN), and Loopy moved its clips down a row until it or the keyboard restarted. The APC40's other
 * buttons above them, 98-103 (SHIFT, TAP TEMPO, NUDGE - and +, SESSION, BANK), get the same: a key note 94-103
 * (A#6-G7) goes to Loopy one octave lower (A#5-G6), whatever made it (a raised octave, CHORD, ARP, HUMAN). Its
 * note-off goes the same way, as every key note passes here or in ck_q_run. The TRS jack gets the note as played.
 * The buttons below 94 that sit in the keybed's range are not read on the keys' channel (CLIP KEYS CH 9-15). */
#define TZR_CK_ARROW_LO 94u
#define TZR_CK_ARROW_HI 103u
static inline uint32_t tzr_ck_fold(uint32_t st, uint32_t d1)
{
    uint32_t t = st & 0xF0u;
    return (t == 0x80u || t == 0x90u || t == 0xA0u) && d1 >= TZR_CK_ARROW_LO && d1 <= TZR_CK_ARROW_HI ? d1 - 12u : d1;
}
__attribute__((minsize)) static void ck_send(uint32_t st, uint32_t d1, uint32_t d2)
{
    if ((st & 0xF0u) == 0x80u)
        ck_q_run(d1 + 1u);                          /* a note-off never goes before its note-on */
    apc_out((st >> 4) | st << 8 | tzr_ck_fold(st, d1) << 16 | d2 << 24);   /* 1.0.19: no APC arrows */
    if (st < 0xF0u && (st & 0x0Fu) == ck.ch)       /* Tzr Flows: the keybed's channel to the TRS jack too */
        smk_trs_put((st >> 4) | st << 8 | d1 << 16 | d2 << 24);
}
/* LOOP.Y Flow 1.0.13: a wheel's message on the keys' channel (tzr_wheels_midi, before smk_wheels) */
CK_FN static void tzr_ck_wheel_send(uint32_t st, uint32_t d1, uint32_t d2) { ck_send(st | ck.ch, d1, d2); }
/* LOOP.Y Flow 1.0.1: knob k (0 = K1) of the bank that KNOB BANK picked, as an absolute value 0-127 on its CC */
CK_FN static void tzr_knob_cc(uint32_t k, int32_t d)
{
    uint8_t *v = &tzr_knob_val[smk_kbank ? 1 : 0][k & 7u];
    uint32_t a = (uint32_t)(d < 0 ? -d : d), dt = fm1_ms - tzr_knob_t[k & 7u];   /* LOOP.Y Flow 1.0.12: KNOB SENS */
    int32_t n;
    tzr_knob_t[k & 7u] = fm1_ms;
    if (a > 1u)
        dt /= a;                                    /* per detent */
    tzr_knob_run[k & 7u] = tzr_ksens_run(tzr_knob_run[k & 7u], dt, a);
    n = (int32_t)*v + d * (int32_t)tzr_ksens_mult(tzr_knob_sens, tzr_knob_run[k & 7u], dt, 127);
    n = n < 0 ? 0 : n > 127 ? 127 : n;
    if (n == (int32_t)*v)
        return;
    *v = (uint8_t)n;
    ck_send(TZR_CC_STATUS, TZR_KNOB_CC0(smk_kbank) + (k & 7u), (uint32_t)n);
    tzr_toast_set(TZR_TOAST_KNOB, (uint8_t)(k & 7u), (uint8_t)(TZR_KNOB_CC0(smk_kbank) + (k & 7u)), (uint8_t)n,
                  smk_kbank);                       /* the screen: which CC, the value */
}
/* send the note-ons that wait: only 0: the ones that are due (ck_q_due); note + 1: the ones of this note;
 * 0x100: all */
CK_FN static void ck_q_run(uint32_t only)
{
    uint32_t i, j, e;
    for (i = j = 0; i < ck_qn; i++) {
        e = ck_qe[i];
        if (only ? only > 0xFFu || (e & 127u) + 1u == only : ck_q_due(ck_qt[i], fm1_ms)) {
            apc_out(9u | (0x90u | ck.ch) << 8 | tzr_ck_fold(0x90u, e & 127u) << 16 | (e >> 7) << 24);   /* no arrows */
            smk_trs_put(9u | (0x90u | ck.ch) << 8 | (e & 127u) << 16 | (e >> 7) << 24);   /* Tzr Flows: TRS too */
            continue;
        }
        ck_qe[j] = (uint16_t)e;
        ck_qt[j++] = ck_qt[i];
    }
    ck_qn = (uint8_t)j;
}
/* LOOP.Y Flow: the clip keybed's octave, -3..+3 (OCT- / OCT+ in clip mode, ck_oct_step) */
static int8_t ck_oct;
/* the notes of key k with the settings now */
CK_FN static uint32_t ck_key_notes(uint32_t k, uint8_t *out)
{
    CK_BASE;
    CK_SET;
    /* LOOP.Y Flow 1.0.8: CHORD plays chords on the lowest octave of the keybed only (C3-B3, keys 0-11); the keys
     * above it play one note each, for a solo (in the scale when SCALE is on). The octave keys move the notes,
     * not the split. */
    uint32_t c = k < CK_CHORD_KEYS ? cp->on & CK_M_CHORD : 0u;
    if (!(cp->on & CK_M_SCALE) && !c) {
        out[0] = (uint8_t)(CK_BASE_NOTE + 12 * ck_oct + (int32_t)k);
        return 1u;
    }
    return ck_notes_f(CK_BASE_NOTE + 12 * ck_oct + (int32_t)k, ck_mask(sp->ck_scale, sp->ck_root), cp->on & CK_M_SCALE ? sp->ck_snap + 1u : 0u,
                      c ? (int32_t)sp->ck_chord : -1, c ? sp->ck_inv : 0u,
                      c && (cp->on & CK_M_SCALE) ? (uint32_t)sp->ck_x1 >> 6 & 1u : 0u, out);   /* (1.0.21: FOLLOW) */
}
CK_FN static void ck_arp_stop_note(void)
{
    CK_BASE;
    if (cp->arp_note) {
        ck_send(0x80u | cp->ch, cp->arp_note - 1u, 0u);
        cp->arp_note = 0;
    }
}
/* a note-on: the key velocity, HUMAN moves it by up to 4 x HUMAN at random and sends it 0 to 4 x HUMAN ms late
 * (a full queue: at once) */
CK_FN static void ck_on(uint32_t note)
{
    CK_BASE;
    uint32_t late, v = ck_human(proj.set.ck_x1 >> 3 & 7u, (fm1_ms ^ note << 8) * 2654435761u, cp->vel, &late);
    if (!late || ck_qn >= CK_QN) {
        ck_send(0x90u | cp->ch, note, v);
        return;
    }
    ck_qe[ck_qn] = (uint16_t)(note | v << 7);
    ck_qt[ck_qn++] = (uint8_t)(fm1_ms + late);
}
/* Non-ARP CLIP KEYS owns only pitches actually triggered or queued.
 * Queued HUMAN notes are flushed by ck_send before their matching NoteOff. */
CK_FN static void ck_clip_on(uint32_t note)
{
    if (CK_BIT(ck_clip_live, note))
        return;
    ck_clip_live[note >> 5] |= 1u << (note & 31u);
    ck_on(note);
}
CK_FN static void ck_clip_off(uint32_t note)
{
    CK_BASE;
    if (!CK_BIT(ck_clip_live, note))
        return;
    ck_clip_live[note >> 5] &= ~(1u << (note & 31u));
    ck_send(0x80u | cp->ch, note, 0u);
}
/* key k: note on (st 0x90), note off (0x80), or note off that keeps the notes of the other sounding keys
 * (0x81: a key release) */
CK_FN static void ck_key_send(uint32_t k, uint32_t st)
{
    CK_BASE;
    uint8_t out[CK_MAXN];
    uint32_t keep[4] = {0, 0, 0, 0}, n, i, q;
    /* Private dispatch bits: single-key events compare all other owners;
     * whole-voice off/on compares only earlier visited keys (one MIDI event per pitch). */
    if (st & 3u)
        for (q = 0; q < CK_NKEY; q++)
            if (q != k && CK_BIT(cp->snd, q) && (!(st & 2u) || q < k))
                for (i = 0, n = ck_key_notes(q, out); i < n; i++)
                    keep[out[i] >> 5] |= 1u << (out[i] & 31u);
    for (i = 0, n = ck_key_notes(k, out); i < n; i++)
        if (!CK_BIT(keep, out[i])) {
            if (st & 0x10u)
                ck_clip_on(out[i]);
            else
                ck_clip_off(out[i]);
        }
}
/* all keys that sound: note off (0x80) or on again (0x90), round a setting change */
CK_FN static void ck_voice(uint32_t st)
{
    CK_BASE;
    uint32_t k;
    /* Full revoice/panic supersedes any unfinished non-ARP strum. */
    if (!(cp->on & CK_M_ARP))
        cp->nk = 0;
    for (k = 0; k < CK_NKEY; k++)
        if (CK_BIT(cp->snd, k))
            ck_key_send(k, st | 3u);
}
/* All notes off: the keys, the arp note, the arp list */
CK_FN static void ck_all_off(void)
{
    CK_BASE;
    ck_q_run(0x100u);                                       /* (the notes that wait go out first) */
    ck_voice(0x80u);
    cp->snd[0] = cp->snd[1] = 0;
    ck_arp_stop_note();
    cp->nk = 0;
    memset(ck_clip_live, 0, sizeof ck_clip_live);
}

/* Project replacement ends notes using the old scale/chord and channel. Calibration,
 * Bluetooth ownership and Loopy's clip feedback are device state and are left in place. */
CK_FN void smk_project_reset(void)
{
    uint32_t i;
    /* Project reset discards HUMAN notes that never reached MIDI. Releasing
     * those queued pitches would cut unrelated Loopy voices sharing a note. */
    for (i = 0; i < ck_qn; i++) {
        uint32_t note = ck_qe[i] & 127u;
        ck_clip_live[note >> 5] &= ~(1u << (note & 31u));
        if (ck.arp_note == note + 1u)
            ck.arp_note = 0;
    }
    ck_qn = 0;
    ck_all_off();
    memset(&ck, 0, sizeof ck);
    ck.keys[0] = ((const volatile uint32_t *)&fm1_in.keys)[0];
    ck.keys[1] = ((const volatile uint32_t *)&fm1_in.keys)[1] & 0x1Fu;
    ck.btn_prev = 0x7Fu;
    ck.last_ms = (uint16_t)fm1_ms;
    ck_start_req = 0;
    for (i = 0; i < SMK_APC40_PAD_COUNT; i++) {
        if (clip_pad_active && clip_pad_note[i] != 0xFFu)
            apc_note(clip_pad_note[i], 0u);
        clip_pad_note[i] = 0xFFu;
    }
    clip_pad_keys = fm1_in.pnotes;
    clip_pad_active = clip_grid_mode;
    knob_bank_prev = (uint8_t)((fm1_in.buttons >> SMK_BTN_KNOB_BANK) & 1u);
    was_on = 0u;                                    /* redraw clip-key settings after the swap */
}
/* Finish the previous strum before snapshotting the tones owned by held keys.
 * Keep the snapshot through this strum: a previously held key might be released
 * before a shared delayed note, but its sounding pitch is now owned by this key. */
CK_FN static void ck_strum_snapshot(uint32_t key)
{
    CK_BASE;
    uint8_t out[CK_MAXN];
    uint32_t q, i, n;
    for (q = 0; q < 4u; q++)
        ck_strum_keep[q] = 0;
    for (q = 0; q < CK_NKEY; q++)
        if (q != key && CK_BIT(cp->snd, q))
            for (i = 0, n = ck_key_notes(q, out); i < n; i++)
                ck_strum_keep[out[i] >> 5] |= 1u << (out[i] & 31u);
}
/* STRUM (ARP off): the notes of the strum key, low to high, one each STRUM x 10 ms after the press.
 * dt: the ms since the last call (a big dt sends all the notes that wait). */
CK_FN static void ck_strum(uint32_t dt)
{
    CK_BASE;
    uint8_t out[CK_MAXN];
    uint32_t n, i, j, x, gap = (proj.set.ck_x2 >> 4) * 10u;
    if (!cp->nk)
        return;
    n = ck_key_notes(cp->korder[0], out);
    for (i = 1; i < n; i++)                                 /* (an inversion puts low notes up) */
        for (j = i, x = out[i]; j && out[j - 1u] > x; j--) {
            out[j] = out[j - 1u];
            out[j - 1u] = (uint8_t)x;
        }
    cp->acc += dt;
    for (; cp->nk <= n && (cp->nk - 1u) * gap <= cp->acc; cp->nk++)
        if (!CK_BIT(ck_strum_keep, out[cp->nk - 1u]))
            ck_clip_on(out[cp->nk - 1u]);
    if (cp->nk > n)
        cp->nk = 0;
}
CK_FN static void ck_press(uint32_t k, uint32_t vel)
{
    CK_SET;
    CK_BASE;
    cp->vel = (uint8_t)(vel ? vel : 1u);
    if (!(cp->on & CK_M_ARP)) {
        if ((sp->ck_x2 >> 4) && (cp->on & CK_M_CHORD)) {     /* STRUM: the last strum ends at once */
            ck_strum(1u << 20);
            ck_strum_snapshot(k);                       /* before the new physical owner is added */
            cp->snd[k >> 5] |= 1u << (k & 31u);
            cp->korder[0] = (uint8_t)k;
            cp->nk = 1;
            cp->acc = 0;
            ck_strum(0);
            return;
        }
        cp->snd[k >> 5] |= 1u << (k & 31u);
        ck_key_send(k, 0x91u);  /* bit 0 checks existing owners; ck_on emits real NoteOn */
        return;
    }
    cp->keys[k >> 5] ^= 1u << (k & 31u);                     /* (for a moment: the other keys only) */
    if ((cp->fl & CK_F_LATCH) && !(cp->keys[0] | cp->keys[1])) {
        ck_arp_stop_note();                                 /* LATCH: the first key after all keys up: a new list */
        cp->nk = 0;
    }
    cp->keys[k >> 5] ^= 1u << (k & 31u);
    if (!cp->nk) {
        cp->step = 0;
        cp->tick = (uint8_t)(CK_RATE_T[sp->ck_rate] - 1u);   /* the first step plays at the next tick */
        cp->acc = 599999u;
    }
    if (cp->nk < sizeof cp->korder)
        cp->korder[cp->nk++] = (uint8_t)k;
}
CK_FN static void ck_release(uint32_t k)
{
    CK_BASE;
    uint32_t i, j;
    if (CK_BIT(cp->snd, k)) {
        cp->snd[k >> 5] &= ~(1u << (k & 31u));
        ck_key_send(k, 0x81u);
    }
    if (!(cp->on & CK_M_ARP)) {                             /* (a strum of this key stops) */
        if (cp->korder[0] == k)
            cp->nk = 0;
        return;
    }
    if (cp->fl & CK_F_LATCH)
        return;
    for (i = j = 0; i < cp->nk; i++)
        if (cp->korder[i] != k)
            cp->korder[j++] = cp->korder[i];
    cp->nk = (uint8_t)j;
    if (!j)
        ck_arp_stop_note();
}
/* one arp step: the notes of the arp keys, sorted (not for PLAYED), then the note of this step */
CK_FN static void ck_arp_step(uint32_t rate, uint32_t pos)
{
    CK_BASE;
    CK_SET;
    uint8_t list[CK_ARPN], out[CK_MAXN];
    uint32_t n = 0, i, j, c;
    int note;
    for (i = 0; i < cp->nk && n < CK_ARPN; i++)
        for (j = 0, c = ck_key_notes(cp->korder[i], out); j < c && n < CK_ARPN; j++) {
            uint32_t x = out[j], p = n++;
            if (sp->ck_ord != CK_ORD_PLAYED)
                for (; p && list[p - 1u] > x; p--)
                    list[p] = list[p - 1u];
            list[p] = (uint8_t)x;
        }
    ck_arp_stop_note();
    if (!n)
        return;
    note = ck_arp_pick(list, n, sp->ck_ord, sp->ck_oct + 1u, pos, fm1_ms * 2654435761u >> 7);
    if (note >= 0) {
        ck_on((uint32_t)note);
        cp->arp_note = (uint8_t)(note + 1);
        j = rate * (sp->ck_gate + 1u) / 10u;                 /* gate 10-100 % of a step, at least 1 tick */
        cp->gate_left = (uint8_t)(j ? j : 1u);
    }
}
/* the arp clock: incoming MIDI clock while a tick came in the last 0.5 s, else the internal tempo */
CK_FN static void ck_arp(uint32_t dt)
{
    CK_SET;
    CK_BASE;
    uint32_t rate = CK_RATE_T[sp->ck_rate], ticks, e = apc_clock_count, rh = sp->ck_x2 & 15u;
    uint32_t sw = rate * 3u * (sp->ck_x1 & 7u) / 50u;      /* SWING: the odd steps start sw ticks late */
    if (ck_start_req) {                                     /* MIDI Start: the next tick is the downbeat */
        ck_start_req = 0;
        cp->tick = (uint8_t)(rate - 1u);
        cp->step = 0;
    }
    if (!(cp->on & CK_M_ARP)) {                             /* (acc and nk are the strum's) */
        cp->ext_seen = (uint8_t)e;
        ck_strum(dt);
        return;
    }
    if (apc_clock_seen && fm1_ms - apc_clock_last_ms <= 500u) {
        ticks = (uint8_t)(e - cp->ext_seen);
        ticks = ticks > 8u ? 0u : ticks;                    /* a jump (Start, Song Position): no burst */
        cp->acc = 0;
    } else {
        cp->acc += (dt < 100u ? dt : 100u) * (uint32_t)(seq.bpm * 240.0f);   /* ms x BPM x 240 */
        for (ticks = 0; cp->acc >= 600000u; ticks++)        /* (dt <= 100 ms: at most 12 ticks) */
            cp->acc -= 600000u;
    }
    cp->ext_seen = (uint8_t)e;
    while (ticks--) {
        if (cp->gate_left && !--cp->gate_left)
            ck_arp_stop_note();
        if (++cp->tick < (cp->step & 1u ? rate + sw : rate - sw))
            continue;
        cp->tick = 0;
        if (cp->nk) {                                       /* RHYTHM: a rest step plays no note */
            if (ck_rhy_hit(rh, cp->step))
                ck_arp_step(rate, ck_rhy_pos(rh, cp->step));
            cp->step++;
        }
    }
}
/* 1: clip mode and no menu on the screen: knobs 2-8 go to ck_controls (a stage or CC 48-54), X0X gets no knob turns */
uint8_t smk_ck_knobs_owned(void)
{
#if X0X_TZR_MON
    if (clip_grid_mode && ui.overlay == O_MON && !ui.help)
        return 1u;                       /* 1.0.9: also under the MIDI monitor, which shows what they send */
#endif
    return (uint8_t)(clip_grid_mode && ui.overlay == O_NONE && !ui.help);
}
static const char CK_MODE_N[] = "SCALE\0CHORD\0ARP";
static const uint16_t CK_MODE_C[3] = {RGB(90, 200, 255), RGB(255, 150, 40), RGB(130, 240, 90)};
#define CK_O(f) __builtin_offsetof(settings_t, f)
/* the editor fields (CK_E_*): the settings_t byte and the bit shift (the highest value: CK_FMAX); the names;
 * the value lists (0: a number) */
static const uint8_t CK_FLD[CK_NE][2] = {
    {CK_O(ck_root), 0}, {CK_O(ck_scale), 0}, {CK_O(ck_snap), 0}, {CK_O(ck_chord), 0}, {CK_O(ck_inv), 0},
    {CK_O(ck_x2), 4}, {CK_O(ck_ord), 0}, {CK_O(ck_rate), 0}, {CK_O(ck_oct), 0}, {CK_O(ck_gate), 0},
    {CK_O(ck_x1), 0}, {CK_O(ck_x1), 3}, {CK_O(ck_x2), 0}, {0, 0}, {0, 0}, {CK_O(ck_x1), 6}};   /* (FOLLOW: bit 6) */
static const char CK_FLD_N[] = "ROOT\0SCALE\0SNAP\0CHORD\0INV\0STRUM\0ORDER\0RATE\0OCT\0GATE\0SWING\0HUMAN\0RHYTHM\0LATCH\0ON\0FOLLOW";
static const char *const CK_LIST[CK_NE] = {CK_ROOT_N, CK_SCALE_N, "NEAR\0FILTER", CK_CHORD_N, "ROOT\0/1\0/2\0/3", 0,
                                            CK_ORD_N, CK_RATE_N, 0, 0, 0, 0, CK_RHY_N, "OFF\0ON", "OFF\0ON", "OFF\0SCALE"};
/* the mask of a field's bits (its highest value rounded up to 2^n - 1) */
CK_FN static uint32_t ck_fmask(uint32_t f)
{
    return (2u << (31 - __builtin_clz(CK_FMAX[f]))) - 1u;
}
CK_FN static uint32_t ck_get(uint32_t f)
{
    if (f == CK_E_LATCH)
        return ck.fl & CK_F_LATCH;
    if (f == CK_E_ON)
        return (ck.on >> ((ck.pg & 3u) - 1u)) & 1u;
    return (uint32_t)((const uint8_t *)&proj.set)[CK_FLD[f][0]] >> CK_FLD[f][1] & ck_fmask(f);
}
/* Set field f to v. A note field change ends the old notes and plays the new ones. */
CK_FN static void ck_set(uint32_t f, uint32_t v)
{
    CK_BASE;
    uint8_t *b = (uint8_t *)&proj.set + CK_FLD[f][0];
    uint32_t m = ck_fmask(f) << CK_FLD[f][1], nt = f <= CK_E_INV || f == CK_E_FOLLOW;
    cp->pg = (uint8_t)((cp->pg & 3u) | f << 4);
    ui.act_t = plat_ms();                                   /* (the autosave waits for quiet) */
    if (f == CK_E_ON) {
        uint32_t bit = 1u << ((cp->pg & 3u) - 1u);
        if (!!(cp->on & bit) != !!v) {
            ck_all_off();
            cp->on ^= (uint8_t)bit;
        }
        return;
    }
    if (f == CK_E_LATCH) {
        if (v != (cp->fl & CK_F_LATCH)) {
            cp->fl ^= CK_F_LATCH;
            if (!v)
                ck_all_off();
        }
        return;
    }
    if (!(cp->on & CK_M_ARP))
        cp->nk = 0;                                         /* (a strum: its key plays all its notes below) */
    if (nt)
        ck_voice(0x80u);
    *b = (uint8_t)((*b & ~m) | (v << CK_FLD[f][1] & m));
    if (nt)
        ck_voice(0x90u);
}
/* LOOP.Y Flow: a short OCT- / OCT+ press in clip mode moves the keybed one octave (-3..+3). Keys that are
 * held end their old notes and play the new ones, as a SCALE change does (ck_set). */
CK_FN static void ck_oct_step(int32_t d)
{
    CK_BASE;
    int32_t n = ck_oct + d;
    char t[4] = {'0', 0, 0, 0};
    if (n >= -3 && n <= 3) {
        ui.act_t = plat_ms();
        if (!(cp->on & CK_M_ARP))
            cp->nk = 0;
        ck_voice(0x80u);
        ck_oct = (int8_t)n;
        ck_voice(0x90u);
    }
    if (ck_oct) {
        t[0] = ck_oct < 0 ? '-' : '+';
        t[1] = (char)('0' + (ck_oct < 0 ? -ck_oct : ck_oct));
    }
    ui_say("KEYS OCTAVE ", t);
}
/* the text of value v of field f: a list name, or a number in buf */
CK_FN static const char *ck_val_txt(uint32_t f, uint32_t v, char *buf)
{
    const char *l = CK_LIST[f];
    if (l)
        return ck_nm(l, v);
    if (!v && (f == CK_E_STRUM || f == CK_E_HUMAN))
        return "OFF";
    v = f == CK_E_STRUM ? v * 10u : f == CK_E_OCT ? v + 1u : f == CK_E_GATE ? v * 10u + 10u
        : f == CK_E_SWING ? 50u + 3u * v : v;
    put_s(put_i(buf, (int)v), f == CK_E_STRUM ? "MS" : f == CK_E_GATE || f == CK_E_SWING ? "%" : "");
    return buf;
}
/* 1: a stage page is open. */
static uint32_t ck_page_on(void)
{
    return (ck.pg & 3u) != 0u;
}
/* SMC encoders edit the first eight visible clip fields. Navigation below also
 * reaches ARP LATCH. Faders keep the main mix levels and master filter here. */
int smk_ck_smc_turn(int n, int delta)
{
    uint32_t pg, f;
    int v;
    char name[20], value[12];
    if (!clip_grid_mode)
        return 0;
    if (!ck_page_on())
        return 1;                       /* the grid hides the X0X parameter page */
    pg = (ck.pg & 3u) - 1u;
    if (n < 0 || n >= (pg == 2u ? 8 : pg == 1u ? 5 : 4))   /* (1.0.21: CHORD has FOLLOW) */
        return 1;
    f = CK_PAGE_FIELDS[pg][n];
    v = (int)ck_get(f) + delta;
    v = v < 0 ? 0 : v > CK_FMAX[f] ? CK_FMAX[f] : v;
    if ((uint32_t)v != ck_get(f)) {
        ck_set(f, (uint32_t)v);
        mark_dirty();
    }
    put_s(name, ck_nm(CK_FLD_N, f));
    smc_ui_clip_show(n, name, ck_val_txt(f, ck_get(f), value));
    return 1;
}
/* SMC arrows select stages and edit the highlighted field; bank/channel buttons
 * select fields, including ARP's ninth field (LATCH). The grid consumes them too. */
int smk_ck_smc_nav(uint8_t note)
{
    int d = (note & 1u) ? 1 : -1;
    uint32_t pg = ck.pg & 3u, f;
    if (!clip_grid_mode || !((note >= 0x60 && note <= 0x63) ||
        note == 0x2E || note == 0x2F || note == 0x30 || note == 0x31 || note == 6))
        return 0;
    smc_ui_cancel();
    if (note == 6)
        ck.pg = 0;
    else if (note == 0x60 || note == 0x61)
        ck.pg = (uint8_t)(((int)pg + d + 4) % 4 | CK_E_ON << 4);
    else if (pg) {
        f = ck.pg >> 4;
        if (note == 0x2E || note == 0x2F || note == 0x30 || note == 0x31)
            ck.pg = (uint8_t)(pg | ck_page_field(pg, f, d) << 4);
        else {
            uint32_t v = ck_step(ck_get(f), d, CK_FMAX[f]);
            if (v != ck_get(f)) { ck_set(f, v); mark_dirty(); }
        }
    }
    ui.act_t = plat_ms();
    return 1;
}
/* knobs 2-5 of each stage (CLP-63): the field (CK_E_*), CK_NE = none */
static const uint8_t CK_KNOB[3][4] = {{CK_E_ROOT, CK_E_SCALE, CK_E_SNAP, CK_NE}, {CK_E_CHORD, CK_E_INV, CK_NE, CK_NE},
                                      {CK_E_ORD, CK_E_RATE, CK_E_OCT, CK_E_GATE}};
/* LOOP.Y Flow 1.0.19 (23.12.2026, the owner's request): a long press (0.6 s, as KNOB BANK and FADER BANK)
 * on SCALE, CHORD or ARP turns it ON or OFF without its page; a short press opens or closes the page, now when it
 * is let go. ARP pressed while NOTE REPEAT is held stays LATCH. The three buttons are lit while ON
 * (smk_ck_stage_on, ui.c leds). */
#define CK_LONG_MS 600u
static uint32_t ck_lp_t[3];
static uint8_t ck_lp_pend;                                  /* bit i: stage i went down, not long and not let go yet */
/* LOOP.Y Flow 1.0.19 (24.12.2026, the owner's request): PATCH is the one way out of every screen. Let go with no other
 * button pressed meanwhile (PATCH + SEQ REC / SEQ PLAY are Loopy's undo and redo), it closes a SCALE, CHORD or ARP page
 * when no menu is on the screen; a menu closes first (ui.c, B_HOME). Bit 0: PATCH down, bit 1: not alone. */
static uint8_t ck_patch_st;
/* LOOP.Y Flow 1.0.19 (24.12.2026, the owner's request): with no page and no menu, < is Loopy's undo and > its redo,
 * as PATCH + SEQ REC and PATCH + SEQ PLAY (smk_clip_history_button: note on at the press, note off at the release).
 * On a page < and > step the field, in a menu they move in it, as before. Bits 5 (<) and 6 (>): the note is on. */
static uint8_t ck_hist_on;
uint8_t smk_ck_stage_on(void) { return (uint8_t)(clip_grid_mode ? ck.on & 7u : 0u); }
/* A stage press opens or closes its page; PATCH closes it too. Knob 2 picks a field, knob 3 and < > change its value.
 * The ON field controls the stage. Knobs 4-8 keep their direct assignments when a page is open: on the ARP page
 * K8 is RATE (LOOP.Y Flow 1.0.19). */
CK_FN static void ck_controls(void)
{
    CK_BASE;
    static const uint8_t ROLE[4] = {B_SEL, B_ENV, B_ARP, B_LFO};   /* SCALE, CHORD, ARP, NOTE REPEAT */
    uint32_t raw = fm1_in.buttons, i, cur = 0, press, rel, f, own = smk_ck_knobs_owned(), v, nv;
    int32_t st;
    for (i = 0; i < 4u; i++)
        cur |= ((raw >> panel.btn[ROLE[i]]) & 1u) << i;
    cur |= (raw >> SMK_BTN_LEFT & 3u) << 5;                  /* < and > */
    press = cur & ~(uint32_t)cp->btn_prev;
    rel = (uint32_t)cp->btn_prev & ~cur;
    if (press || rel) smc_ui_cancel();
    cp->btn_prev = (uint8_t)cur;
    if (!own)
        press &= ~0x60u;                                    /* a menu: < and > belong to smk_arrows */
    for (i = 0; i < 2u; i++) {                              /* no page: < undo, > redo */
        uint32_t b = 0x20u << i;
        if ((press & b) && !(cp->pg & 3u)) {
            ck_hist_on |= (uint8_t)b;
            (void)smk_clip_history_button(i ? B_PLAY : B_REC, 1u, 1u);
        } else if ((rel & b) && (ck_hist_on & b)) {
            ck_hist_on &= (uint8_t)~b;
            (void)smk_clip_history_button(i ? B_PLAY : B_REC, 0u, 0u);
        }
    }
    if (press & 8u)
        cp->fl &= (uint8_t)~CK_F_NRUSED;
    if ((press & 4u) && (cur & 8u)) {                       /* NOTE REPEAT + ARP: LATCH */
        ck_set(CK_E_LATCH, !(cp->fl & CK_F_LATCH));
        cp->fl |= CK_F_NRUSED;
        ui_say("LATCH", cp->fl & CK_F_LATCH ? " ON" : " OFF");
    }
    ck_lp_pend |= (uint8_t)(press & ((cur & 8u) ? 3u : 7u));   /* (ARP with NOTE REPEAT held is LATCH, above) */
    for (i = 0; i < 3u; i++) {
        uint32_t bit = 1u << i;
        if (press & bit)
            ck_lp_t[i] = fm1_ms;
        if (!(ck_lp_pend & bit))
            continue;
        if ((cur & bit) && fm1_ms - ck_lp_t[i] >= CK_LONG_MS) { /* long: ON or OFF, no page */
            ck_lp_pend &= (uint8_t)~bit;
            ck_all_off();
            cp->on ^= (uint8_t)bit;
            ui.act_t = fm1_ms;
            ui_say(ck_nm(CK_MODE_N, i), cp->on & bit ? " ON" : " OFF");
        } else if (rel & bit) {                             /* short: the page, as before */
            ck_lp_pend &= (uint8_t)~bit;
            cp->pg = (uint8_t)ck_page_press(cp->pg, bit, 0u);
        }
    }
    {
        uint32_t pm = 1u << panel.btn[B_HOME];
        if (raw & pm)
            ck_patch_st = (uint8_t)(ck_patch_st | 1u | (raw & ~pm ? 2u : 0u));
        else if (ck_patch_st) {
            if (ck_patch_st == 1u && (cp->pg & 3u) && ui.overlay == O_NONE && !ui.help)
                cp->pg = 0;                                 /* PATCH alone: the page closes */
            ck_patch_st = 0;
        }
    }
    f = cp->pg >> 4;
    st = ck_rpt(own && ck_page_on() ? cur >> 5 & 3u : 0u, press >> 5 & 3u, fm1_ms, &ck_rpt_st);
    if (st) {                                               /* < >: the last field one step down / up */
        v = ck_get(f);
        nv = ck_step(v, st, CK_FMAX[f]);
        if (nv != v)                                        /* at an end: no step, the notes stay */
            ck_set(f, nv);
    }
    if ((rel & 8u) && !(cp->fl & CK_F_NRUSED)) {             /* NOTE REPEAT alone: panic */
        ck_all_off();
        ck_send(0xB0u | cp->ch, 123u, 0u);                   /* All Notes Off */
        ui_say("PANIC", 0);
    }
    v = (cp->pg & 3u) ? (cp->pg & 3u) - 1u : 3u;
    if (own)
        for (i = 0; i < NE; i++) {                          /* a stage: knobs 2-6, and K8 on the ARP page */
            int32_t d = fm1_enc_take(panel.enc[i]) * panel.dir[i];
            char n[12], t[12];
            if (!d)
                continue;
            smc_ui_cancel();
            ui.act_t = fm1_ms;                               /* CC turns also keep flash writes away from playing */
            if (v > 2u) {                                   /* no stage: a CC for MIDI Learn */
                tzr_knob_cc(i + 1u, d);                     /* LOOP.Y Flow: K2-K8 */
                continue;
            }
            if (i == 0u) {                                  /* knob 2: select the next or previous field */
                d %= v == 2u ? 9 : 4;                       /* bound work after a fast turn */
                while (d) {
                    f = ck_page_field(v + 1u, cp->pg >> 4, d);
                    cp->pg = (uint8_t)((cp->pg & 3u) | f << 4);
                    d += d > 0 ? -1 : 1;
                }
                ui_say(ck_nm(CK_FLD_N, f), ck_val_txt(f, ck_get(f), t));
                continue;
            }
            f = i == 1u ? cp->pg >> 4 : i == 2u ? CK_E_ON : i - 1u < 4u ? CK_KNOB[v][i - 1u] : CK_NE;
            if (v == 2u && i == 6u)
                f = CK_E_RATE;                              /* LOOP.Y Flow 1.0.19: K8 is RATE on the ARP page */
            if (f >= CK_NE)
                continue;
            d += (int32_t)ck_get(f);
            nv = cp->pg >> 4;
            ck_set(f, (uint32_t)(d < 0 ? 0 : d > CK_FMAX[f] ? CK_FMAX[f] : d));
            if (i == 2u)                                /* direct ON keeps knob 3 on the selected field */
                cp->pg = (uint8_t)((cp->pg & 15u) | nv << 4);
            put_s(put_s(n, ck_nm(CK_FLD_N, f)), " ");
            ui_say(n, ck_val_txt(f, ck_get(f), t));        /* for example "RATE 1/16" */
        }
}
/* All 37 raw keybed bits, including the ten keys outside X0X's 27-key panel. */
uint8_t smk_ck_keybed_held(void)
{
    const volatile uint32_t *keys = (const volatile uint32_t *)&fm1_in.keys;
    return (uint8_t)(clip_grid_mode && (keys[0] || (keys[1] & 0x1Fu)));
}
/* A frame may reach autosave before the clip poll consumes a new knob turn. */
uint8_t smk_ck_flash_busy(void)
{
    uint32_t i;
    if (smk_ck_keybed_held())
        return 1u;
    if (smk_ck_knobs_owned())
        for (i = 0; i < NE; i++)
            if (fm1_in.enc_steps[panel.enc[i]])
                return 1u;
    return 0u;
}
CK_FN int smk_project_active(void)
{
    return smk_ck_flash_busy() || fm1_in.pnotes || ck.snd[0] || ck.snd[1] ||
           ck.arp_note || ck.nk || ck_qn || ck_start_req;
}
/* ------- clip mode screen: the KEYS panel (the bottom strip) and the SCALE / CHORD / ARP page (main area) --- */
#include "app/smk_chord_detect.h"

/* Logical notes before ARP, STRUM and HUMAN. Raw keys also contain blocked keys and keys held through
 * all-notes-off, so use the sounding sources (or the arp's accepted list), never the physical key map. */
CK_FN static uint32_t ck_chord_state(ck_chord_input_t *chord)
{
    CK_BASE;
    uint8_t out[CK_MAXN];
    uint32_t arp = cp->on & CK_M_ARP, a, k, i, n, used = 0, latched = 0;
    chord->pcs = chord->upper_pcs = 0;
    chord->bass = chord->upper_bass = 0xFFu;
    for (a = 0; a < (arp ? cp->nk : CK_NKEY); a++) {
        k = arp ? cp->korder[a] : a;
        if (!arp && !CK_BIT(cp->snd, k))
            continue;
        for (i = 0, n = ck_key_notes(k, out); i < n && (!arp || used < CK_ARPN); i++, used++) {
            uint32_t note = out[i], bit = 1u << (note % 12u);
            if (note < chord->bass) {
                chord->upper_pcs = chord->pcs;
                chord->upper_bass = chord->bass;
                chord->bass = (uint8_t)note;
            } else if (note > chord->bass) {
                chord->upper_pcs |= (uint16_t)bit;
                if (note < chord->upper_bass)
                    chord->upper_bass = (uint8_t)note;
            }
            chord->pcs |= (uint16_t)bit;
            if (arp && (cp->fl & CK_F_LATCH) && !CK_BIT(cp->keys, k))
                latched = 1u;
        }
    }
    return latched;
}

/* No guessed chord for an unmatched set: show up to four pitch names, then + for the remaining notes. */
CK_FN static void ck_chord_text(const ck_chord_input_t *chord, char *text)
{
    ck_chord_result_t result;
    uint32_t pc, shown = 0;
    char *q = text;
    if (ck_chord_detect(chord, &result)) {
        ck_chord_format(&result, text, 32u);
        return;
    }
    for (pc = 0; pc < 12u; pc++)
        if (chord->pcs >> pc & 1u) {
            if (shown == 4u) {
                put_s(q, " +");
                return;
            }
            if (shown++)
                q = put_s(q, " ");
            q = put_s(q, ck_chord_note_name(pc));
        }
    if (!shown)
        put_s(text, "-");
}

static const uint8_t CK_WI[12] = {0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6};   /* the white key of each pitch class */
#define CK_BLK(k) (0x54Au >> (k) % 12u & 1u)                             /* 1: a black key */
/* the left x of key k on a keyboard drawing with white keys ww wide from x0 */
CK_FN static int32_t ck_key_x(uint32_t k, int32_t x0, int32_t ww)
{
    return x0 + (int32_t)(k / 12u * 7u + CK_WI[k % 12u]) * ww + (int32_t)CK_BLK(k) * (ww - ww * 3 / 10);
}
/* a keyboard of n keys from key 0 (C), the white keys ww wide and h high, key k in col[k] */
CK_FN static void ck_kbd(int32_t x0, int32_t y, int32_t ww, int32_t h, uint32_t n, const uint16_t *col)
{
    uint32_t k, pass;
    for (pass = 0; pass < 2u; pass++)
        for (k = 0; k < n; k++) {
            int32_t x = ck_key_x(k, x0, ww), bw = ww * 3 / 5;
            if (CK_BLK(k) != pass)
                continue;
            if (pass) {
                cv_rect(x - 1, y, bw + 2, h * 3 / 5 + 1, C_BLACK);
                cv_rect(x, y, bw, h * 3 / 5, col[k]);
            } else {
                cv_rect(x, y, ww - 1, h, col[k]);
            }
        }
}
/* 1: the arp follows the MIDI clock (a tick in the last 0.5 s), 0: the internal tempo (for the header) */
uint8_t smk_ck_ext(void)
{
    return (uint8_t)(apc_clock_seen && fm1_ms - apc_clock_last_ms <= 500u);
}
/* The KEYS panel (ui.c draw_knobs, clip mode, no menu or the MIDI monitor): the scale and chord names, the keybed,
 * the MIDI line, the stage chips and the arp's steps. *last: the last drawing's signature; force: draw anyway.
 * Return 1 when it drew on the canvas. */
uint8_t smk_ck_panel(uint32_t *last, uint32_t force)
{
    CK_BASE;
    CK_SET;
    uint8_t out[CK_MAXN];
    uint16_t kb[CK_NKEY];
    char t[64], *q;
    ck_chord_input_t chord;
    uint32_t latched = ck_chord_state(&chord);
    uint32_t k, i, n, sig = 2166136261u, m = ck_mask(sp->ck_scale, sp->ck_root);
    uint32_t arp = cp->on & CK_M_ARP, rh = sp->ck_x2 & 15u, len = rh ? (CK_RHY_T[rh] & 15u) + 1u : 8u;
    uint32_t pos = arp && cp->nk && cp->step ? (cp->step - 1u) % len + 1u : 0u;
    int32_t base = CK_BASE_NOTE + 12 * ck_oct;
    uint64_t lit = 0;                                       /* the notes that sound, where they are on the keybed */
    for (k = 0; k < CK_NKEY; k++)
        if (!arp && (CK_BIT(cp->snd, k) || (cp->nk && cp->korder[0] == k))) {
            n = ck_key_notes(k, out);
            for (i = 0; i < n; i++)
                if ((uint32_t)(out[i] - base) < CK_NKEY)
                    lit |= (uint64_t)1u << (out[i] - base);
        }
    if (cp->arp_note && (uint32_t)(cp->arp_note - 1 - base) < CK_NKEY)
        lit |= (uint64_t)1u << (cp->arp_note - 1 - base);
    for (i = 0; i < 12u; i++)
        sig = (sig ^ (&sp->ck_ch)[i]) * 16777619u;
    sig = (sig ^ (cp->on | (cp->fl & CK_F_LATCH) << 3 | (uint32_t)(uint8_t)ck_oct << 8 | (uint32_t)cp->pg << 20)) * 16777619u;
    sig = (sig ^ ((uint32_t)chord.pcs | (uint32_t)chord.upper_pcs << 16)) * 16777619u;
    sig = (sig ^ (chord.bass | (uint32_t)chord.upper_bass << 8 | latched << 16)) * 16777619u;
    sig = (sig ^ (uint32_t)lit) * 16777619u;
    sig = (sig ^ pos ^ (uint32_t)(lit >> 32) << 8) * 16777619u;
#if X0X_TZR_MIDILINE
    sig = (sig ^ tzr_mon_seq) * 16777619u;
#endif
    if (!force && sig == *last)
        return 0u;
    *last = sig;
    /* LOOP.Y Flow 1.0.9: the keybed itself. A line with the scale, the chord, the keys' channel and octave; all 37
     * keys with the notes that sound in coral, the chord octave (C3-B3) in orange when CHORD is on, the keys out of the
     * scale dark, the roots marked under their keys; what goes out as MIDI; the modes as pills, and the arp */
#if X0X_TZR_MIDILINE
#define TZR_KB_Y 17                      /* the keys over the MIDI line */
#define TZR_KB_H 31
#define TZR_PILL_Y 67
#else
#define TZR_KB_Y 19
#define TZR_KB_H 40
#define TZR_PILL_Y 66
#endif
    cv_begin(240, 82, TZR_BG);
    cv_rect(0, 0, 240, 1, TZR_LINE);
    q = put_s(put_s(put_s(t, ck_nm(CK_ROOT_N, sp->ck_root)), " "), ck_nm(CK_SCALE_N, sp->ck_scale));
    if (sp->ck_snap)
        put_s(q, " FILTER");
    ck_chord_text(&chord, t + 32);                          /* the scale, then the chord: smaller when long */
    {
        const felucca_font_t *f = tw(&FONT_S, t) + tw(&FONT_S, t + 32) > 162 ? &FONT_XS : &FONT_S;
        i = (uint32_t)cv_text(6, vc(f, 2, 14), f, t, cp->on & CK_M_SCALE ? CK_MODE_C[0] : TZR_MUTED);
        if (tw(f, t + 32) <= 168 - (int32_t)i)
            cv_text((int32_t)i + 8, vc(f, 2, 14), f, t + 32, chord.pcs ? CK_MODE_C[1] : TZR_MUTED);
    }
    q = put_i(put_s(t, "CH "), sp->ck_ch);
    put_i(put_s(q, ck_oct > 0 ? "  OCT +" : "  OCT "), ck_oct);
    text_r(234, vc(&FONT_T, 2, 14), &FONT_T, t, TZR_GREY);
    for (k = 0; k < CK_NKEY; k++) {
        uint32_t note = (uint32_t)(base + (int32_t)k), in = !(cp->on & CK_M_SCALE) || ck_in(m, note);
        uint32_t chordk = k < CK_CHORD_KEYS && (cp->on & CK_M_CHORD);
        kb[k] = lit >> k & 1u ? TZR_CORAL
              : CK_BLK(k) ? (chordk ? RGB(150, 88, 28) : in ? RGB(118, 122, 136) : RGB(22, 25, 33))
                          : (chordk ? RGB(255, 205, 150) : in ? RGB(236, 234, 228) : RGB(70, 75, 88));
        if (note % 12u == sp->ck_root)                      /* the roots */
            cv_rect(ck_key_x(k, 9, 10) + (CK_BLK(k) ? 1 : 2), TZR_KB_Y + TZR_KB_H + 2, 5, 2, CK_MODE_C[0]);
    }
    ck_kbd(9, TZR_KB_Y, 10, TZR_KB_H, CK_NKEY, kb);
#if X0X_TZR_MIDILINE
    tzr_midi_line(53, 12);
#endif
    for (i = 0; i < 4u; i++) {                              /* SCALE CHORD ARP LATCH */
        uint32_t on = i < 3u ? cp->on >> i & 1u : cp->fl & CK_F_LATCH;
        uint16_t c = i < 3u ? CK_MODE_C[i] : C_AMB;
        int32_t x = 5 + (int32_t)i * 45;
        rbox(x, TZR_PILL_Y, 42, 13, 6, on ? c : TZR_BAND);
        text_c(x + 21, vc(&FONT_T, TZR_PILL_Y, 13), &FONT_T, i < 3u ? ck_nm(CK_MODE_N, i) : "LATCH", on ? C_BLACK : dim(c, 12));
        if ((cp->pg & 3u) == i + 1u)                        /* the page on the screen */
            cv_rect(x + 8, 81, 26, 1, C_WHITE);
    }
    if (arp) {                                              /* the arp: its order and rate, the step now */
        q = put_s(put_s(put_s(t, ck_nm(CK_ORD_N, sp->ck_ord)), " "), ck_nm(CK_RATE_N, sp->ck_rate));
        cv_text(186, vc(&FONT_T, TZR_PILL_Y - 1, 8), &FONT_T, t, CK_MODE_C[2]);
        for (i = 0; i < len && i < 8u; i++)
            rbox(186 + (int32_t)i * 6, TZR_PILL_Y + 9, 4, 4, 2, i + 1u == pos ? C_WHITE : ck_rhy_hit(rh, i) ? dim(CK_MODE_C[2], 9) : TZR_LINE);
    }
    return 1u;
}
/* The stage settings and a plain keybed. The keybed plays MIDI; its colours do not encode field values. */
static void ck_page_draw(void)
{
    CK_BASE;
    char t[12];
    uint16_t col[CK_NKEY];
    uint32_t pg = (cp->pg & 3u) - 1u, k, n, count = pg == 2u ? 9u : pg == 1u ? 5u : 4u;
    uint16_t c = CK_MODE_C[pg];
    text_c(120, vc(&FONT_T, 124, 12), &FONT_T, "KNOB2 FIELD  KNOB3 / < > VALUE  KEYS PLAY", C_GRAY);
    for (n = 0; n < count; n++) {
        uint32_t f = CK_PAGE_FIELDS[pg][n];
        int32_t fx = 4 + (int32_t)(n / 5u) * 120, fy = 2 + (int32_t)(n % 5u) * 12;
        const char *nm = ck_nm(CK_FLD_N, f);
        if (f == (uint32_t)cp->pg >> 4)
            rbox(fx - 2, fy, 116, 12, 3, dim(c, 4));
        cv_text(fx, vc(&FONT_T, fy, 12), &FONT_T, nm, C_GRAY);
        cv_text(fx + 44, vc(&FONT_XS, fy, 12), &FONT_XS, ck_val_txt(f, ck_get(f), t), C_WHITE);
    }
    text_c(120, vc(&FONT_T, 64, 10), &FONT_T, "PLAY KEYS", c);
    for (k = 0; k < CK_NKEY; k++)
        col[k] = CK_BIT(cp->keys, k) ? c : CK_BLK(k) ? RGB(25, 25, 25) : RGB(60, 60, 60);
    ck_kbd(10, 76, 10, 46, CK_NKEY, col);
}
/* every main loop pass (also between frames, for the arp timing) */
CK_FN void smk_ck_poll(void)
{
    CK_SET;
    CK_BASE;
    uint32_t now = fm1_ms, k, on = clip_grid_mode, ble = plat_ble_state() == PLAT_BLE_CONNECTED ? CK_F_BLE : 0u;
    uint32_t dt = (uint16_t)(now - cp->last_ms);
    cp->last_ms = (uint16_t)now;
    if (ui_project_busy()) {
        cp->keys[0] = ((const volatile uint32_t *)&fm1_in.keys)[0];
        cp->keys[1] = ((const volatile uint32_t *)&fm1_in.keys)[1] & 0x1Fu;
        cp->btn_prev = 0x7Fu;
        cp->ext_seen = (uint8_t)apc_clock_count;
        ck_start_req = 0;
        return;
    }
    if (cp->off_req || (cp->fl & ~ble & CK_F_BLE)) {          /* MIDI Stop, USB reset, Bluetooth drop: all notes off */
        cp->off_req = 0;
        ck_all_off();
    }
    cp->fl = (uint8_t)((cp->fl & ~CK_F_BLE) | ble);
    if (!on) {
        if (cp->fl & CK_F_ACTIVE) {                          /* clip mode exit: all notes off, the page closes */
            ck_all_off();
            cp->pg = 0;                                     /* LOOP.Y Flow 1.0.19 (24.12.2026, the owner's request): */
        }                                                   /* SCALE, CHORD, ARP and LATCH stay for the next entry */
        cp->fl = (uint8_t)((cp->fl & CK_F_LATCH) | ble | CK_F_NRUSED);   /* LOOP.Y Flow 1.0.19: LATCH stays too */
        ck_patch_st = 2u;                                    /* (a PATCH held at entry closes nothing) */
        if (ck_hist_on & 0x20u)                              /* (an undo or redo still held: its note off) */
            (void)smk_clip_history_button(B_REC, 0u, 0u);
        if (ck_hist_on & 0x40u)
            (void)smk_clip_history_button(B_PLAY, 0u, 0u);
        ck_hist_on = 0;
        cp->ext_seen = (uint8_t)apc_clock_count;
        cp->btn_prev = 0x7Fu;                                /* a button held at entry acts only after its release */
    } else {
        if (smk_ck_keybed_held())
            ui.act_t = now;                                 /* a held clip key keeps autosave quiet */
        if (!(cp->fl & CK_F_ACTIVE)) {
            cp->fl |= CK_F_ACTIVE;
            was_on = 0u;
        }
        if (cp->ch != sp->ck_ch - 1u) {                     /* a new CLIP KEYS CH: all notes off */
            ck_all_off();                                   /* (on the old channel) */
            cp->ch = (uint8_t)(sp->ck_ch - 1u);
        }
        tzr_keys_ch = (uint8_t)(cp->ch + 1u);               /* LOOP.Y Flow: the CC map shows it */
        ck_controls();
    }
    for (k = 0; k < CK_NKEY; k++) {                         /* (out of clip mode: keys held at entry do not play) */
        uint32_t bit = 1u << (k & 31u), *pk = &cp->keys[k >> 5];
        uint32_t d = ((const volatile uint32_t *)&fm1_in.keys)[k >> 5] & bit;
        int w;
        if (d == (*pk & bit))
            continue;
        *pk ^= bit;
        if (!on)
            continue;
        ui.act_t = now;                                     /* a release also starts the quiet interval */
        if (!d) {
            ck_release(k);
            continue;
        }
        w = k >= SMK_KEY_F3 && k < SMK_KEY_F3 + NKEYS ? KEY_WHITE[k - SMK_KEY_F3] : -1;
        if (w >= 0 && ((fm1_in.pnotes >> (k - SMK_KEY_F3)) & 1u))   /* a held pad blocks its white key */
            continue;
        ck_press(k, fm1_in.key_vel[k]);                    /* the page never steals keybed notes */
    }
    if (on) {
        ck_arp(dt);
        ck_q_run(0);                                        /* HUMAN: the note-ons that are due */
    }
}

/* LOOP.Y Flow 1.0.11: the drum pads also between frames (each main loop pass): a hit goes out at once, not at the next
 * frame (up to 16 ms later). As the frame: no hit while a project is busy, in PAD COLOURS or while Loopy's pads are
 * clips (then their Note Offs only) */
static void smk_pad_poll(void)
{
    uint32_t play = !ui_project_busy() && (!clip_grid_mode || tzr_loopy_drums);
#if X0X_DEV_PADCAL
    play = play && !padcal.on;
#endif
    tzr_pad_drum_frame(play);
}
/* every frame, after ui_frame; the wheels also between frames. The 10 outer keys (C3..E3, G#5..C6) have no
 * X0X role: their events are dropped. */
/* pads as a step grid (steps, patterns: 1-8 top row) unless they play notes (a 303's REC keyboard) */
static void smk_grid(void)
{
    smk_pad_grid = (uint8_t)(clip_grid_mode || tzr_pad_drums || ui.view == V_HOME || ui.view == V_SONG ||
                             drum_mix_page() >= 0 ||
                             (ui.btn & (1u << B_HOME | 1u << B_SAVE)) || !(is_303() && ui.rec));
    if (clip_grid_mode)
        smk_pad_piano = 0;
}

/* The pad calibration page on the LCD (CLP-79, ui.c draw_main): the 16 target colours (APC40_LCD565) in
 * the layout of the pads, a white frame on the selected pad, a dot on each entry marked ok, then the
 * palette entry (velocity) and the name of the selected pad, and its boost (SEQ REC: real level). */
#if X0X_DEV_PADCAL
uint8_t smk_padcal_draw(uint32_t w, uint32_t h)
{
    uint8_t e = smk_padcal_entry(padcal.page, padcal.sel), i, s = padcal.real ? 0u : smk_padcal_boost_shift(APC40_LCD565[e]);
    uint32_t sig = smk_padcal_word(&padcal, e) ^ (uint32_t)(padcal.sel | padcal.page << 4) << 25 ^
                   (uint32_t)(padcal.tl | padcal.orient << 4 | padcal.real << 5) * 2654435761u;
    char t[32], *q;
    if (sig == padcal_sig)                        /* only the selected entry, the pad and the page change */
        return 0u;
    padcal_sig = sig;
    cv_begin(w, h, C_BLACK);
    cv_band(0, (int32_t)h);
    if (padcal.orient) {
        cv_text(4, 70, &FONT_S, "pad 1 top-left?", C_WHITE);
        return 1u;
    }
    for (i = 0; i < SMK_PADCAL_PADS; i++) {
        int32_t x = (int32_t)(i & 7u) * 30, y = (int32_t)(i >> 3) * 30;
        uint8_t n = smk_padcal_entry(padcal.page, i);
        uint16_t c = i == padcal.sel ? smk_padcal_boost565(APC40_LCD565[n], s) : APC40_LCD565[n];
        if (i == padcal.sel)
            cv_rect(x, y, 30, 30, C_WHITE);
        cv_rect(x + 3, y + 3, 24, 24, c);
        if (smk_padcal_is_ok(&padcal, n))
            cv_rect(x + 12, y + 12, 6, 6, smk_padcal_dot565(c));   /* black on a light square */
    }
    q = put_s(put_s(put_s(put_i(put_s(t, "#"), e), " "), PADCAL_HUE[PADCAL_NAME[e] >> 3]), " ");
    put_s(q, PADCAL_SHADE[PADCAL_NAME[e] & 7u]);
    cv_text(4, 70, &FONT_S, t, C_WHITE);
    put_i(put_s(t, "BOOST X"), 1u << s);
    cv_text(4, 92, &FONT_S, padcal.real ? "REAL LEVEL" : t, C_WHITE);   /* SEQ REC toggles */
    return 1u;
}
/* GLOBAL > SYSTEM > PAD COLOURS (ui.c run_action). The row is not in the list in clip mode: the clip keys
 * own the knobs there. */
void smk_padcal_enter(void)
{
    if (clip_grid_mode)                           /* (clip mode came on while the list was open) */
        return;
    smk_padcal_start(&padcal, APC40_LCD565, PAD_GAMMA_LUT, PAD_GAIN_Q8, PAD_FLOOR_LEVEL);
    padcal_btn = fm1_in.buttons;
    padcal_pads = fm1_in.pnotes;
    padcal_sig = ~0u;
    say("PAD COLOURS", 0);
}
/* The pad calibration frame (CLP-79). The UI gets no buttons, keys or knobs meanwhile (plat_fm1.c, ui.c).
 * First the orientation page: K2 moves the white light, SEQ PLAY confirms it as top-left (smk_padcal_phys).
 * A pad selects its entry. K2 / K3 / K4 nudge R / G / B. PLAY marks ok. OCT- / OCT+ change the page.
 * PATCH or GLOBE ends it on the release, so the UI does not see that button. */
static void smk_padcal_frame(void)
{
    uint32_t b = fm1_in.buttons, p = fm1_in.pnotes, down = b & ~padcal_btn, i;
    if (padcal_btn & ~b & (1u << panel.btn[B_HOME] | 1u << panel.btn[B_GLO]))
        padcal.on = 0u;
    for (i = 0; i < SMK_PADCAL_PADS; i++)
        if (p & ~padcal_pads & (1u << SMK_WHITE_NOTE[i]))
            padcal.sel = smk_padcal_phys(padcal.tl, (uint8_t)i);
    padcal_btn = b;
    padcal_pads = p;
    if (down & (1u << panel.btn[B_PLAY])) {
        if (padcal.orient)
            padcal.orient = 0u;                  /* the lit pad is top-left: page 1 */
        else
            smk_padcal_mark(&padcal);
    }
    if (down & (1u << panel.btn[B_REC]))
        padcal.real ^= 1u;                       /* the selected LCD square: boost or real level */
    if (down & (1u << panel.btn[B_OCTDN]))
        padcal.page = smk_padcal_page_step(padcal.page, -1);
    if (down & (1u << panel.btn[B_OCTUP]))
        padcal.page = smk_padcal_page_step(padcal.page, 1);
    for (i = 0; i < NE; i++) {                   /* all knobs: the others do not act after the end */
        int32_t d = fm1_enc_take(panel.enc[i]) * panel.dir[i];
        if (d && padcal.orient && !i)
            smk_padcal_orient_turn(&padcal, d);
        else if (d && i < 3u && !padcal.orient)
            smk_padcal_turn(&padcal, (uint8_t)i, d);
    }
    smk_pad_grid = 1u;
    for (i = 0; i < SMK_PADCAL_PADS; i++) {      /* level / 2: as a lit clip pad (smk_pads) */
        const uint8_t *c = padcal.rgb[smk_padcal_entry(padcal.page, (uint8_t)i)];
        uint8_t ph = smk_padcal_phys(padcal.tl, (uint8_t)i), w = !i ? 127u : 0u;
        if (padcal.orient)                       /* the orientation page: only reading position 0, white */
            padled_set(ph, w, w, w);
        else
            padled_set(ph, c[0] >> 1, c[1] >> 1, c[2] >> 1);
    }
    padled_flush();
}
#endif

/* LOOP.Y Flow: knob 1 in clip mode, with no stage page and no menu, sends CC 110 (bank A) or CC 102 (bank B),
 * like knobs 2-8. It runs before the main loop reads MASTER, so MASTER keeps its last level. */
CK_FN static void ck_knob1(void)
{
    CK_BASE;
    int32_t d;
    if (!smk_ck_knobs_owned() || (cp->pg & 3u))
        return;
    d = fm1_enc_take(SMK_ENC_MASTER);
    if (!d)
        return;
    smc_ui_cancel();
    ui.act_t = fm1_ms;
    tzr_knob_cc(0u, d);
}
/* Clip mode on or off (a KNOB BANK hold, and LOOP.Y Flow's start in clip mode). */
static void smk_clip_set(uint8_t on)
{
    extern void engine_clip_midi_flush(void);
    uint32_t f = irq_save();
    /* Entry releases old output; exit discards notes suppressed in clip mode. */
    engine_clip_midi_flush();
    clip_grid_mode = on ? 1u : 0u;
    irq_restore(f);
    if (clip_grid_mode) {
        extern void smk_clip_enter_cleanup(void);
        smk_clip_enter_cleanup();
        smk_apc_clip_entered();
    }
    say(clip_grid_mode ? "LOOPY CLIPS" : "LP OFF", 0);
}

/* Resolve mode ownership before either UI input path can dispatch REC or PLAY.
 * LOOP.Y Flow: holding KNOB BANK for 0.6 s toggles clip mode (once per hold). A shorter press toggles the
 * knob bank in clip mode, and outside clip mode it says how to get there. */
#define SMK_KBANK_HOLD_MS 600u
static void smk_clip_mode_poll(void)
{
    static uint32_t t0;
    static uint8_t held_done = 1u;                  /* a button held at power-on does nothing */
    if (ui_project_busy()) {
        knob_bank_prev = (uint8_t)((fm1_in.buttons >> SMK_BTN_KNOB_BANK) & 1u);
        held_done = 1u;                             /* a press that met a busy project does nothing */
        return;
    }
#if X0X_DEV_PADCAL
    if (padcal.on)
        return;
#endif
    uint8_t down = (uint8_t)((fm1_in.buttons >> SMK_BTN_KNOB_BANK) & 1u);
    if (down && !knob_bank_prev) {
        t0 = fm1_ms;
        held_done = 0u;
    } else if (down && !held_done && fm1_ms - t0 >= SMK_KBANK_HOLD_MS) {
        held_done = 1u;
        smk_clip_set(!clip_grid_mode);
    } else if (!down && knob_bank_prev && !held_done) {
        held_done = 1u;
        if (clip_grid_mode) {
            smk_kbank ^= 1u;
            say(smk_kbank ? "KNOBS B: CC 102-109" : "KNOBS A: CC 110-117", 0);   /* (1.0.12: swapped) */
            tzr_toast_set(TZR_TOAST_MAP, 0u, 0u, 0u, smk_kbank);   /* LOOP.Y Flow: the CC map on the screen */
        } else {
            say("HOLD FOR LOOPY", 0);
        }
    }
    knob_bank_prev = down;
}

CK_FN static void smk_frame(void)
{
    extern void ui_brk_page_keys(unsigned keys, int allowed);
    unsigned outer = (unsigned)((fm1_in.keys >> 1) & 1u) | (unsigned)((fm1_in.keys >> 2) & 2u) |
        (unsigned)((fm1_in.keys << 2) & 4u) | (unsigned)((fm1_in.keys << 1) & 8u);
    int allow_pages = !clip_grid_mode;
#if X0X_DEV_PADCAL
    allow_pages = allow_pages && !padcal.on;
#endif
    ui_brk_page_keys(outer, allow_pages);
    if (ui_project_busy()) {
        smk_arrows();
        smk_faders();
        clip_pad_keys = fm1_in.pnotes;
        tzr_pad_drum_frame(0);                         /* (1.0.10: a drum pad let go meanwhile: its Note Off; no hit) */
        return;
    }
#if X0X_DEV_PADCAL
    if (padcal.on) {
        smk_padcal_frame();
        tzr_pad_drum_frame(0);
        return;
    }
#endif
    smk_arrows();
    (void)smk_clip_map_refresh();
    smk_faders();
    smk_wheels();
    tzr_wheels_midi();                          /* LOOP.Y Flow 1.0.13: Loopy mode's wheels as MIDI */
    /* Local clip view navigation. */
    {
        /* LOOP.Y Flow: a short OCT- / OCT+ press moves the clip keybed one octave down / up (ck_oct_step).
         * Holding one for 0.6 s moves the local view down / up by one 8x2 view (the pad bank; the move stays in
         * the latched clip footprint). Both held: nothing here (the 5 s update gesture). plat_buttons hides these
         * buttons from the X0X UI in clip mode, so they have no other effect. */
        {
            static uint32_t oct_prev, oct_t0;
            static uint8_t oct_used = 1u;
            uint32_t dn = 1u << panel.btn[B_OCTDN], up = 1u << panel.btn[B_OCTUP];
            uint32_t oct_now = fm1_in.buttons & (dn | up);
            uint32_t oct_pressed = oct_now & ~oct_prev, oct_released = oct_prev & ~oct_now;
            oct_prev = oct_now;
            if (!clip_grid_mode) {
                oct_used = 1u;                      /* a press from before clip mode does nothing */
            } else {
                if (oct_pressed) {
                    oct_t0 = fm1_ms;
                    oct_used = 0u;
                }
                if (oct_now == (dn | up)) {
                    oct_used = 1u;
                } else if (oct_now && !oct_used && fm1_ms - oct_t0 >= 600u) {
                    oct_used = 1u;
                    apc_view = smk_apc40_view_after_move(apc_cols, apc_rows, apc_view, (oct_now & dn) ? -1 : 1);
                    if (smk_apc40_view_count(apc_cols, apc_rows) > 1u) {
                        /* the two rows on the pads now, numbered as in Loopy (1 = the top row; the source
                         * rows count from the bottom, as the APC40's notes 0-7) */
                        char rows_txt[4];
                        uint32_t r0 = (uint32_t)apc_origin_row + smk_apc40_view_row_start(apc_cols, apc_rows, apc_view);
                        if (r0 > SMK_APC40_SOURCE_ROWS - 2u)
                            r0 = SMK_APC40_SOURCE_ROWS - 2u;
                        rows_txt[0] = (char)('0' + SMK_APC40_SOURCE_ROWS - 1u - r0);
                        rows_txt[1] = '-';
                        rows_txt[2] = (char)('0' + SMK_APC40_SOURCE_ROWS - r0);
                        rows_txt[3] = 0;
                        say("PADS: ROWS ", rows_txt);
                    } else {
                        say("PADS: ALL CLIPS", 0);
                    }
                } else if (oct_released && !oct_now && !oct_used) {
                    oct_used = 1u;
                    ck_oct_step((oct_released & dn) ? -1 : 1);
                }
            }
        }
    }
    if (clip_grid_mode && !tzr_loopy_drums) {         /* (1.0.10: Loopy's drum pads go below, as the drum machine's) */
        smk_pad_piano = 0;   /* force direct white map, ignore piano layout */
        tzr_pad_drum_frame(0);                         /* (the drum pads' Note Offs; a pad held at a switch does not play) */
        /* simple pad press: send note on rising edge, note-off on falling */
        if (!clip_pad_active) {
            clip_pad_keys = fm1_in.pnotes;   /* suppress false rising edges from pads held at entry */
            for (uint32_t i = 0; i < SMK_APC40_PAD_COUNT; i++)
                clip_pad_note[i] = 0xFFu;
            clip_pad_active = 1u;
        }
        uint32_t now = fm1_in.pnotes, edge = now & ~clip_pad_keys, fall = clip_pad_keys & ~now;
        clip_pad_keys = now;
        for (uint32_t i = 0; i < SMK_APC40_PAD_COUNT; i++) {
            uint32_t bit = 1u << SMK_WHITE_NOTE[i];
            if (edge & bit) {
                extern void midi_send_note(uint32_t note, uint32_t vel);
                uint8_t logical = smk_apc40_logical_pad_for_physical((uint8_t)i);
                uint8_t note = smk_apc40_note_for_pad_view(apc_cols, apc_rows, apc_origin_col,
                                                            apc_origin_row, apc_view, logical);
                if (note != 0xFFu && apc_led_velocity[note] != 0u) {
                    static uint8_t last_note = 0xFFu;
                    static uint32_t last_ms;
                    clip_pad_note[i] = note;
                    apc_note(note, fm1_in.pad_vel[i]);
                    if (note == last_note && fm1_ms - last_ms < TZR_DOUBLE_PRESS_MS) {   /* 1.0.19: a double press */
                        uint32_t f = irq_save();
                        tzr_has_clip &= ~((uint64_t)1u << note);    /* Loopy deletes the clip: no mark */
                        tzr_del_note = note;
                        tzr_del_ms = fm1_ms;
                        irq_restore(f);
                        last_note = 0xFFu;
                    } else {
                        last_note = note;
                        last_ms = fm1_ms;
                    }
                }
            }
            if ((fall & bit) && clip_pad_note[i] != 0xFFu) {
                extern void midi_send_note(uint32_t note, uint32_t vel);
                apc_note(clip_pad_note[i], 0u);
                clip_pad_note[i] = 0xFFu;
            }
        }
    } else {
        if (clip_pad_active) {
            /* mode exit: send note-off only for pads that received a note-on */
            for (uint32_t i = 0; i < SMK_APC40_PAD_COUNT; i++) {
                if (clip_pad_note[i] != 0xFFu) {
                    extern void midi_send_note(uint32_t note, uint32_t vel);
                    apc_note(clip_pad_note[i], 0u);
                    clip_pad_note[i] = 0xFFu;
                }
            }
            clip_pad_active = 0;
            clip_pad_keys = 0;
        }
        tzr_pad_drum_frame(1);                      /* LOOP.Y Flow 1.0.9: PADS: DRUMS (1.0.10: in Loopy too) */
    }
    smk_grid();
    smk_pads();
}
#endif

/* ------------------------------------------------------------- boot --- */
#define BOOTGUARD_MAGIC 0x42475244u
/* Retained RAM can change outside the C program across reset. Keep its full-width ABI under LTO. */
volatile struct bootguard_s bootguard __attribute__((section(".noinit")));   /* declared in x0x.c (ota_commit) */

static void hexs(char *b, uint32_t v)
{
    uint32_t i;
    for (i = 0; i < 8u; i++)
        b[i] = "0123456789ABCDEF"[(v >> (28u - 4u * i)) & 15u];
    b[8] = 0;
}

static void fm1_fault(const fm1_crash_t *c)
{
    char b[12];
    uint32_t t0;
    fm1_audio_stop();
    lcd_fill(0, 0, 240, 240, RGB(160, 0, 0));
    draw_text_box(0, 8, 240, &FONT_S, TZR_NAME " CRASH", C_WHITE, 1);
    hexs(b, c->vec);
    draw_text_box(10, 40, 220, &FONT_S, b, C_WHITE, 0);
    hexs(b, c->pc);
    draw_text_box(10, 60, 220, &FONT_S, b, C_WHITE, 0);
    hexs(b, c->emu);
    draw_text_box(10, 84, 220, &FONT_S, b, C_WHITE, 0);
    hexs(b, c->dbg);
    draw_text_box(10, 102, 220, &FONT_S, b, C_WHITE, 0);
    hexs(b, c->rets);
    draw_text_box(10, 120, 220, &FONT_S, b, C_WHITE, 0);
    t0 = fm1_ticks();
    while ((uint32_t)(fm1_ticks() - t0) < 4000u * 1000u * FM1_TICKS_PER_US)
        ;
    fm1_reboot();
}

static void enter_uboot(const char *why)
{
    fm1_audio_stop();
    lcd_fill(0, 0, 240, 240, C_BLACK);
    draw_text_box(0, 110, 240, &FONT_S, why, C_WHITE, 1);
    fm1_delay_ms(20);
    usb_detach();
    fm1_delay_ms(30);
    bootguard.pending = 0;                          /* intentional reset: not a failed boot */
    fm1_enter_uboot();
}

/* Main-loop pre-admission only, not a supported capture dispatcher. Watchdog
 * and USB retry keep running, but no normal UI/storage/editor work is admitted.
 * An eventual capture reader must be serviced through a separately qualified
 * path; adding a wire command must not silently bypass this barrier. */
static int capture_maintenance_poll(void)
{
    if (!fm1_capture_maintenance_held())
        return 0;
    (void)ed_service(); /* held branch only: drop old-protocol frames, no housekeeping */
    if (usb.ota_req || usb.uboot_req || ed_reboot_at) {
        (void)fm1_capture_pre_admit();
        usb.ota_req = 0;
        usb.uboot_req = 0;
        ed_reboot_at = 0;
    }
    return 1;
}

/* SAFE MODE: X0X crashed (or hung) twice while starting. Nothing that makes sound runs: no audio,
 * no engine, no UI; USB is on, so the web installer (X0X, or the stock firmware) and M-UPGRADE can
 * reach it. PLAY tries X0X again. The chip's own update mode stays the last resort (fm1_cstart). */
static void safe_main(void)
{
    char b[24];
    uint32_t t0, play;
    lcd_fill(0, 0, 240, 240, C_BLACK);
    draw_text_box(0, 18, 240, &FONT_B, "LOOP.Y SAFE MODE", C_HI, 1);
    draw_text_box(0, 52, 240, &FONT_S, "IT CRASHED TWICE", C_WHITE, 1);
    draw_text_box(0, 72, 240, &FONT_S, "WHILE STARTING.", C_WHITE, 1);
    draw_text_box(0, 102, 240, &FONT_S, "NO SOUND. USB IS ON:", C_WHITE, 1);
    draw_text_box(0, 122, 240, &FONT_S, "REINSTALL FROM THE", C_WHITE, 1);
    draw_text_box(0, 142, 240, &FONT_S, "WEB INSTALLER.", C_WHITE, 1);
    draw_text_box(0, 172, 240, &FONT_S, "PLAY: TRY AGAIN", C_HI, 1);
    if (fm1_crash.magic == FM1_CRASH_MAGIC) {
        b[0] = 'P';
        b[1] = 'C';
        b[2] = ' ';
        hexs(b + 3, fm1_crash.pc);
        draw_text_box(0, 200, 240, &FONT_S, b, C_GRAY, 1);
        b[0] = fm1_crash.core == 1 ? '2' : '1';     /* the core, the vector, DBG_MSG: "1 V01 D00001000" */
        b[1] = ' ';
        b[2] = 'V';
        hexs(b + 3, fm1_crash.vec);
        b[3] = b[9];
        b[4] = b[10];
        b[5] = ' ';
        b[6] = 'D';
        hexs(b + 7, fm1_crash.dbg);
        draw_text_box(0, 220, 240, &FONT_S, b, C_GRAY, 1);
    }
    fm1_input_init();
    panel_init();
    usb_start();
    fm1_timer5_start(isr_timer5, 1);
    fm1_guard_lock_top();
    fm1_irq_enable_all();
    play = 1u << panel.btn[B_PLAY];
    t0 = fm1_ms;
    for (;;) {
        fm1_wdt_feed();
        usb_retry(fm1_ms);
        if (capture_maintenance_poll())
            continue;
        if (bootguard.pending && fm1_ms - t0 > 10000u)
            bootguard.pending = 0;                  /* safe mode itself is up: not another failed boot */
        if ((fm1_in.buttons & play) && fm1_ms - t0 > 500u) {
            bootguard.failed = 0;                   /* try X0X again, from scratch */
            bootguard.pending = 0;
            draw_text_box(0, 172, 240, &FONT_S, "STARTING LOOP.Y...", C_HI, 1);
            usb_detach();
            fm1_delay_ms(30);
            fm1_reboot();
        }
        ota_service();
        if (usb.ota_req) {
            usb.ota_req = 0;
            ed_install_forget();
            if (flash_ok)
                ota_session();                      /* an install commits and resets; else back here */
        }
        if (usb.uboot_req) {
            ed_install_forget();
            enter_uboot("UBOOT (USB)");
        }
    }
}

static void fm1_main(void)
{
    int32_t knob = 512 * 16;
    int ota_pending;
    uint32_t last_frame = 0, k;
    uint8_t last_pat = 0xFF;
    {
        uint32_t f = irq_save();
        flash_ok = FL_JEDEC_OK(FL_FAR(fl_jedec_ram)());   /* the expected 1 MiB part, else RAM only */
        irq_restore(f);
        if (flash_ok) {
            fl_plain_window_init();                 /* user sample slots read as plaintext through XIP */
#if BOARD_SMK37
            st_owner_check();                       /* SMK: never parse another ported firmware's store (storage.c) */
#endif
            for (k = 0; k < SMP_USER_SLOTS; k++)
                smp_user_scan(k);
            ed_smp_recover();                       /* mid-WRITE power loss: put sector 0 back from FL_SMPV */
            ota_boot_cleanup();
        }
    }
    lcd_init();
    palette_set(1);
    {
        const uint8_t *record = boot_shown();
        draw_boot_screen(record ? record + BOOT_PAY_OFF : 0);
    }
    if (x0x_dbg.magic != DBG_MAGIC) {
        memset(&x0x_dbg, 0, sizeof x0x_dbg);
        x0x_dbg.magic = DBG_MAGIC;
    }
    if (safe_mode)
        safe_main();                                /* never returns */
    if (fm1_crash.magic == FM1_CRASH_MAGIC && fm1_crash.count != x0x_dbg.crash_seen) {
        char b[16];                                 /* a crash since the last boot: say so, a moment */
        x0x_dbg.crash_seen = fm1_crash.count;
        b[0] = 'P';
        b[1] = 'C';
        b[2] = ' ';
        hexs(b + 3, fm1_crash.pc);
        draw_text_box(0, 176, 240, &FONT_S, fm1_crash.core == 1 ? "THE SECOND CORE CRASHED"
                      : "RESTARTED AFTER A CRASH", RGB(255, 80, 60), 1);
        draw_text_box(0, 196, 240, &FONT_S, b, C_GRAY, 1);
        fm1_wdt_feed();
        fm1_delay_ms(2500);
        fm1_wdt_feed();
    }
    x0x_dbg.boots++;
    x0x_dbg.max_us = 0;
    fm1_input_init();
    fm1_adc_init();
#if BOARD_SMK37
    if (flash_ok)                                   /* the factory key / pad velocity curves (USRTRIM, read only) */
        smk_trim_load(fm1_xip_ptr(SMK_TRIM_FLASH));
#endif
    panel_init();
    led_pos_init();
    plat_perf_init();
    engine_init(proj.pat, &proj.arr.song, proj.arr.lane, &proj.sound);
    if (project_load() != 0)
        project_defaults();                         /* nothing saved yet (or another format) */
    engine_apply_sound(&proj.sound);
    seq.bpm = (float)proj.set.bpm_x10 / 10.0f;
    seq.accent_q7 = proj.set.accent_q7;
    project_apply_io();                             /* clock and notes out, the MIDI channels, the output */
    engine_brk_loops();
#if X0X_BLE
    /* Initialize the checked controller at boot even if the saved radio setting is OFF.
     * Keep the image/boot-loop guards: an OFF-to-ON toggle later needs no restart. */
    ble_prepare(1);
    ble_start();
    plat_ble_set(proj.set.bt & 1u);                 /* OFF stays idle until explicitly enabled */
#endif
    plat_cpu2_set(1);                               /* the second core: at power-on, before the audio and the
                                                     * timers, as Melodee starts it (started later, it does not
                                                     * reach its entry); if it does not answer, one core */
#if X0X_BLE
    ble_attach();                                   /* core 1 runs the controller from now on */
#endif
    audio_init();
    usb_start();
#if X0X_TRS
    uart_midi_init();                               /* before TIMER5: it read-modify-writes port H too */
#endif
#if X0X_TRS_OUT
    smk_trs_init();                                 /* Tzr Flows: before TIMER5 (an IOMAP and port C read-modify-write) */
#endif
    /* above ALNK0 (3): the key / encoder / LED matrix is scanned one column per tick and must keep
     * its rhythm. Below the audio (as Felucca has it), a render that takes most of its 5.8 ms half
     * buffer stopped the scan for milliseconds: fast encoder turns lost their steps, and the column
     * lit when the render began stayed lit through it, so the LEDs flickered with the audio load. */
    fm1_timer5_start(isr_timer5, 4);
    fm1_guard_lock_top();
    fm1_irq_enable_all();
    fm1_delay_ms(30);
#if BOARD_SMK37
    if ((fm1_in.buttons & FM1_OCT_BOTH) == FM1_OCT_BOTH)
        panel_setup();                              /* OCTAVE- + OCTAVE+ held at power-on */
#else
    if ((fm1_in.buttons & 3u) == 3u)
        panel_setup();                              /* OCT- + OCT+ held at power-on */
#endif
    {   /* LOOP.Y Flow: the boot flower stays about 1.2 s. 1.0.8: it draws in (gfx.c tzr_flower), and its last
         * frame is the still flower. A custom boot screen stays as it is. */
        const uint8_t *record = boot_shown();
        uint32_t t0 = fm1_ms, t;
        uint8_t done = (uint8_t)(record && record[BOOT_PAY_OFF] == BOOT_KIND_CUSTOM);
        do {
            fm1_wdt_feed();
            t = fm1_ms - t0;
            if (!done) {
                tzr_flower_frame(t);
                done = (uint8_t)(t >= TZR_FL_T);
            } else {
                fm1_delay_ms(10);
            }
        } while (t < 1200u);
    }
    lcd_fill(0, 0, 240, 240, C_BLACK);
    ui_init();
#if BOARD_SMK37
    smk_clip_set(1u);                               /* LOOP.Y Flow: Loopy mode first */
    if (st_owner_cleared)
        ui_say("OLD DATA CLEARED", 0);          /* another firmware's store (storage.c st_owner_check); say() has 27 chars */
#endif

    for (;;) {
        fm1_wdt_feed();
        usb_retry(fm1_ms);
        if (capture_maintenance_poll())
            continue;
        if (fm1_ms > 30000u && bootguard.pending) {     /* a crash or hang in the first 30 s counts */
            bootguard.pending = 0;
            bootguard.failed = 0;
        }
        {
            int32_t b = fm1_adc_read(FM1_ADC_BATT);     /* the battery: a slow average (plat_battery) */
            if (b > 0)
                batt_raw = batt_raw ? batt_raw + (b - batt_raw) / 32 : b;
        }
        {
#if BOARD_SMK37
            ck_knob1();                                 /* LOOP.Y Flow: K1 is a CC in clip mode */
#endif
            int32_t a = fm1_adc_read(FM1_ADC_MASTER);
            if (a >= 0) {
                uint32_t k10;
                knob += (a * 16 - knob) / 8;
                k10 = (uint32_t)(knob / 16);
                master_q12 = (k10 * k10) >> 8;           /* 0 .. ~4096 */
            }
        }
        {   /* OCT- + OCT+ held 5 s: update mode (Felucca's, unchanged) */
            static uint32_t t0, shown;
            uint32_t both = (1u << panel.btn[B_OCTDN]) | (1u << panel.btn[B_OCTUP]);
            if (ui_project_busy()) {                    /* LOOP.Y Flow: also in clip mode (it starts there) */
                t0 = fm1_ms;
                shown = 0;
            } else
            if ((fm1_in.buttons & both) != both) {
                if (shown)
                    ui_say("UPDATE MODE CANCELLED", 0);
                shown = 0;
                t0 = fm1_ms;
            } else if (fm1_ms - t0 > 2000u && fm1_ms - t0 <= 5000u) {
                uint32_t left = (5000u - (fm1_ms - t0) + 999u) / 1000u;
                if (left != shown) {
                    char d[4] = {(char)('0' + left), '.', '.', 0};
                    ui_say("UPDATE MODE IN ", d);
                    shown = left;
                }
            } else if (fm1_ms - t0 > 5000u) {
                ed_install_forget();
                enter_uboot("UBOOT");
            }
        }
        {   /* Project transfers cannot queue an update across COMMIT or ABORT. */
            int held = ui_project_busy();
            ota_pending = ed_service();             /* classify the shared pending frame once */
            if (held || ui_project_busy()) {
                usb.ota_req = 0;
                usb.uboot_req = 0;
                if (ed_install_pending) ed_install_forget();
            }
        }
        if (ed_install_pending) {
            /* A validated COMMIT owns this iteration. Drop legacy IRQ requests
             * rather than inheriting one or running a reboot before admission. */
            usb.ota_req = usb.uboot_req = 0;
            ed_reboot_at = 0;
            if (ed_install_pending != 1u) ed_install_pending = 0;
        }
        if (!ui_project_busy() && ed_reboot_at && fm1_ms - ed_reboot_at > 200u) {
            ed_install_forget();
            bootguard.pending = 0;                  /* intentional reset: not a failed boot */
            usb_detach();                           /* ED_BT_TEST restart: the reply had 200 ms */
            fm1_delay_ms(30);
            fm1_reboot();
        }
        if (ota_pending && !ui_project_busy())
            ota_service();                          /* M-UPGRADE uses the same main-loop scratch as project staging */
        if (!ui_project_busy() && (usb.ota_req || ed_install_pending)) {
            int guarded = ed_install_pending;
            ed_install_forget();                     /* consume before OTA; no editor/UI call may intervene */
            usb.ota_req = 0;
            seq_stop(&seq);
            if (flash_ok)
                ota_session();                      /* returns only if nothing was committed */
            ed_install_forget();
            if (guarded) {
                usb.ota_req = usb.uboot_req = 0;       /* no request received in the session may replay */
                ed_reboot_at = 0;
            }
            lcd_fill(0, 0, 240, 240, C_BLACK);
            ui_init();
        }
        if (!ui_project_busy() && usb.uboot_req) {
            ed_install_forget();
            enter_uboot("UBOOT (USB)");
        }
#if X0X_CDC
        cdc_task();
#endif
        if (!ui_project_busy()) engine_brk_flush(); /* main-loop completion after held notes/free snapshots */
        if (!ui_project_busy() && seq.ppat[TRK_BRK] != last_pat) { /* the break's new pattern may name other loops */
            last_pat = seq.ppat[TRK_BRK];
            engine_brk_loops();
        }
#if BOARD_SMK37
        smk_clip_mode_poll();
#endif
#if X0X_TZR_SCREEN
        tzr_scr_poll(fm1_ms, TZR_VERSION);          /* LOOP.Y Flow 1.0.17: the screen to its viewer */
#endif
        if (fm1_ms - last_frame >= 16u) {           /* ~60 frames/s at most; input in between */
            last_frame = fm1_ms;
            x0x_dbg.ui_frames++;
#if X0X_LCD_TRACE
            lcd_trace_frame();
            lcd_trace_dispatch();
#endif
            ui_frame();
#if BOARD_SMK37
            smk_frame();                            /* faders, wheels, pads */
            smk_ck_poll();                          /* clip mode keybed */
#endif
        } else {
#if X0X_LCD_TRACE
            lcd_trace_dispatch();
#endif
            ui_input_only();
#if BOARD_SMK37
            smk_wheels();                           /* (the wheels follow the hand, not the screen) */
            tzr_wheels_midi();
            smk_grid();
            smk_pad_poll();                         /* LOOP.Y Flow 1.0.11: the drum pads' hits at once */
            smk_ck_poll();                          /* (the arp keeps time between frames) */
#endif
        }
    }
}

void fm1_cstart(void)
{
    uint32_t *s, *d, p3, src, wdt;
    fm1_cpu1_halt();                                /* a second core left running by the reset would read
                                                     * the RAM cleared below (Jangada, fm1-x0x#10) */
    fm1_time_init();
    fm1_reset_reason();
    p3 = fm1_boot.p3_rst;
    src = fm1_boot.rst_src;
    wdt = fm1_boot.wdt_con;
    fm1_wdt_arm(0x0D);
    if (bootguard.magic != BOOTGUARD_MAGIC) {
        bootguard.magic = BOOTGUARD_MAGIC;
        bootguard.failed = 0;
        bootguard.pending = 0;
    }
    if (bootguard.pending)
        bootguard.failed++;
    bootguard.pending = 1;
    if (bootguard.failed >= 4u) {                   /* safe mode failed too: the chip's own update mode */
        bootguard.failed = 0;
        bootguard.pending = 0;
        fm1_enter_uboot();
    }
    p3 |= (bootguard.failed >= 2u) << 8;            /* two failed boots: safe mode (kept past the .bss clear) */
    fm1_irq_init();
    irq_stack_mark();                               /* before any interrupt: PERF's IRQ STACK */
    for (d = _bss_start; d < _bss_end; d++)
        *d = 0;
    for (d = _pool_start; d < _pool_end; d++)
        *d = 0;
    for (d = _xpool_start; d < _xpool_end; d++)
        *d = 0;
    for (s = _data_load, d = _data_start; d < _data_end; s++, d++)
        *d = *s;
    for (s = _rt_load, d = _rt_start; d < _rt_end; s++, d++)
        *d = *s;
    for (s = _c1_load, d = _c1_start; d < _c1_end; s++, d++)
        *d = *s;                                    /* the second core's loop (fm1_cpu1.h) */
    fm1_mailbox_clear();
    fm1_guard_enable(FM1_GUARD_STACK | FM1_GUARD_WRITE | FM1_GUARD_BUS | FM1_GUARD_PC);
    safe_mode = (uint8_t)(p3 >> 8);
    fm1_boot.p3_rst = (uint8_t)p3;
    fm1_boot.rst_src = src;
    fm1_boot.wdt_con = (uint8_t)wdt;
    fm1_main();
    for (;;)
        ;
}
