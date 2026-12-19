#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Run real clip output, frame and pad input functions with host hardware stubs.

SRC may point to another firmware/src tree to demonstrate the regression.
Build products live in a temporary directory. No device or shared queue is used.
"""
import os
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
SRC = Path(os.environ.get("SRC", str(ROOT / "firmware/src"))).resolve()
main = (SRC / "app/main_fm1.c").read_text()
plat = (SRC / "app/plat_fm1.c").read_text()
hal = (SRC.parent / "hal/smk_input.h").read_text()


def function(source, name):
    match = re.search(r"^[^\n;]*\b" + name + r"\([^;]*?\)\s*(?:/\*[^\n]*\*/)?\n\{.*?^\}", source, re.M | re.S)
    if not match:
        raise AssertionError(f"Missing function {name}")
    return match.group()


prefix = r'''
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "app/smk_apc40.h"
#define CK_FN
#define BOARD_SMK37 1
#ifndef X0X_SEQ_PORT
#define X0X_SEQ_PORT 0
#endif
#define X0X_DEV_PADCAL 0
#define SMK_NPAD 16
#define SMK_KEY_F3 5
#define SMK_BTN_KNOB_BANK 0
#define SMK_WHITE_OF_PAD(p) (smk_pad_grid ? (p) : (p) < 8u ? (p) + 8u : (p) - 8u)
enum {B_REC, B_PLAY, B_OCTDN, B_OCTUP};
static struct {uint8_t btn[4];} panel = {{1,2,3,4}};
static uint8_t clip_grid_mode, knob_bank_prev, smk_pad_piano, smk_pad_grid = 1;
static uint8_t apc_cols=8, apc_rows=5, apc_origin_col, apc_origin_row, apc_view;
static uint8_t apc_led_velocity[40];
static uint8_t smk_pad_note[16];
static uint32_t clip_pad_keys;
static uint8_t clip_pad_note[SMK_APC40_PAD_COUNT], clip_pad_active, project_busy;
static int ui_project_busy(void) {return project_busy;}
static const uint8_t SMK_WHITE_NOTE[16] = {0,2,4,6,7,9,11,12,14,16,18,19,21,23,24,26};
static const int8_t SMK_PIANO_NOTE[16] = {7,9,11,12,14,16,18,19,8,10,-1,13,15,17,-1,20};
static struct {
 uint32_t buttons,pnotes,knotes,notes,notes_pressed;
 uint64_t keys;  /* hal/smk_input.h: smk_frame reads the outer keys for the BREAK pages */
 uint8_t key_vel[37],pad_vel[16];
 uint16_t pad_hits;   /* (LOOP.Y Flow 1.0.11: smk__padq latches a hit) */
} fm1_in;
/* smk_frame calls it for the BREAK page keys (no BREAK UI in this test) */
void ui_brk_page_keys(unsigned keys, int allowed) {(void)keys;(void)allowed;}
static unsigned failed, irq, require_lock, usb_n, ble_n, flush_n, flush_mode[8];
static uint32_t usb_packets[256], ble_packets[256];
#define CHECK(x) do {if (!(x)) {fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x); failed++;}} while(0)
/* Match fm1_flash.h: CLI then return 0; restore always STI. Nesting is invalid. */
static uint32_t irq_save(void) {CHECK(!irq); irq=1; return 0;}
static void irq_restore(uint32_t old) {(void)old; CHECK(irq); irq=0;}
static void midi_out_event(uint32_t p) {if(require_lock) CHECK(irq); usb_packets[usb_n++]=p;}
static void ble_out(uint32_t p) {if(require_lock) CHECK(irq); ble_packets[ble_n++]=p;}
static uint8_t smk_clip_mode_on(void) {return clip_grid_mode;}
static void say(const char *s, const char *t) {(void)s;(void)t;}
/* LOOP.Y Flow: the Loopy screen's CC toast and map (main_fm1.c tzr_toast_set, app/tzr_loopy_screen.h) */
enum { TZR_TOAST_NONE, TZR_TOAST_KNOB, TZR_TOAST_FADER, TZR_TOAST_MAP };
static unsigned toast_n, toast_kind, toast_bank;
static void tzr_toast_set(uint8_t kind, uint8_t idx, uint8_t cc, uint8_t val, uint8_t bank)
{(void)idx;(void)cc;(void)val;toast_n++;toast_kind=kind;toast_bank=bank;}
/* LOOP.Y Flow: KNOB BANK held 0.6 s switches clip mode (a tap switches the knob bank); OCT taps move the octave */
static uint32_t fm1_ms;
#define SMK_KBANK_HOLD_MS 600u
static uint8_t smk_kbank;
static int oct_steps[8];
static unsigned oct_n;
static void ck_oct_step(int32_t d) {oct_steps[oct_n++ & 7u]=(int)d;}
static void smk_trs_put(uint32_t p) {(void)p;}
static int smk_extkey_take(void) {return -1;}
static void smk_arrows(void) {}
static int smk_clip_map_refresh(void) {return 0;}
static void smk_faders(void) {}
static void smk_wheels(void) {}
static void tzr_wheels_midi(void) {}   /* LOOP.Y Flow 1.0.13: Loopy mode's wheels as MIDI (tzr-wheels-midi) */
static void smk_grid(void) {}
static void smk_pads(void) {}
static void tzr_pad_drum_frame(uint32_t play) {(void)play;}   /* LOOP.Y Flow 1.0.9: PADS: DRUMS (not in this test) */
static uint8_t tzr_loopy_drums;            /* LOOP.Y Flow 1.0.10: Loopy's PADS: DRUMS (off: the pads are clips) */
void smk_clip_enter_cleanup(void) {}
static void smk_apc_clip_entered(void) {}
void engine_clip_midi_flush(void) {CHECK(irq); flush_mode[flush_n++]=clip_grid_mode;}
static void clear_packets(void) {usb_n=ble_n=0;}
'''

body = "\n".join(function(main, n) for n in ("apc_out", "apc_note"))
body += "\n" + function(plat, "plat_midi_out")
body += "\n" + function(main, "smk_clip_history_button")
body += "\n" + function(hal, "smk__padq")
if "static void smk_clip_mode_poll(void)" in main:
    body += "\n" + function(main, "smk_clip_set") + "\n" + function(main, "smk_clip_mode_poll")
else:
    body += "\nstatic void smk_clip_mode_poll(void) {}\n"
body += "\n" + function(main, "smk_frame")
body += "\nstatic void frame(void) {smk_clip_mode_poll(); smk_frame();}\n"

suffix = r'''
int main(void) {
 /* Generic engine notes, CC, program, clock and transport never enter the clip stream. */
 const uint32_t messages[]={0x7f5d9009,0x005d8008,0x7f30b00b,0x0001c00c,0x0000f80f,0x0000fa0f,0x0000fb0f,0x0000fc0f};
 clip_grid_mode=1;
 for(unsigned i=0;i<sizeof(messages)/sizeof(messages[0]);i++) plat_midi_out(messages[i]);
#if X0X_SEQ_PORT
 /* LOOP.Y Flow: the sequencer's own USB port (cable 1) keeps it apart from the APC40 port (cable 0), so it plays
  * in clip mode too; Bluetooth, whose one port carries the APC40 traffic, gets none of it */
 CHECK(usb_n==8 && ble_n==0);
 for(unsigned i=0;i<8;i++) CHECK(usb_packets[i]==(messages[i]|0x10u));
#else
 CHECK(usb_n==0 && ble_n==0);
#endif
 clip_grid_mode=0; clear_packets();
 for(unsigned i=0;i<sizeof(messages)/sizeof(messages[0]);i++) plat_midi_out(messages[i]);
 CHECK(usb_n==8 && ble_n==(X0X_BLE ? 8u:0u));
 for(unsigned i=0;i<8;i++) CHECK(usb_packets[i]==(messages[i]|(X0X_SEQ_PORT ? 0x10u:0u)));   /* LOOP.Y Flow: its own port */
 /* Main-loop USB and BLE producers must both run inside the same critical section. */
 clear_packets(); require_lock=1;
 apc_note(3,37); CHECK(usb_n==1 && usb_packets[0]==0x25039009u);
 CHECK(ble_n==(X0X_BLE ? 1u:0u)); CHECK(!irq);
 apc_note(3,0); CHECK(!irq);
 clip_grid_mode=1; clear_packets();
 CHECK(smk_clip_history_button(B_REC,1,1));
 clip_grid_mode=0; CHECK(smk_clip_history_button(B_REC,0,0));
 CHECK(usb_n==2 && ble_n==0); CHECK(!irq);
 CHECK(usb_packets[0]==smk_apc40_history_packet(0,1));
 CHECK(usb_packets[1]==smk_apc40_history_packet(0,0));
 /* Entry flush precedes ownership transfer. A pad already held at entry does not fire. */
 memset(apc_led_velocity,1,sizeof(apc_led_velocity));
 clear_packets(); smk__padq(0,31); fm1_in.buttons=1; frame();
 CHECK(!clip_grid_mode && flush_n==0);
 fm1_ms+=SMK_KBANK_HOLD_MS; frame();
 CHECK(clip_grid_mode && flush_n==1 && flush_mode[0]==0 && !irq);
 CHECK(usb_n==0); fm1_in.buttons=0; smk__padq(0,0); frame(); CHECK(usb_n==0 && !smk_kbank);
 /* Every physical pad carries its own velocity even if its matching keybed key changed. */
 for(unsigned p=0;p<16;p++) {
   for(unsigned v=1;v<=127;v+=(v==1 ? 36:90)) {
     clear_packets(); smk__padq(p,v);
     fm1_in.key_vel[SMK_KEY_F3+SMK_WHITE_NOTE[p]]=99;
     frame();
     unsigned note=smk_apc40_note_for_pad_view(8,5,0,0,0,smk_apc40_logical_pad_for_physical(p));
     CHECK(usb_n==1); CHECK(usb_packets[0]==(9u|0x90u<<8|note<<16|v<<24));
     CHECK(ble_n==(X0X_BLE ? 1u:0u));
     frame(); CHECK(usb_n==1);
     smk__padq(p,0); frame();
     CHECK(usb_n==2 && ((usb_packets[1]>>8)&255)==0x80 && ((usb_packets[1]>>16)&127)==note);
   }
 }
 /* Blank cells cannot start recording and mode exit releases only sent notes. */
 clear_packets(); unsigned note=smk_apc40_note_for_pad_view(8,5,0,0,0,smk_apc40_logical_pad_for_physical(0));
 apc_led_velocity[note]=0; smk__padq(0,64); frame(); CHECK(usb_n==0);
 smk__padq(0,0); frame(); CHECK(usb_n==0);
 apc_led_velocity[note]=1; smk__padq(0,64); frame(); CHECK(usb_n==1);
 fm1_in.buttons=1; frame(); fm1_ms+=SMK_KBANK_HOLD_MS; frame();
 CHECK(!clip_grid_mode && flush_n==2 && flush_mode[1]==1 && !irq);
 CHECK(usb_n==2 && ((usb_packets[1]>>8)&255)==0x80);
 smk__padq(0,0); fm1_in.buttons=0; frame(); CHECK(usb_n==2);
 /* A project hold consumes mode/pad edges without forwarding them after release. */
 clear_packets(); project_busy=1; fm1_in.buttons=1; frame();
 CHECK(!clip_grid_mode && flush_n==2 && usb_n==0);
 project_busy=0; frame(); CHECK(!clip_grid_mode && flush_n==2 && usb_n==0);
 fm1_ms+=SMK_KBANK_HOLD_MS; frame(); CHECK(!clip_grid_mode && flush_n==2 && usb_n==0);
 fm1_in.buttons=0; frame(); fm1_in.buttons=1; frame(); fm1_ms+=SMK_KBANK_HOLD_MS; frame();
 CHECK(clip_grid_mode && flush_n==3 && usb_n==0);
 fm1_in.buttons=0; frame(); project_busy=1; smk__padq(0,80); frame();
 CHECK(usb_n==0); project_busy=0; frame(); CHECK(usb_n==0);
 smk__padq(0,0); frame(); CHECK(usb_n==0);
 smk__padq(0,80); frame(); CHECK(usb_n==1);
 smk__padq(0,0); frame(); CHECK(usb_n==2);
 /* LOOP.Y Flow: a KNOB BANK tap in clip mode switches the knob bank, not the mode */
 clear_packets(); CHECK(clip_grid_mode && !smk_kbank);
 fm1_in.buttons=1; frame(); fm1_ms+=100; frame(); fm1_in.buttons=0; frame();
 CHECK(clip_grid_mode && smk_kbank==1 && usb_n==0 && flush_n==3);
 CHECK(toast_kind==TZR_TOAST_MAP && toast_bank==1);   /* LOOP.Y Flow: the CC map of bank B on the screen */
 fm1_in.buttons=1; frame(); fm1_in.buttons=0; frame();
 CHECK(clip_grid_mode && smk_kbank==0 && toast_bank==0);
 /* OCT: a tap moves the keybed octave, a 0.6 s hold the pad rows (8x2 views of 8x5), both held neither */
 apc_view=0; oct_n=0; clear_packets();
 fm1_in.buttons=1u<<panel.btn[B_OCTUP]; frame(); fm1_ms+=100; frame(); fm1_in.buttons=0; frame();
 CHECK(oct_n==1 && oct_steps[0]==1 && apc_view==0);
 fm1_in.buttons=1u<<panel.btn[B_OCTUP]; frame(); fm1_ms+=600; frame(); fm1_ms+=600; frame(); fm1_in.buttons=0; frame();
 CHECK(oct_n==1 && apc_view==1);
 fm1_in.buttons=1u<<panel.btn[B_OCTUP]; frame(); fm1_ms+=700; frame(); fm1_in.buttons=0; frame();
 CHECK(oct_n==1 && apc_view==2);
 fm1_in.buttons=1u<<panel.btn[B_OCTUP]; frame(); fm1_ms+=700; frame(); fm1_in.buttons=0; frame();
 CHECK(oct_n==1 && apc_view==2);                 /* clamped at the last view */
 fm1_in.buttons=1u<<panel.btn[B_OCTDN]; frame(); fm1_ms+=700; frame(); fm1_in.buttons=0; frame();
 CHECK(oct_n==1 && apc_view==1);
 fm1_in.buttons=(1u<<panel.btn[B_OCTDN])|(1u<<panel.btn[B_OCTUP]); frame(); fm1_ms+=900; frame();
 fm1_in.buttons=0; frame();
 CHECK(oct_n==1 && apc_view==1);
 fm1_in.buttons=1u<<panel.btn[B_OCTDN]; frame(); fm1_in.buttons=0; frame();
 CHECK(oct_n==2 && oct_steps[1]==-1 && usb_n==0);
 /* Outside clip mode the OCT buttons belong to the X0X UI: no octave, no rows */
 fm1_in.buttons=1; frame(); fm1_ms+=SMK_KBANK_HOLD_MS; frame(); fm1_in.buttons=0; frame();
 CHECK(!clip_grid_mode);
 fm1_in.buttons=1u<<panel.btn[B_OCTUP]; frame(); fm1_in.buttons=0; frame();
 fm1_in.buttons=1u<<panel.btn[B_OCTUP]; frame(); fm1_ms+=700; frame(); fm1_in.buttons=0; frame();
 CHECK(oct_n==2 && apc_view==1);
 if(failed) return 1;
 printf("PASS clip isolation, pad velocity, mode ownership, KNOB BANK tap/hold and OCT tap/hold (BLE=%d SEQ_PORT=%d)\n",X0X_BLE,X0X_SEQ_PORT);
 return 0;
}
'''
# The sequencer flush must end both sides of a slide without stopping local audio.
seq_source = (SRC / "seq/sequencer.c").read_text()
flush_prefix = r'''
#include <stdint.h>
#include <assert.h>
#include <stdio.h>
#include "seq/sequencer.h"
static unsigned count;
static uint32_t output[8];
static void capture(void *ctx,uint8_t st,uint8_t d1,uint8_t d2) {
 (void)ctx; assert(count<8); output[count++]=st|d1<<8|d2<<16;
}
'''
# #521/#528 shared Note Off helpers out of bass_midi_flush; extract them too.
flush_helpers = ("midi", "midi_note_off", "bass_slide_midi_off", "bass_midi_flush")
flush_body = "\n".join(function(seq_source, n) for n in flush_helpers)
if "void seq_midi_flush(" in seq_source:
    flush_body += "\n" + function(seq_source, "seq_midi_flush")
else:
    flush_body += "\nvoid seq_midi_flush(seq_t *s,const seq_sink_t *o) {(void)s;(void)o;}\n"
flush_suffix = r'''
int main(void) {
 seq_t s={.bass_slide_valid={1,1},.bass_slide_ch={2,5},.bass_slide_old={40,50},
          .bass_out_valid={1,1},.bass_out_ch={3,6},.bass_notes_out={42,52},
          .bass_slide_off={17,23},.playing=1,
          .chord_out={{64,67},{72}},.chord_out_n={2,1},.chord_out_ch={3,6}};
 seq_sink_t sink={.midi=capture,.ctx=0};
 seq_midi_flush(&s,&sink);
 assert(count==7 && output[0]==(0x83|64<<8) && output[1]==(0x83|67<<8));
 assert(output[2]==(0x82|40<<8) && output[3]==(0x83|42<<8));
 assert(output[4]==(0x86|72<<8) && output[5]==(0x85|50<<8) && output[6]==(0x86|52<<8));
 for(int i=0;i<2;i++) assert(!s.bass_slide_valid[i] && !s.bass_out_valid[i] && !s.bass_slide_off[i] && !s.chord_out_n[i]);
 assert(s.playing==1); seq_midi_flush(&s,&sink); assert(count==7);
 puts("PASS sequencer MIDI flush preserves playback and ends both slide notes");
 return 0;
}
'''

with tempfile.TemporaryDirectory(prefix="smk-clip-isolation-") as tmp:
    source = Path(tmp) / "test.c"
    source.write_text(prefix + body + suffix)
    for ble in (0, 1):
        for seq_port in (0, 1):                     # LOOP.Y Flow: also the two-port build (usb.c X0X_SEQ_PORT)
            binary = Path(tmp) / f"test-{ble}-{seq_port}"
            subprocess.run([os.environ.get("CC", "cc"), "-std=c99", "-Wall", "-Wextra", "-Wno-unused-function",
                            f"-DX0X_BLE={ble}", f"-DX0X_SEQ_PORT={seq_port}", "-I", str(SRC), str(source), "-o",
                            str(binary)], check=True)
            subprocess.run([str(binary)], check=True)
    source.write_text(flush_prefix + flush_body + flush_suffix)
    binary = Path(tmp) / "flush-test"
    subprocess.run([os.environ.get("CC", "cc"), "-std=c99", "-I", str(SRC), str(source), "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)

# A simultaneous mode press must establish routing before either UI input path.
dispatch = function(main, "fm1_main")
poll = dispatch.index("smk_clip_mode_poll();")
branch = dispatch.index("if (fm1_ms - last_frame >= 16u)")
assert poll < branch < dispatch.index("ui_frame();") < dispatch.index("ui_input_only();")
print("PASS clip ownership changes before both UI dispatch paths")
