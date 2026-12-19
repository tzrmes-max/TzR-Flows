#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""LOOP.Y Flow 1.0.12: GLO > MIDI + CLOCK > PLAY NOTE (OFF at power-on, not saved).

Outside Loopy mode DnBOX sends PLAY as note 0x5B on channel 16 (MID-14), the drums' channel in LOOP.Y Flow, so a
drum instrument on channel 16 played it. 1.0.12 sends it only with PLAY NOTE on, and a Note Off only after a Note On
it sent. In Loopy mode PLAY stays the APC40's transport note (channel 1), as before.
The test builds main_fm1.c's smk_play_note_button (cut from the source) on the host with smk_apc40.h, presses PLAY
in each case, and checks the GLO row in ui.c."""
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


main = (APP / "main_fm1.c").read_text()
ui = (APP / "ui.c").read_text()
m = re.search(r"volatile uint8_t tzr_play_note;\nvoid smk_play_note_button\(uint8_t pressed, uint8_t home_held\)\n\{.*?\n\}\n", main, re.S)
check(m is not None, "main_fm1.c: tzr_play_note (no initializer: OFF at power-on) and smk_play_note_button found")

C = r'''#include <stdio.h>
#include <stdint.h>
#include "app/smk_apc40.h"
static uint8_t clip_grid_mode;
static unsigned n;
static uint32_t pk[16];
static void apc_out(uint32_t p) { if (n < 16) pk[n] = p; n++; }
@FN@
static void press(uint8_t p, uint8_t home) { smk_play_note_button(p, home); }
static void show(const char *what) { unsigned i; printf("%s %u", what, n); for (i = 0; i < n && i < 16; i++) printf(" %08x", pk[i]); printf("\n"); n = 0; }
int main(void)
{
    press(1, 0); press(0, 0); show("off");
    tzr_play_note = 1; press(1, 0); press(0, 0); show("on");
    press(1, 0); tzr_play_note = 0; press(0, 0); show("off-while-held");
    press(1, 0); tzr_play_note = 1; press(0, 0); show("on-while-held");
    clip_grid_mode = 1; press(1, 0); press(0, 0); show("loopy"); clip_grid_mode = 0;
    press(1, 1); press(0, 1); show("home");
    return 0;
}
'''
out = ""
if m:
    with tempfile.TemporaryDirectory() as d:
        src = Path(d) / "t.c"
        src.write_text(C.replace("@FN@", m.group(0)))
        exe = Path(d) / "t"
        cc = subprocess.run(["cc", "-std=c11", "-Wall", "-Werror", "-Wno-unused-function", "-I", str(ROOT / "firmware/src"),
                             str(src), "-o", str(exe)], capture_output=True, text=True)
        check(cc.returncode == 0, "smk_play_note_button builds on the host" + ("" if cc.returncode == 0 else "\n" + cc.stderr[-2000:]))
        if cc.returncode == 0:
            out = subprocess.run([str(exe)], capture_output=True, text=True).stdout
print(out, end="")
res = {line.split()[0]: line.split()[1:] for line in out.splitlines()}
ON, OFF = "7f5b9f09", "005b8f08"          # Note On 0x5B velocity 127 / Note Off, channel 16 (USB-MIDI packets)
check(res.get("off") == ["0"], "PLAY NOTE off (power-on): PLAY outside Loopy sends no note")
check(res.get("on") == ["2", ON, OFF], "PLAY NOTE on: Note On 0x5B on channel 16 at the press, Note Off at the release")
check(res.get("off-while-held") == ["2", ON, OFF], "turned off while PLAY is held: the release still sends its Note Off")
check(res.get("on-while-held") == ["0"], "turned on while PLAY is held: no Note Off for a Note On it never sent")
check(res.get("loopy") == ["0"], "in Loopy mode this note is not sent (PLAY is the APC40's transport there)")
check(res.get("home") == ["0"], "HOME + PLAY sends nothing, as in DnBOX")

check('static const x0x_param_t PLAYNOTE_P = {"PLAY NOTE", 1, 0, ONOFF_N};' in ui
      and "case R_PLAYNOTE: tzr_play_note = (uint8_t)(v != 0); break;" in ui and "case R_PLAYNOTE: return tzr_play_note;" in ui,
      "ui.c: PLAY NOTE, OFF or ON, OFF the default, not saved (no proj.set field)")
sect = ui.split("static void global_section(int g)")[1].split("\n}\n")[0]
case0 = sect.split("case 0:")[1].split("case 1:")[0]
check("list_add(PR(R_CKCH,0,0,0));\n#if X0X_AUDIO_ROW\n        list_add(PR(R_PLAYNOTE,0,0,0));" in case0,
      "GLO > MIDI + CLOCK lists PLAY NOTE after the keys' channel, in the firmware (X0X_AUDIO_ROW) only")

print(f"tzr-play-note: {fails} fail(s)")
sys.exit(1 if fails else 0)
