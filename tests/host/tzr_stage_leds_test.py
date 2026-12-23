#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""LOOP.Y Flow 1.0.19: in clip mode the SCALE, CHORD and ARP buttons are lit while their stage is ON, dark while
it is OFF, whatever the X0X UI lights (an open page, the GEN view). Out of clip mode they light as before.
The other buttons, KNOB BANK and FADER BANK do not change (BEHAVIOR.md CLP-75).
The test cuts the SMK-37 plat_leds out of plat_fm1.c and builds it on the host with every stage ON value."""
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
APP = ROOT / "firmware/src/app"
fails = 0


def check(ok, msg):
    global fails
    fails += not ok
    print(("PASS " if ok else "FAIL ") + msg)


plat = (APP / "plat_fm1.c").read_text()
smk = plat.split("#if BOARD_SMK37\n/* SMK-37 Pro LEDs", 1)[1]
m = re.search(r"\nvoid plat_leds\(uint32_t buttons, uint32_t keys\)\n\{.*?\n\}\n", smk, re.S)
check(m is not None, "plat_fm1.c: the SMK-37 plat_leds")
fn = m.group(0) if m else ""
enum = re.search(r"enum \{ B_FX,.*?NB \};", (APP / "plat.h").read_text(), re.S)
pm = re.search(r"#if BOARD_SMK37.*?PANEL_DEFAULT = \{\s*[^{]*\{([0-9, ]+)\}", (APP / "panel.c").read_text(), re.S)
check(enum is not None and pm is not None, "plat.h buttons and the SMK-37 panel map")
main = (APP / "main_fm1.c").read_text()
check("uint8_t smk_ck_stage_on(void) { return (uint8_t)(clip_grid_mode ? ck.on & 7u : 0u); }" in main,
      "main_fm1.c: smk_ck_stage_on is ck.on (bit 0 SCALE, 1 CHORD, 2 ARP) in clip mode, 0 out of it")

C = r'''#include <stdint.h>
#include <stdio.h>
%s
#define SMK_NLED 19u
enum { SMK_BTN_KNOB_BANK = 0, SMK_BTN_FADER_BANK = 1 };
static struct { uint8_t btn[NB]; } panel = {{%s}};
static uint8_t fm1_led[SMK_NLED], smk_fbank, t_clip, t_on, t_kb;
static uint32_t smk_keys_lit;
uint8_t smk_kbank_lit(void) { return t_kb; }
uint8_t smk_clip_mode_on(void) { return t_clip; }
uint8_t smk_ck_stage_on(void) { return t_on; }
%s
int main(void)
{
    static const uint32_t masks[] = {0u, (1u << NB) - 1u, 1u << B_SEL | 1u << B_ARP, 1u << B_PLAY | 1u << B_ENV, 1u << B_REC};
    unsigned c, on, mi, kb, fb, i;
    for (c = 0; c < 2; c++) for (on = 0; on < 8; on++) for (mi = 0; mi < 5; mi++) for (kb = 0; kb < 2; kb++) for (fb = 0; fb < 2; fb++) {
        t_clip = (uint8_t)c; t_on = (uint8_t)(c ? on : 0u); t_kb = (uint8_t)kb; smk_fbank = (uint8_t)fb;
        plat_leds(masks[mi], 0x55u);
        printf("%%u %%u %%u %%u %%u %%u", c, on, mi, kb, fb, (unsigned)smk_keys_lit);
        for (i = 0; i < SMK_NLED; i++) printf(" %%u", (unsigned)fm1_led[i]);
        printf("\n");
    }
    return 0;
}
''' % (enum.group(0) if enum else "", pm.group(1) if pm else "", fn)

out = ""
with tempfile.TemporaryDirectory() as tmp:
    src = Path(tmp) / "leds.c"
    src.write_text(C)
    exe = Path(tmp) / "leds"
    r = subprocess.run(["cc", "-std=c99", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter", str(src), "-o", str(exe)],
                       capture_output=True, text=True)
    check(r.returncode == 0, "host build of plat_leds" + ("" if not r.returncode else ": " + r.stderr[:400]))
    if not r.returncode:
        out = subprocess.run([str(exe)], capture_output=True, text=True, check=True).stdout

btn = [int(x) for x in pm.group(1).split(",")] if pm else []
names = re.findall(r"B_\w+", enum.group(0)) if enum else []
B = {n: i for i, n in enumerate(names)}
masks = [0, (1 << len(names)) - 1, 1 << B.get("B_SEL", 0) | 1 << B.get("B_ARP", 0),
         1 << B.get("B_PLAY", 0) | 1 << B.get("B_ENV", 0), 1 << B.get("B_REC", 0)]
stage = {B.get("B_SEL"): 0, B.get("B_ENV"): 1, B.get("B_ARP"): 2}
bad, rows = [], 0
for line in out.splitlines():
    v = [int(x) for x in line.split()]
    c, on, mi, kb, fb, keys, led = v[0], v[1], v[2], v[3], v[4], v[5], v[6:]
    rows += 1
    want = [0] * 19
    for i, b in enumerate(btn):
        lit = masks[mi] >> i & 1
        if c and i in stage:
            lit = on >> stage[i] & 1
        want[b] = lit
    want[1] = fb                       # FADER BANK
    want[0] = kb                       # KNOB BANK
    if led != want or keys != 0x55:
        bad.append(line)
check(rows == 2 * 8 * 5 * 2 * 2, "plat_leds ran %d cases" % rows)
check(not bad, "clip mode: SCALE/CHORD/ARP lit only while ON; out of clip mode and every other LED as before"
      + ("" if not bad else " (first bad: %s)" % bad[0]))
print("tzr-stage-leds: %d fail(s)" % fails)
sys.exit(1 if fails else 0)
