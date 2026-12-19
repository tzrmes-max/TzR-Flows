#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""LOOP.Y Flow 1.0.9: the MIDI monitor. ui.c keeps the last 8 messages that go out over USB (usb.c midi_out_event):
no Note Off (or a Note On of velocity 0), no clock and no SysEx; a CC that moves again keeps its line, as do a bend and
pressure; Start, Continue and Stop that come in are kept with the in mark (0x80). tzr_mon_txt says a message in a few
words: a drum's note by its drum (BD 36 V100) in its colour on the drum screen, another note by its name (C4 60 V96),
a CC by its number and value (CC104 69), a bend by its value. Runs ui.c's real tzr_mon_put and tzr_mon_txt with stubs,
and checks where the keyboard calls them: the MIDI lines of the Loopy and drum panels and GLO > MIDI + CLOCK >
MIDI MONITOR."""
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ui = (ROOT / "firmware/src/app/ui.c").read_text()
main = (ROOT / "firmware/src/app/main_fm1.c").read_text()
usb = (ROOT / "firmware/src/usb.c").read_text()
seq = (ROOT / "firmware/src/seq/sequencer.c").read_text()
names = (ROOT / "firmware/src/app/note_names.h").read_text()
fails = 0


def check(ok, msg):
    global fails
    fails += not ok
    print(("PASS " if ok else "FAIL ") + msg)


def fn(src, head):
    m = re.search(re.escape(head) + r".*?\n\}\n", src, re.S)
    return m.group() if m else ""


put = fn(ui, "void tzr_mon_put(uint32_t p)")
txt = fn(ui, "static uint16_t tzr_mon_txt(char *b, uint32_t p)")
lane = fn(ui, "static uint16_t tzr_lane_col(const char *nm)")
gm = re.search(r"const uint8_t GM_DRUM\[NKIT\]\[NDRUM\] = \{.*?\};", seq, re.S)
nn = re.search(r"static const char X0X_NOTE_PACK\[\] = .*?static const char \*const X0X_NOTE_N\[12\] = \{.*?\};", names, re.S)
ring = re.search(r"uint32_t tzr_mon\[8\];\nuint8_t tzr_mon_n, tzr_mon_seq;\n", ui)
check(bool(put and txt and lane and gm and nn and ring), "ui.c has the ring of 8, tzr_mon_put, tzr_mon_txt and tzr_lane_col")
out_fn = usb[usb.index("static void midi_out_event(uint32_t pkt)"):]
out_fn = out_fn[:out_fn.index("\n}\n")]
check("TZR_MON_PUT(pkt);" in out_fn and "#define TZR_MON_PUT(pkt) tzr_mon_put(pkt)" in usb,
      "usb.c: every USB MIDI message out goes past the monitor")
check("TZR_MON_PUT(pkt | 0x80u);" in usb, "usb.c: the real-time messages in go past it with the in mark")
panel = main[main.index("uint8_t smk_ck_panel(uint32_t *last, uint32_t force)"):]
panel = panel[:panel.index("\n}\n")]
check("tzr_midi_line(53, 12);" in panel and "sig = (sig ^ tzr_mon_seq) * 16777619u;" in panel,
      "the Loopy panel has the MIDI line under the keys, and draws again when a message comes")
dk = fn(ui, "static UI_DRAW void tzr_drum_knobs(int pgi)")
check("tzr_midi_line(60, 19);" in dk, "the drum panel has the MIDI line where the hints were")
check("list_add(PR(R_ACT,ACT_MIDIMON,0,0));" in ui and '{"MIDI MONITOR", 0, 0, 0},' in ui,
      "GLO > MIDI + CLOCK has the MIDI MONITOR row")
sub = fn(ui, "static int list_sub_arrow(pref_t r, int d)")
check("r.kind == R_ACT && r.a == ACT_MIDIMON" in sub and "run_action(ACT_MIDIMON, 0);" in sub,
      "\">\" opens it (in Loopy mode SCALE is the clip keys')")
check("if (ui.overlay == O_MON && !ui.help) {" in ui and "tzr_mon_draw();" in ui, "the main area draws it over the view")
owned = fn(main, "uint8_t smk_ck_knobs_owned(void)")
check("ui.overlay == O_MON" in owned, "under it the knobs still send their CCs in Loopy mode")
if not (put and txt and lane and gm and nn and ring):
    sys.exit(1)

prog = r'''
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define NKIT 2
#define NDRUM 11
#define T_909 0
#define T_808 1
#define RGB(r, g, b) ((uint16_t)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3)))
#define C_GRAY 0x8410
#define TZR_TEAL RGB(46, 216, 182)
#define TZR_BLUE RGB(61, 165, 255)
#define TZR_CORAL RGB(255, 93, 108)
''' + nn.group() + r'''
#define NOTE_N X0X_NOTE_N
static struct { uint8_t ch[5]; } seq = {{15, 15, 1, 2, 3}};   /* the drum parts on channel 16, as the user's */
''' + gm.group() + r'''
static const char *const V909[NDRUM] = {"BD", "SD", "LT", "MT", "HT", "RS", "CP", "CH", "OH", "CR", "RD"};
static const char *const V808[NDRUM] = {"BD", "SD", "LT", "MT", "HT", "RS", "CP", "CB", "CY", "OH", "CH"};
static const char *engine_voice_name(int t, int v) { return t == T_808 ? V808[v] : V909[v]; }
static char *put_s(char *b, const char *s) { while (*s) *b++ = *s++; *b = 0; return b; }
static char *put_i(char *b, int v) { return b + sprintf(b, "%d", v); }
static char *put_note(char *b, int n) { b = put_s(b, NOTE_N[(n % 12 + 12) % 12]); return put_i(b, n / 12 - 1); }
''' + lane + ring.group() + put + txt + r'''
static int fails;
#define CHECK(c, m) do { if (!(c)) { printf("FAIL %s\n", m); fails++; } else printf("PASS %s\n", m); } while (0)
static uint32_t pk(uint32_t cable, uint32_t st, uint32_t d1, uint32_t d2)
{
    uint32_t cin = st >= 0xF0u ? 0xFu : st >> 4;
    return cable << 4 | cin | st << 8 | d1 << 16 | d2 << 24;
}
static uint32_t newest(uint32_t i) { return tzr_mon[(tzr_mon_n - 1u - i) & 7u]; }
static int says(uint32_t p, const char *want, uint16_t col)
{
    char t[40];
    uint16_t c = tzr_mon_txt(t, p);
    if (strcmp(t, want) || c != col)
        printf("  [%s] %04X, wanted [%s] %04X\n", t, c, want, col);
    return !strcmp(t, want) && c == col;
}
int main(void)
{
    uint8_t s0;
    tzr_mon_put(pk(1, 0x9F, 36, 100));
    CHECK(tzr_mon_n == 1 && newest(0) == pk(1, 0x9F, 36, 100), "a Note On goes in");
    s0 = tzr_mon_seq;
    tzr_mon_put(pk(1, 0x8F, 36, 0));
    tzr_mon_put(pk(1, 0x9F, 36, 0));
    tzr_mon_put(pk(0, 0xF8, 0, 0));
    tzr_mon_put(pk(0, 0xFE, 0, 0));
    tzr_mon_put(0x04u | 0xF0u << 8 | 0x7Eu << 16 | 0x7Fu << 24);   /* SysEx start */
    CHECK(tzr_mon_n == 1 && tzr_mon_seq == s0, "Note Off, a Note On of velocity 0, clock, sensing and SysEx stay out");
    tzr_mon_put(pk(0, 0xBF, 104, 60));
    tzr_mon_put(pk(0, 0xBF, 104, 64));
    tzr_mon_put(pk(0, 0xBF, 104, 69));
    CHECK(tzr_mon_n == 2 && newest(0) == pk(0, 0xBF, 104, 69) && tzr_mon_seq == (uint8_t)(s0 + 3),
          "a knob that turns keeps one line, with its last value (and the panels draw again)");
    tzr_mon_put(pk(0, 0xBF, 105, 10));
    CHECK(tzr_mon_n == 3, "another CC is a line of its own");
    tzr_mon_put(pk(0, 0xE1, 0, 64));
    tzr_mon_put(pk(0, 0xE1, 5, 70));
    CHECK(tzr_mon_n == 4 && newest(0) == pk(0, 0xE1, 5, 70), "a bend keeps its line");
    tzr_mon_put(pk(0, 0x91, 60, 96));
    tzr_mon_put(pk(0, 0x91, 60, 96));
    CHECK(tzr_mon_n == 6, "notes are not merged: each hit is a line");
    tzr_mon_put(pk(1, 0xFA, 0, 0) | 0x80u);
    CHECK(tzr_mon_n == 7 && (newest(0) & 0x80u) && (newest(0) & 0x10u), "Start in: kept with the in mark and its port");
    for (uint32_t i = 0; i < 9u; i++)
        tzr_mon_put(pk(0, 0x91, 48 + i, 100));
    CHECK(tzr_mon_n == 16 && newest(0) == pk(0, 0x91, 56, 100) && newest(7) == pk(0, 0x91, 49, 100),
          "the last 8 messages, newest first");
    CHECK(says(pk(1, 0x9F, 36, 100), "BD 36 V100", RGB(255, 93, 108)), "a drum's note: BD 36 V100 in the kick's colour");
    CHECK(says(pk(1, 0x9F, 42, 70), "CH 42 V70", RGB(61, 165, 255)), "the closed hat: CH 42, blue");
    CHECK(says(pk(0, 0x91, 60, 96), "C4 60 V96", TZR_CORAL), "another note: its name (C4 = 60), coral");
    CHECK(says(pk(0, 0x9F, 60, 96), "C4 60 V96", TZR_CORAL), "a note on the drums' channel that no drum plays: its name");
    CHECK(says(pk(0, 0xBF, 104, 69), "CC104 69", TZR_BLUE), "a CC: CC104 69, blue");
    CHECK(says(pk(0, 0xE0, 0, 64), "BEND 0", TZR_BLUE) && says(pk(0, 0xE0, 127, 127), "BEND 8191", TZR_BLUE),
          "a bend: its value round the middle");
    CHECK(says(pk(0, 0xFA, 0, 0), "START", TZR_TEAL) && says(pk(0, 0xFC, 0, 0), "STOP", TZR_TEAL)
          && says(pk(0, 0xFB, 0, 0), "CONTINUE", TZR_TEAL), "Start, Stop, Continue: words, teal");
    CHECK(says(pk(1, 0x9F, 44, 100), "PH 44 V100", RGB(61, 165, 255)) && says(pk(1, 0x9F, 54, 80), "TB 54 V80", RGB(242, 92, 211))
          && says(pk(1, 0x9F, 53, 70), "RB 53 V70", RGB(242, 92, 211)) && says(pk(1, 0x9F, 57, 90), "CR2 57 V90", RGB(242, 92, 211)),
          "1.0.10: the PADS: DRUMS notes that no drum voice plays, by their pads' names (PH TB RB CR2)");
    CHECK(says(pk(1, 0xAF, 36, 80), "BD AT 80", RGB(255, 93, 108)) && says(pk(1, 0xAF, 60, 40), "C4 AT 40", TZR_CORAL),
          "1.0.10: a pad's pressure (Poly AT) by its drum: BD AT 80 in the kick's colour; another note by its name");
    {
        uint8_t n0 = tzr_mon_n;
        tzr_mon_put(pk(1, 0xAF, 36, 20));
        tzr_mon_put(pk(1, 0xAF, 36, 50));
        tzr_mon_put(pk(1, 0xAF, 36, 90));
        CHECK(tzr_mon_n == (uint8_t)(n0 + 1) && newest(0) == pk(1, 0xAF, 36, 90), "1.0.10: a pad's pressure that moves keeps its line");
        tzr_mon_put(pk(1, 0xAF, 38, 30));
        CHECK(tzr_mon_n == (uint8_t)(n0 + 2), "another pad's pressure: a line of its own");
    }
    seq.ch[0] = 9;
    CHECK(says(pk(1, 0x9F, 49, 90), "CY 49 V90", RGB(242, 92, 211)) && says(pk(1, 0x99, 49, 90), "CR 49 V90", RGB(242, 92, 211)),
          "each drum part by its own channel (909 on 10: CR; 808 on 16: CY)");
    CHECK(says(pk(1, 0x99, 56, 100), "CB 56 V100", RGB(242, 92, 211)) && says(pk(1, 0x9F, 51, 100), "RD 51 V100", RGB(242, 92, 211)),
          "1.0.10: the 909's CB and the 808's RD pads (no voice of their own) by their names");
    printf("tzr-midi-mon: %d fail(s)\n", fails);
    return fails != 0;
}
'''
with tempfile.TemporaryDirectory() as d:
    c = Path(d) / "t.c"
    c.write_text(prog)
    exe = Path(d) / "t"
    r = subprocess.run(["cc", "-std=c99", "-Wall", "-Wextra", "-Wno-unused-function", "-o", str(exe), str(c)],
                       capture_output=True, text=True)
    if r.returncode:
        print(r.stdout + r.stderr)
        print("FAIL the monitor's code does not build on the host")
        sys.exit(1)
    r = subprocess.run([str(exe)], capture_output=True, text=True)
    print(r.stdout, end="")
    fails += r.returncode != 0
print(f"tzr-midi-mon: {'ok' if not fails else 'FAILED'}")
sys.exit(1 if fails else 0)
