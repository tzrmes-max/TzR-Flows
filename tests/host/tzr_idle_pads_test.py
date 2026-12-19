#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""LOOP.Y Flow: idle clip pads glow (GLO > KEYS + SCREEN > IDLE PADS, 0-8, default 2 from 1.0.15, not saved).

Loopy sends an idle clip (an empty slot or a clip that does not play, LIM-03) in the darkest shade v of an
Akai group (v = 7, 11, ... 59). DnBOX sent that shade's own owner table level (CLP-13), a few steps of 255.
LOOP.Y Flow sends the group's full shade (v - 2) at IDLE PADS / 16 of its table level (smk_clip_pad_glow):
8 is the level / 2 of a lit pad, 4 half of that, 0 a dark pad. Brightness 0 (the off half of a blink) sends 0.
The test builds the helper on the host for every idle shade, glow and channel, and checks the firmware
source: smk_pads, the setting's variable, and the GLO row."""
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


C = r'''#include <stdio.h>
#include <stdint.h>
#include "app/apc40_lcd565.h"
#include "app/apc40_lcd_idle.h"
#include "app/apc40_pad_owner.h"
#include "app/smk_clip_colour.h"
int main(void)
{
    for (unsigned v = 0; v < 128; v++)
        for (unsigned g = 0; g <= 9; g++)
            for (unsigned b = 0; b < 2; b++)
                for (unsigned k = 0; k < 3; k++)
                    printf("%u %u %u %u %u %u\n", v, g, b ? 255u : 0u, k, (unsigned)smk_clip_idle_shade(v),
                           (unsigned)smk_clip_pad_glow(APC40_PAD_OWNER[v][k], b ? 255u : 0u, g));
    return 0;
}
'''

owner = [tuple(int(x) for x in t) for t in re.findall(r"\{(\d+),(\d+),(\d+)\}",
         (APP / "apc40_pad_owner.h").read_text().split("APC40_PAD_OWNER[128][3] = {", 1)[1])][:128]
check(len(owner) == 128, "APC40_PAD_OWNER: 128 entries")

with tempfile.TemporaryDirectory() as tmp:
    src = Path(tmp) / "glow.c"
    src.write_text(C)
    exe = Path(tmp) / "glow"
    r = subprocess.run(["cc", "-std=c99", "-Wall", "-Wextra", "-Werror", "-I", str(ROOT / "firmware/src"),
                        str(src), "-o", str(exe)], capture_output=True, text=True)
    check(r.returncode == 0, "host build of smk_clip_pad_glow" + ("" if not r.returncode else ": " + r.stderr[:300]))
    out = subprocess.run([str(exe)], capture_output=True, text=True, check=True).stdout if not r.returncode else ""

got, idle = {}, set()
for line in out.splitlines():
    v, g, b, k, i, x = (int(n) for n in line.split())
    got[(v, g, b, k)] = x
    if i:
        idle.add(v)
IDLE = set(range(7, 60, 4))
check(idle == IDLE, f"idle shades are 7, 11, ... 59 ({sorted(idle)})")
# The rule, byte-exact: full level x brightness x min(glow, 8) / 4080.
bad = [(v, g, b, k) for (v, g, b, k), x in got.items() if x != owner[v][k] * b * min(g, 8) // 4080]
check(not bad, f"smk_clip_pad_glow = level x brightness x glow / (255 x 16), glow above 8 counts as 8 {bad[:4]}")
# 8: exactly the lit level / 2 of the full shade (smk_clip_pad_level of v - 2).
check(all(got[(v - 2, 8, 255, k)] == owner[v - 2][k] * 255 // 510 for v in IDLE for k in range(3)),
      "IDLE PADS 8: an idle pad is as bright as its group's lit pad")
check(all(got[(v, g, 0, k)] == 0 for v in range(128) for g in range(10) for k in range(3)), "brightness 0: dark")
check(all(got[(v, 0, 255, k)] == 0 for v in range(128) for k in range(3)), "IDLE PADS 0 (OFF): dark")
# The default, 2 (1.0.7: 4 was a bit too bright; 1.0.15: 3 too), is still brighter than DnBOX's idle pad (the darkest
# shade's own level) for every group.
for v in sorted(IDLE):
    new = tuple(got[(v - 2, 2, 255, k)] for k in range(3))
    print(f"  vel {v:2d}: DnBOX {owner[v]}  LOOP.Y Flow (IDLE PADS 2) {new}")
check(all(max(got[(v - 2, 2, 255, k)] for k in range(3)) > max(owner[v]) for v in IDLE),
      "IDLE PADS 2: every idle shade glows brighter than DnBOX's idle pad")

main = (APP / "main_fm1.c").read_text()
pads = main.split("static void smk_pads(void)")[1].split("\n}\n")[0]
check("if (v && SMK_CLIP_IDLE_PAD_LIFT && (smk_clip_idle_shade(v) || tzr_white_idle(v))) {" in pads
      and "const uint8_t *full = APC40_PAD_OWNER[tzr_idle_full(v)];" in pads and "uint32_t glow = tzr_idle_pads;" in pads
      and all(f"smk_clip_pad_glow(full[{k}], brightness, glow)" in pads for k in range(3)),
      "smk_pads: an idle shade glows in its group's full shade at IDLE PADS / 16")
check("} else if (v) padled_set(pad, smk_clip_pad_level(rgb[0], v, brightness)" in pads,
      "smk_pads: every other velocity keeps DnBOX's level / 2 (smk_clip_pad_level)")
check(main.count("volatile uint8_t tzr_idle_pads = 2u;") == 1, "main_fm1.c: IDLE PADS starts at 2 (not saved)")

ui = (APP / "ui.c").read_text()
check('static const x0x_param_t IDLEPADS_P = {"IDLE PADS", 8, 2, 0};' in ui, "ui.c: IDLE PADS, 0-8, default 2")
check("case R_IDLEPADS: tzr_idle_pads = (uint8_t)(v < 0 ? 0 : v > 8 ? 8 : v); break;" in ui,
      "ui.c: a change is kept between 0 and 8 and not saved (no proj.set field)")
check('case R_IDLEPADS: if (v) put_i(num, v); else put_s(num, "OFF"); return;' in ui, "ui.c: 0 shows as OFF")
sect = ui.split("static void global_section(int g)")[1].split("\n}\n")[0]
case3 = sect.split("case 3:")[1].split("case 4:")[0]
check("#if X0X_AUDIO_ROW\n        list_add(PR(R_IDLEPADS,0,0,0));" in case3,
      "GLO > KEYS + SCREEN lists IDLE PADS in the firmware (X0X_AUDIO_ROW), not in the host builds")
check("R_AUDIO, R_IDLEPADS, R_LOOPBARS, R_KNOBSENS, R_PLAYNOTE };" in ui,
      "ui.c: R_IDLEPADS, R_LOOPBARS (and 1.0.12's R_KNOBSENS) are the last row kinds, so no other value moves")
# the Loopy screen's loop length (tzr_loopy_screen.h), the row after IDLE PADS
check('static const x0x_param_t LOOPBARS_P = {"LOOP BARS", 5, 0, LOOPBARS_N};' in ui
      and 'static const char *const LOOPBARS_N[] = {"AUTO", "1", "2", "4", "8", "16"};' in ui,
      "ui.c: LOOP BARS, AUTO (measured from the first loop) or 1, 2, 4, 8, 16 bars")
check("case R_LOOPBARS: tzr_loop_bars = (uint8_t)(v < 0 ? 0 : v > 5 ? 5 : v); break;" in ui
      and "list_add(PR(R_IDLEPADS,0,0,0));                 /* LOOP.Y Flow */\n        list_add(PR(R_LOOPBARS,0,0,0));" in case3,
      "GLO > KEYS + SCREEN lists LOOP BARS after IDLE PADS, kept between AUTO and 16, not saved")
check("s.len = tzr_loop_bars ? (1u << (tzr_loop_bars - 1u)) * 96u : tzr_loop_len;" in main,
      "the Loopy screen takes LOOP BARS as 1 << (n - 1) bars of 96 pulses, or the measured length")

print(f"tzr-idle-pads: {fails} fail(s)")
sys.exit(1 if fails else 0)
