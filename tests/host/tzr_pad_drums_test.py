#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""LOOP.Y Flow 1.0.9, 1.0.10: PADS: DRUMS. A 0.6 s FADER BANK hold switches the pads between the steps and the drums
in the drum machine, and (1.0.10) between the clips and the drums in Loopy mode; each mode keeps its own choice. A
short press switches the fader bank when it is let go (1.0.9 switched Loopy's at the press). In PADS: DRUMS all 16 pads
play, each its own GM note (ui.c ui_pad_drum_note) and colour: the top row LT MT HT PH CB TB RB CR2, the bottom row
BD SD CH OH CP RS CR RD. A pad sends a Note On at the hit's velocity, its pressure as Polyphonic Aftertouch while held
(a change of 2 or more, at most each 20 ms; 0 before the end) and a Note Off when let go, also when the pads stop being
drums meanwhile. The light is steady at a lit pad's level; a hit lights the pad brighter while it is held, at least
120 ms, and nothing else changes it (1.0.9's flash came back by itself every 4.1 s). The UI gets the keybed only
(plat_keys), so a pad is not a step. Runs main_fm1.c's real tzr_fbank_tap, tzr_pad_drum_frame and tzr_pad_drum_leds
with stubs, and ui.c's real ui_pad_drum_note (engine.c engine_drum_pad: the voice, no MIDI of its own)."""
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SRC = ROOT / "firmware/src"
main = (SRC / "app/main_fm1.c").read_text()
plat = (SRC / "app/plat_fm1.c").read_text()
ui = (SRC / "app/ui.c").read_text()
engine = (SRC / "app/engine.c").read_text()
seqc = (SRC / "seq/sequencer.c").read_text()
colour = (SRC / "app/smk_clip_colour.h").read_text()
fails = 0

NOTES = [41, 45, 50, 44, 56, 54, 53, 57, 36, 38, 42, 46, 39, 37, 49, 51]   # the owner's drawing, 16.12.2026
COLS = [13, 98, 8, 37, 5, 40, 57, 48, 4, 9, 45, 94, 33, 21, 53, 3]
NAMES = "LT MT HT PH CB TB RB CR2 BD SD CH OH CP RS CR RD".split()


def check(ok, msg):
    global fails
    fails += not ok
    print(("PASS " if ok else "FAIL ") + msg)


def fn(src, head):
    m = re.search(re.escape(head) + r".*?\n\}\n", src, re.S)
    return m.group() if m else ""


def table(src, name):
    m = re.search(r"static const uint8_t " + name + r"\[SMK_NPAD\] = \{([^}]*)\};", src)
    return [int(x) for x in m.group(1).split(",")] if m else []


tap = fn(main, "static uint8_t tzr_fbank_tap(uint32_t down, uint32_t held)")
frame = fn(main, "static void tzr_pad_drum_frame(uint32_t play)")
soft = fn(main, "static uint32_t tzr_pad_soft(uint32_t v)")
leds = fn(main, "static void tzr_pad_drum_leds(void)")
noteoff = fn(main, "static void tzr_pad_note_off(uint32_t w)")
out = fn(main, "static void tzr_pad_out(uint32_t st, uint32_t d1, uint32_t d2)")
on = re.search(r"static uint8_t tzr_drums_on\(void\) \{[^\n]*\}\n", main)
note_t, col_t = table(main, "TZR_PAD_NOTE"), table(main, "TZR_PAD_COL")
glow = fn(colour, "static inline uint8_t smk_clip_pad_glow(")
defs = re.findall(r"#define TZR_PAD_(?:FLASH_MS|AT_MS|AT_STEP) [^\n]*\n", main)
state = re.findall(r"static (?:uint32_t|uint8_t|uint16_t) tzr_pad_(?:prev|ch|at|at_ms|lit)[^\n]*\n", main)
check(bool(tap and frame and soft and leds and noteoff and out and on and glow) and len(defs) == 3 and len(state) == 5,
      "main_fm1.c has tzr_fbank_tap, tzr_drums_on, tzr_pad_drum_frame, _note_off, _out, _leds and their state")
check(note_t == NOTES, "TZR_PAD_NOTE: " + " ".join(f"{n}={v}" for n, v in zip(NAMES, note_t)))
check(len(set(note_t)) == 16, "16 pads, 16 different notes")
check(col_t == COLS and len(set(col_t)) == 16, "TZR_PAD_COL: the drawing's 16 colours, each pad its own")
check("tzr_pad_hit[" not in main and "uint32_t tzr_pad_at_ms[SMK_NPAD], tzr_pad_hit_ms[SMK_NPAD];" in main
      and "fm1_ms - tzr_pad_hit_ms[w] >= TZR_PAD_FLASH_MS" in leds,
      "the flash's time is 32-bit milliseconds (1.0.9's 8-bit time wrapped every 4.1 s)")
check("uint32_t f = irq_save();" in out and "plat_midi_out(" in out and "irq_restore(f);" in out,
      "the pads' MIDI goes out as the sequencer's (plat_midi_out), IRQs off (the audio ISR sends too)")
faders = main[main.index("static void smk_faders(void)"):]
faders = faders[:faders.index("\n}\n")]
check("if (tzr_fbank_tap(down, held)) {" in faders and "if (down && !held) {" not in faders,
      "smk_faders switches the bank when tzr_fbank_tap says so")
fr = main[main.index("CK_FN static void smk_frame(void)"):]
fr = fr[:fr.index("\n}\n")]
clip = fr[fr.index("    if (clip_grid_mode && !tzr_loopy_drums) {"):] if "    if (clip_grid_mode && !tzr_loopy_drums) {" in fr else ""
check(bool(clip) and "tzr_pad_drum_frame(0);" in clip[:clip.index("} else {")]
      and "tzr_pad_drum_frame(1);" in clip[clip.index("} else {"):],
      "smk_frame: Loopy's clip pads only without its drums (the drum pads let go: frame 0); else the drum pads (1)")
check(fr.count("tzr_pad_drum_frame(0);") == 3, "a project's frame and PAD COLOURS let go of the drum pads too (no hit)")
pads = main[main.index("static void smk_pads(void)"):]
pads = pads[:pads.index("\n}\n")]
check("if (clip_grid_mode && !tzr_loopy_drums) {" in pads and "if (tzr_drums_on()) {" in pads
      and "tzr_pad_drum_leds();" in pads, "smk_pads: the drum colours in PADS: DRUMS, in both modes")
check("return (tzr_pad_drums ? fm1_in.knotes : fm1_in.notes) & ((1u << NKEYS) - 1u);" in plat,
      "plat_keys: in PADS: DRUMS the UI gets the keybed only (a pad is not a step)")
ud = fn(ui, "void ui_pad_drum(int v, int vel)")
check("engine_drum(k, v, (float)vel / 127.0f);" in ud and "if (ui.rec && seq.playing)" in ud
      and "drum_rec_write(k, v, rec_step(TRK_DRUM + k), 0, (uint8_t)vel, 1);" in ud,
      "ui_pad_drum (1.0.9, a drum key's way): it always plays (and goes out as MIDI), REC records it")
udn = fn(ui, "int ui_pad_drum_note(int note, int vel)")
edp = fn(engine, "void engine_drum_pad(int kit, int voice, float vel)")
gm = re.search(r"const uint8_t GM_DRUM\[NKIT\]\[NDRUM\] = \{.*?\};", seqc, re.S)
check(bool(udn and edp and gm) and "engine_drum_pad(k, v, (float)vel / 127.0f);" in udn
      and "drum_rec_write(k, v, rec_step(TRK_DRUM + k), 0, (uint8_t)vel, 1);" in udn,
      "ui.c ui_pad_drum_note: the voice with the pad's note plays (engine_drum_pad) and REC records it")
check("cq_put(C_DRUM, (uint32_t)kit | 0x10u, (uint32_t)voice, (uint32_t)(vel * 4095.0f));" in edp,
      "engine_drum_pad: a C_DRUM marked 0x10 (a pad's)")
h = engine[engine.index("} else if (type == C_DRUM) {"):]
h = h[:h.index("\n        }\n")]
check("s_drum(0, (int)(a & 15u), (int)b, (float)v / 4095.0f);" in h and "if (!(a & 0x10u))" in h
      and h.index("if (!(a & 0x10u))") < h.index("tzr_drum_key_midi(a, b, v);"),
      "engine: a pad's voice sounds (the kit without its mark) and sends no MIDI of its own (no second Note On)")
check("smk_pad_poll();" in main and "tzr_pad_drum_frame(play);" in fn(main, "static void smk_pad_poll(void)"),
      "1.0.11: the drum pads are looked at between frames too (a hit goes out at once)")
if not (tap and frame and soft and leds and noteoff and out and on and glow and udn and edp and gm):
    sys.exit(1)

prog = r"""
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "app/apc40_pad_owner.h"
#define SMK_NPAD 16u
#define NKIT 2
#define NDRUM 11
#define SEQ_CH_OFF 0xFFu
#define PART_909 0
#define O_ASK 3
#define TRK_DRUM 0
#define SMK_PAD_OF_WHITE(w) (15u - (w))
static const uint8_t SMK_WHITE_NOTE[SMK_NPAD] = {0, 2, 4, 6, 7, 9, 11, 12, 14, 16, 18, 19, 21, 23, 24, 26};
""" + gm.group() + r"""
static uint32_t fm1_ms;
static uint8_t clip_grid_mode, project_busy;
static volatile uint8_t tzr_pad_drums, tzr_loopy_drums;
static struct { uint32_t pnotes; uint8_t pad_vel[SMK_NPAD], pad_press[SMK_NPAD]; uint16_t pad_hits; } fm1_in;
static struct { int part, overlay, rec; } ui;
static struct { uint8_t send_notes, ch[NKIT], part_off, playing; } seq;
#define SEQ_PART_OFF(s, k) (((s)->part_off >> (k)) & 1u)
static int is_drum(void) { return ui.part < NKIT; }
static char said[32];
static void say(const char *a, const char *b) { (void)b; strcpy(said, a); }
static int irq_depth, irq_bad;
static uint32_t irq_save(void) { irq_bad += irq_depth != 0; irq_depth++; return 0; }
static void irq_restore(uint32_t f) { (void)f; irq_depth--; }
static uint32_t midi[256]; static int nmidi;
static void plat_midi_out(uint32_t p) { irq_bad += irq_depth != 1; midi[nmidi++ & 255] = p; }
/* the frame's ui_pad_drum_note: the notes it gets, and the channel it says (or the real one, below) */
static int notes[64], note_vel[64], nnotes, real_note, say_ch = 15;
/* the real one's engine and REC */
static int pads[32], pad_kit[32], npads, recs[32], nrecs;
static void engine_drum_pad(int kit, int v, float vel) { pad_kit[npads] = kit; pads[npads++] = v * 1000 + (int)(vel * 127.0f + 0.5f); }
static int rec_step(int t) { (void)t; return 0; }
static void drum_rec_write(int k, int v, int st, int a, uint8_t vel, int b) { (void)st; (void)a; (void)b; recs[nrecs++] = k * 1000 + v * 1 + vel * 0; (void)vel; }
""" + udn.replace("int ui_pad_drum_note(int note, int vel)", "static int ui_pad_drum_note_real(int note, int vel)") + r"""
int ui_pad_drum_note(int note, int vel)
{
    if (real_note) return ui_pad_drum_note_real(note, vel);
    notes[nnotes] = note; note_vel[nnotes++] = vel;
    return say_ch;
}
static uint8_t led[SMK_NPAD][3]; static int nflush;
static void padled_set(uint32_t pad, uint8_t r, uint8_t g, uint8_t b) { led[pad][0] = r; led[pad][1] = g; led[pad][2] = b; }
static void padled_flush(void) { nflush++; }
""" + glow + "\n".join(l for l in main.splitlines() if l.startswith("static const uint8_t TZR_PAD_")) + "\n" + "".join(defs) + "".join(state) + r"""
static uint32_t tzr_pad_hit_ms_dummy;
""" + on.group() + soft + out + noteoff + tap + frame + leds + r"""
static int fails;
#define CHECK(c, m) do { if (!(c)) { printf("FAIL %s\n", m); fails++; } else printf("PASS %s\n", m); } while (0)
static uint32_t held;   /* smk_faders: the button at the last look */
static int run(uint32_t down, uint32_t ms) { int r = 0; while (ms--) { fm1_ms++; r += tzr_fbank_tap(down, held); held = down; } return r; }
static uint32_t pk(uint32_t st, uint32_t d1, uint32_t d2) { return st >> 4 | st << 8 | d1 << 16 | d2 << 24; }
static void frames(uint32_t play, uint32_t ms) { while (ms) { uint32_t d = ms < 16u ? ms : 16u; fm1_ms += d; ms -= d; tzr_pad_drum_frame(play); } }
static void pad(uint32_t w, int down, uint32_t vel) { if (down) { fm1_in.pad_vel[w] = (uint8_t)vel; fm1_in.pad_hits |= (uint16_t)(1u << w); fm1_in.pnotes |= 1u << SMK_WHITE_NOTE[w]; } else { fm1_in.pnotes &= ~(1u << SMK_WHITE_NOTE[w]); fm1_in.pad_press[w] = 0; } }
static uint32_t sv(uint32_t v) { uint32_t s = 1; while ((s + 1) * (s + 1) <= v * 127u) s++; return s; }   /* sqrt(v * 127) */
static int steady(uint32_t w)
{
    const uint8_t *f = APC40_PAD_OWNER[TZR_PAD_COL[w]];
    const uint8_t *l = led[SMK_PAD_OF_WHITE(w)];
    return l[0] == f[0] / 2u && l[1] == f[1] / 2u && l[2] == f[2] / 2u;
}
static int flash(uint32_t w)
{
    const uint8_t *f = APC40_PAD_OWNER[TZR_PAD_COL[w]];
    const uint8_t *l = led[SMK_PAD_OF_WHITE(w)];
    return l[0] == f[0] + (255u - f[0]) / 4u && l[1] == f[1] + (255u - f[1]) / 4u && l[2] == f[2] + (255u - f[2]) / 4u;
}
int main(void)
{
    int r, ok;
    uint32_t w, t;
    /* FADER BANK in the drum machine: a short press switches the bank when let go */
    r = run(1, 100);
    CHECK(r == 0, "drum machine: a press does not switch the bank yet");
    r = run(0, 10);
    CHECK(r == 1 && !tzr_pad_drums, "drum machine: a short press switches the bank when let go, the pads stay steps");
    r = run(1, 700) + run(0, 10);
    CHECK(r == 0 && tzr_pad_drums == 1 && !tzr_loopy_drums && !strcmp(said, "PADS: DRUMS"), "drum machine: a 0.6 s hold: PADS: DRUMS, no bank switch");
    r = run(1, 700) + run(0, 10);
    CHECK(r == 0 && tzr_pad_drums == 0 && !strcmp(said, "PADS: STEPS"), "another hold: PADS: STEPS");
    clip_grid_mode = 1;
    r = run(1, 100);
    CHECK(r == 0, "Loopy mode: a press does not switch the bank yet (1.0.9: at once)");
    r = run(0, 10);
    CHECK(r == 1 && !tzr_loopy_drums, "Loopy mode: a short press switches the bank when let go, the pads stay clips");
    r = run(1, 700) + run(0, 10);
    CHECK(r == 0 && tzr_loopy_drums == 1 && !tzr_pad_drums && !strcmp(said, "PADS: DRUMS"),
          "Loopy mode: a 0.6 s hold: PADS: DRUMS (the drum machine keeps its steps)");
    clip_grid_mode = 0;
    CHECK(!tzr_drums_on(), "the drum machine keeps its own choice: the steps");
    clip_grid_mode = 1;
    r = run(1, 700) + run(0, 10);
    CHECK(r == 0 && tzr_loopy_drums == 0 && !strcmp(said, "PADS: CLIPS"), "Loopy mode: another hold: PADS: CLIPS");
    clip_grid_mode = 0;
    /* each pad: Note On at its velocity, Note Off when let go, on the channel ui_pad_drum_note says */
    tzr_pad_drums = 1;
    ok = 1;
    for (w = 0; w < SMK_NPAD; w++) {
        nmidi = 0; nnotes = 0;
        pad(w, 1, 60u + w); frames(1, 16);
        ok = ok && nnotes == 1 && notes[0] == TZR_PAD_NOTE[w] && note_vel[0] == (int)sv(60u + w)
                && nmidi == 1 && midi[0] == pk(0x9F, TZR_PAD_NOTE[w], sv(60u + w));
        frames(1, 48);
        ok = ok && nmidi == 1;                             /* held, no pressure: nothing more */
        pad(w, 0, 0); frames(1, 16);
        ok = ok && nmidi == 2 && midi[1] == pk(0x8F, TZR_PAD_NOTE[w], 0);
    }
    CHECK(ok, "all 16 pads: Note On at the hit's velocity (1.0.11: on the softer curve), Note Off when let go, ch 16, each its note");
    CHECK(sv(16) == 45 && sv(41) == 72 && sv(83) == 102 && sv(127) == 127 && sv(1) == 11,
          "the softer curve: sqrt(v * 127): 16 -> 45, 41 -> 72, 83 -> 102, 1 -> 11, 127 -> 127");
    /* 1.0.11: a tap that came and went between two looks still plays (the pad's latched hit) */
    nmidi = 0; nnotes = 0;
    fm1_in.pad_vel[6] = 80; fm1_in.pad_hits |= 1u << 6; frames(1, 16);
    CHECK(nnotes == 1 && nmidi == 1 && midi[0] == pk(0x9F, 53, sv(80)), "a tap between two looks: its Note On");
    frames(1, 16);
    CHECK(nmidi == 2 && midi[1] == pk(0x8F, 53, 0), "and its Note Off at the next look");
    nmidi = 0; pad(7, 1, 90); frames(1, 16); fm1_in.pad_vel[7] = 100; fm1_in.pad_hits |= 1u << 7; frames(1, 16);
    CHECK(nmidi == 3 && midi[1] == pk(0x8F, 57, 0) && midi[2] == pk(0x9F, 57, sv(100)),
          "let go and hit again between two looks: the Note Off, then the new Note On");
    pad(7, 0, 0); frames(1, 16);
    nmidi = 0; tzr_pad_drums = 0; fm1_in.pad_hits = 0xFFFF; frames(1, 16); tzr_pad_drums = 1; frames(1, 16);
    CHECK(nmidi == 0 && fm1_in.pad_hits == 0, "hits latched while the pads are not drums are dropped, not played later");
    CHECK(!irq_bad, "the MIDI goes out with IRQs off, one message at a time");
    /* pressure: Polyphonic Aftertouch while held */
    nmidi = 0;
    pad(8, 1, 100); frames(1, 16);
    fm1_in.pad_press[8] = 50; frames(1, 16);
    CHECK(nmidi == 1, "no pressure within 20 ms of the Note On");
    frames(1, 16);
    CHECK(nmidi == 2 && midi[1] == pk(0xAF, 36, 50), "a held pad's pressure goes out as Poly AT on its note (BD 36: 50)");
    fm1_in.pad_press[8] = 51; frames(1, 32);
    CHECK(nmidi == 2, "a change of 1: nothing (a step of 2 or more)");
    fm1_in.pad_press[8] = 90; fm1_ms += 1; tzr_pad_drum_frame(1);
    fm1_in.pad_press[8] = 120; fm1_ms += 5; tzr_pad_drum_frame(1);
    CHECK(nmidi == 3 && midi[2] == pk(0xAF, 36, 90), "at most one each 20 ms");
    frames(1, 32);
    CHECK(nmidi == 4 && midi[3] == pk(0xAF, 36, 120), "then the newest pressure");
    fm1_in.pad_press[8] = 200; frames(1, 32);
    CHECK(nmidi == 5 && midi[4] == pk(0xAF, 36, 127), "at most 127");
    pad(8, 0, 0); frames(1, 16);
    CHECK(nmidi == 7 && midi[5] == pk(0xAF, 36, 0) && midi[6] == pk(0x8F, 36, 0), "let go: pressure 0, then the Note Off");
    /* two pads at once, each its own note and pressure */
    nmidi = 0;
    pad(0, 1, 70); pad(15, 1, 80); frames(1, 16);
    fm1_in.pad_press[0] = 30; fm1_in.pad_press[15] = 60; frames(1, 32);
    pad(0, 0, 0); pad(15, 0, 0); frames(1, 16);
    CHECK(nmidi == 8 && midi[0] == pk(0x9F, 41, sv(70)) && midi[1] == pk(0x9F, 51, sv(80)) && midi[2] == pk(0xAF, 41, 30)
          && midi[3] == pk(0xAF, 51, 60) && midi[5] == pk(0x8F, 41, 0) && midi[7] == pk(0x8F, 51, 0),
          "two pads at once: each its own Note On, pressure and Note Off (LT 41, RD 51)");
    /* no hit from a pad held at a switch; a held pad's Note Off when the pads stop being drums */
    nmidi = 0; nnotes = 0;
    tzr_pad_drums = 0; pad(3, 1, 90); frames(1, 16);
    tzr_pad_drums = 1; frames(1, 32);
    CHECK(nnotes == 0 && nmidi == 0, "a pad held when the pads become drums does not play");
    pad(3, 0, 0); frames(1, 16); pad(3, 1, 90); frames(1, 16);
    CHECK(nnotes == 1 && nmidi == 1, "pressed again: it plays");
    tzr_pad_drums = 0; frames(1, 16);
    CHECK(nmidi == 2 && midi[1] == pk(0x8F, 44, 0), "the pads stop being drums while it is held: its Note Off at once");
    pad(3, 0, 0); frames(1, 16); tzr_pad_drums = 1;
    CHECK(nmidi == 2, "and not a second one when it is let go");
    nmidi = 0; pad(5, 1, 90); frames(1, 16); frames(0, 16);
    CHECK(nmidi == 2 && midi[1] == pk(0x8F, 54, 0), "a frame that does not play (Loopy's clips, a project, PAD COLOURS): the Note Off");
    pad(5, 0, 0); frames(1, 16);
    /* Loopy mode: its own choice */
    nnotes = 0; nmidi = 0; clip_grid_mode = 1;
    for (w = 0; w < SMK_NPAD; w++) { pad(w, 1, 90); frames(0, 16); pad(w, 0, 0); frames(0, 16); }
    CHECK(nnotes == 0 && nmidi == 0, "Loopy mode without its drums (the clip pads, frame 0): no drum");
    tzr_loopy_drums = 1;
    for (w = 0; w < SMK_NPAD; w++) { pad(w, 1, 90); frames(1, 16); pad(w, 0, 0); frames(1, 16); }
    CHECK(nnotes == 16 && nmidi == 32, "Loopy mode with its drums: all 16 pads play");
    clip_grid_mode = 0;
    /* no channel (NOTES OUT off, ...): the voice plays, no MIDI */
    nmidi = 0; nnotes = 0; say_ch = -1;
    pad(9, 1, 90); frames(1, 16); pad(9, 0, 0); frames(1, 16);
    CHECK(nnotes == 1 && nmidi == 0, "no channel: no MIDI (ui_pad_drum_note still plays the voice)");
    say_ch = 15;
    /* the lights */
    fm1_ms += 1000; tzr_pad_drum_leds();
    ok = nflush > 0;
    for (w = 0; w < SMK_NPAD; w++) ok = ok && steady(w);
    CHECK(ok, "each pad lit in its colour at a lit pad's level (APC40_PAD_OWNER / 2, as PAD COLOURS)");
    ok = 1;
    for (w = 0; w < SMK_NPAD && ok; w++)
        for (t = w + 1; t < SMK_NPAD && ok; t++)
            ok = memcmp(led[SMK_PAD_OF_WHITE(w)], led[SMK_PAD_OF_WHITE(t)], 3) != 0;
    CHECK(ok, "16 different colours");
    pad(12, 1, 100); frames(1, 16); tzr_pad_drum_leds();
    CHECK(flash(12) && steady(11) && steady(13), "a hit: that pad at its colour's full level, a quarter towards white; the others steady");
    frames(1, 500); tzr_pad_drum_leds();
    CHECK(flash(12), "held: still bright");
    pad(12, 0, 0); frames(1, 16); tzr_pad_drum_leds();
    CHECK(steady(12), "let go after 120 ms: steady again");
    pad(13, 1, 100); frames(1, 16); pad(13, 0, 0); frames(1, 16); tzr_pad_drum_leds();
    CHECK(flash(13), "a quick tap: bright");
    frames(1, 64); tzr_pad_drum_leds();
    CHECK(flash(13), "still bright up to 120 ms after the hit");
    frames(1, 48); tzr_pad_drum_leds();
    CHECK(steady(13), "steady from 120 ms after the hit");
    say_ch = -1; pad(14, 1, 100); frames(1, 16); tzr_pad_drum_leds();
    CHECK(flash(14), "a hit with no MIDI channel flashes too");
    pad(14, 0, 0); frames(1, 200); say_ch = 15;
    ok = 1;
    for (t = 0; t < 9000u && ok; t += 16u) {                 /* 9 s, past 1.0.9's 4.1 s return of the flash */
        frames(1, 16); tzr_pad_drum_leds();
        for (w = 0; w < SMK_NPAD; w++) ok = ok && steady(w);
    }
    CHECK(ok, "9 s with no hit: every pad steady (no flash of its own)");
    /* ui.c ui_pad_drum_note: the voice with the pad's note plays (no MIDI of its own), REC records it; the channel */
    real_note = 1;
    seq.send_notes = 1; seq.ch[0] = 15; seq.ch[1] = 14;
    {
        static const int V909[16] = {2, 3, 4, -1, -1, -1, -1, -1, 0, 1, 7, 8, 6, 5, 9, 10};
        static const int V808[16] = {2, 3, 4, -1, 7, -1, -1, -1, 0, 1, 10, 9, 6, 5, 8, -1};
        int kit;
        for (kit = 0; kit < NKIT; kit++) {
            const int *V = kit ? V808 : V909;
            int j = 0, okv = 1, okc = 1;
            ui.part = kit; npads = 0; nrecs = 0; ui.rec = 1; seq.playing = 1;
            for (w = 0; w < SMK_NPAD; w++) {
                int ch = ui_pad_drum_note(TZR_PAD_NOTE[w], 100);
                okc = okc && ch == seq.ch[kit];
            }
            for (w = 0; w < SMK_NPAD; w++) {
                if (V[w] < 0) continue;
                okv = okv && j < npads && pads[j] == V[w] * 1000 + 100 && pad_kit[j] == kit && recs[j] == kit * 1000 + V[w];
                j++;
            }
            okv = okv && j == npads && j == nrecs;
            CHECK(okv, kit ? "DRUM 2 (808): the voices with the pads' notes play and REC records them (CB, CY = CR 49, OH, CH, ...)"
                           : "DRUM MACHINE (909): its 11 voices play and REC records them; PH CB TB RB CR2 only go out");
            CHECK(okc, kit ? "DRUM 2: each pad's MIDI on its channel (15)" : "DRUM MACHINE: each pad's MIDI on its channel (16)");
        }
    }
    ui.rec = 0; ui.part = 3; npads = 0;                          /* a 303 on screen: the first drum machine */
    CHECK(ui_pad_drum_note(36, 90) == 15 && npads == 1 && pad_kit[0] == 0, "another part on screen: the first drum machine's");
    npads = 0;
    CHECK(ui_pad_drum_note(36, 0) == 15 && npads == 1 && pads[0] == 1, "the softest hit: velocity 1");
    seq.send_notes = 0;
    CHECK(ui_pad_drum_note(36, 90) == -1, "NOTES OUT off: no channel");
    seq.send_notes = 1; seq.ch[0] = SEQ_CH_OFF;
    CHECK(ui_pad_drum_note(36, 90) == -1, "the channel OFF: none");
    seq.ch[0] = 15; seq.part_off = 1;
    CHECK(ui_pad_drum_note(36, 90) == -1, "the part OFF: none");
    seq.part_off = 0; npads = 0; ui.overlay = O_ASK;
    CHECK(ui_pad_drum_note(36, 90) == -1 && npads == 0, "a question on screen: nothing");
    ui.overlay = 0; project_busy = 1;
    CHECK(ui_pad_drum_note(36, 90) == -1 && npads == 0, "a busy project: nothing");
    project_busy = 0;
    CHECK(ui_pad_drum_note(200, 90) == -1, "no such note: nothing");
    return fails ? 1 : 0;
}
"""
with tempfile.TemporaryDirectory() as d:
    c, exe = Path(d) / "t.c", Path(d) / "t"
    c.write_text(prog)
    r = subprocess.run(["cc", "-std=c99", "-O1", "-Wall", "-Wextra", "-Wno-unused-function", "-Wno-unused-variable",
                        "-I", str(SRC), "-o", str(exe), str(c)], capture_output=True, text=True)
    check(r.returncode == 0, "the test program builds" + ("" if not r.returncode else ": " + r.stderr[:600]))
    if r.returncode == 0:
        out = subprocess.run([str(exe)], capture_output=True, text=True)
        print(out.stdout, end="")
        fails += out.returncode != 0
print(f"tzr-pad-drums: {fails} fail(s)")
sys.exit(1 if fails else 0)
