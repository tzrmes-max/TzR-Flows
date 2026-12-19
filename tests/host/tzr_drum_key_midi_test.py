#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""LOOP.Y Flow TZR-DRM-01: a drum key that sounds the drum also sends its MIDI note (NOTES OUT on, the part's
MIDI channel, GM_DRUM, Note On then Note Off), as a sequencer step does. Incoming MIDI drums do not echo out.
Runs engine.c's real tzr_drum_key_midi with the real GM_DRUM table."""
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
eng = (ROOT / "firmware/src/app/engine.c").read_text()
seqc = (ROOT / "firmware/src/seq/sequencer.c").read_text()
fails = 0


def check(ok, msg):
    global fails
    fails += not ok
    print(("PASS " if ok else "FAIL ") + msg)


fn = re.search(r"static void tzr_drum_key_midi\(.*?\n\}\n", eng, re.S)
gm = re.search(r"const uint8_t GM_DRUM\[NKIT\]\[NDRUM\] = \{.*?\};", seqc, re.S)
check(bool(fn) and bool(gm), "engine.c tzr_drum_key_midi and sequencer.c GM_DRUM are there")
cdrum = eng[eng.index("} else if (type == C_DRUM) {"):]
cdrum = cdrum[:cdrum.index("\n        }")]
check("s_drum(0, (int)(a & 15u), (int)b, (float)v / 4095.0f);" in cdrum and "tzr_drum_key_midi(a, b, v);" in cdrum,
      "the C_DRUM command (drum keys, audition) sounds the drum and sends its note")
check(re.search(r"if \(!\(a & 0x10u\)\)[^\n]*\n\s*tzr_drum_key_midi\(a, b, v\);", cdrum) is not None,
      "a PADS: DRUMS pad's voice (0x10) sends no MIDI from the engine (the pad sends its own)")
mi = eng[eng.index("static void midi_in(uint32_t pkt)"):]
mi = mi[:mi.index("\n}\n")]
check("tzr_drum_key_midi" not in mi and "engine_drum(" not in mi, "MIDI in drums do not go out again (no echo)")
if not (fn and gm):
    sys.exit(1)
prog = r'''
#include <stdint.h>
#include <stdio.h>
#define NKIT 2
#define NDRUM 11
#define SEQ_CH_OFF 0xFFu
static struct { uint8_t send_notes, ch[5]; } seq;
''' + gm.group() + r'''
static uint32_t out[16], n;
static void s_midi(void *x, uint8_t st, uint8_t d1, uint8_t d2)
{
    (void)x;
    if (n < 16u) out[n++] = (uint32_t)st << 16 | (uint32_t)d1 << 8 | d2;
}
''' + fn.group() + r'''
int main(void)
{
    int fails = 0;
#define CHECK(c, m) do { if (!(c)) { printf("FAIL %s\n", m); fails++; } else printf("PASS %s\n", m); } while (0)
    seq.send_notes = 1; seq.ch[0] = 15; seq.ch[1] = 10;
    tzr_drum_key_midi(0u, 1u, 4095u);                     /* 909 SD, full */
    CHECK(n == 2u && out[0] == (0x9Fu << 16 | 38u << 8 | 127u) && out[1] == (0x8Fu << 16 | 38u << 8),
          "909 SD key: Note On 38 vel 127 then Note Off, channel 16");
    n = 0; tzr_drum_key_midi(1u, 7u, 3071u);              /* 808 CB, 0.75 (the audition velocity) */
    CHECK(n == 2u && out[0] == (0x9Au << 16 | 56u << 8 | 95u), "808 CB audition: note 56 vel 95 channel 11");
    n = 0; tzr_drum_key_midi(0u, 0u, 1u);
    CHECK(n == 2u && (out[0] & 0x7Fu) == 1u, "a very soft hit is velocity 1, not a Note Off");
    n = 0; seq.send_notes = 0; tzr_drum_key_midi(0u, 0u, 4095u);
    CHECK(n == 0u, "NOTES OUT off: nothing");
    n = 0; seq.send_notes = 1; seq.ch[0] = SEQ_CH_OFF; tzr_drum_key_midi(0u, 0u, 4095u);
    CHECK(n == 0u, "the part's MIDI channel OFF: nothing");
    n = 0; seq.ch[0] = 9; tzr_drum_key_midi(2u, 0u, 4095u); tzr_drum_key_midi(0u, 11u, 4095u);
    CHECK(n == 0u, "no kit or voice out of range");
    printf("tzr-drum-key-midi: %d fail(s)\n", fails);
    return fails ? 1 : 0;
}
'''
with tempfile.TemporaryDirectory() as d:
    src = Path(d) / "t.c"
    src.write_text(prog)
    exe = Path(d) / "t"
    r = subprocess.run(["cc", "-std=c99", "-Wall", "-Wextra", "-Werror", str(src), "-o", str(exe)],
                       capture_output=True, text=True)
    if r.returncode:
        print(r.stderr)
        check(False, "compiles")
    else:
        r = subprocess.run([str(exe)], capture_output=True, text=True)
        print(r.stdout, end="")
        fails += r.returncode != 0
print(f"tzr_drum_key_midi_test.py: {fails} fail(s)")
sys.exit(1 if fails else 0)
