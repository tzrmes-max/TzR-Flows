#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""LOOP.Y Flow 1.0.13: in Loopy mode the wheels go out as MIDI on the keys' channel (CLIP KEYS CH).

main_fm1.c tzr_wheels_midi reads the wheels as smk_wheels does (the pitch wheel's rest is its centre, the ranges grow
to what the hand reaches, a dead zone, jitter is not a move) and sends the pitch wheel as Pitch Bend (8192 at rest,
0-16383) and the mod wheel as CC 1 (0 down, 127 up), through tzr_ck_wheel_send (ck_send on the keys' channel).
Outside Loopy mode it sends nothing, and puts a moved wheel back (8192, 0) once.
The test cuts the function out of main_fm1.c, builds it on the host with stub wheels, moves them, and checks the
call sites and the send helper in the source."""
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
m = re.search(r"CK_FN static void tzr_wheels_midi\(void\)\n\{.*?\n\}\n", main, re.S)
check(m is not None, "main_fm1.c: tzr_wheels_midi found")

C = r'''#include <stdio.h>
#include <stdint.h>
#define CK_FN
static struct { uint16_t wheel[2]; uint16_t wheel_mod_seq; uint32_t frames; } fm1_in;
static uint8_t clip_grid_mode, busy;
static int ui_project_busy(void) { return busy; }
static unsigned n;
static void tzr_ck_wheel_send(uint32_t st, uint32_t d1, uint32_t d2)
{
    if (st == 0xE0u) printf(" PB%u", (unsigned)(d1 | d2 << 7)); else printf(" CC%u=%u", (unsigned)d1, (unsigned)d2);
    n++;
}
@FN@
static void pitch(int v) { fm1_in.wheel[0] = (uint16_t)v; tzr_wheels_midi(); }
static void mod(int v) { fm1_in.wheel[1] = (uint16_t)v; fm1_in.wheel_mod_seq++; tzr_wheels_midi(); fm1_in.wheel_mod_seq++; tzr_wheels_midi(); }
static void line(const char *what) { printf(" |%s %u\n", what, n); n = 0; }
int main(void)
{
    int v, i;
    fm1_in.wheel[0] = 512; fm1_in.wheel[1] = 615;      /* pitch at rest (its centre), mod down */
    fm1_in.frames = 100; clip_grid_mode = 1;
    tzr_wheels_midi(); line("settling");
    fm1_in.frames = 400;
    for (v = 0; v < 50; v++) tzr_wheels_midi();
    line("rest");
    for (i = 0; i < 600; i++) pitch(1012);              /* the first time at each end: the range grows to it */
    for (i = 0; i < 600; i++) pitch(12);
    pitch(512); line("learn");
    for (v = 512; v <= 1012; v += 25) pitch(v);         /* a sweep up */
    line("up");
    pitch(1012); pitch(1010); pitch(1012); pitch(1009); line("held-top");
    pitch(800); pitch(802); pitch(798); pitch(803); line("held-mid");
    pitch(512); line("back");
    for (v = 512; v >= 12; v -= 25) pitch(v);
    line("down");
    pitch(515); line("back2");
    for (v = 615; v >= 485; v -= 13) mod(v);            /* the mod wheel up (high ADC is down) */
    line("mod-up");
    mod(486); mod(485); mod(486); line("mod-held");
    mod(615); line("mod-down");
    pitch(900); mod(500); line("bent");
    clip_grid_mode = 0; tzr_wheels_midi(); line("leave");
    pitch(1000); mod(485); pitch(100); mod(615); pitch(512); line("drums");
    clip_grid_mode = 1; tzr_wheels_midi(); line("back-loopy");
    busy = 1; pitch(900); line("busy");
    return 0;
}
'''
out = ""
if m:
    with tempfile.TemporaryDirectory() as d:
        src = Path(d) / "t.c"
        src.write_text(C.replace("@FN@", m.group(0)))
        exe = Path(d) / "t"
        cc = subprocess.run(["cc", "-std=c11", "-Wall", "-Werror", "-Wno-unused-function", str(src), "-o", str(exe)],
                            capture_output=True, text=True)
        check(cc.returncode == 0, "tzr_wheels_midi builds on the host" + ("" if cc.returncode == 0 else "\n" + cc.stderr[-2000:]))
        if cc.returncode == 0:
            out = subprocess.run([str(exe)], capture_output=True, text=True).stdout
print(out, end="")
res = {}
for ln in out.splitlines():
    body, _, tail = ln.rpartition(" |")
    name, cnt = tail.split()
    res[name] = (body.split(), int(cnt))


def vals(name, kind):
    return [int(x[2:]) for x in res.get(name, ([], 0))[0] if x.startswith(kind)]


check(res.get("settling", (None, 1))[1] == 0 and res.get("rest", (None, 1))[1] == 0,
      "nothing while the readings settle, and nothing for a wheel at rest")
check(vals("learn", "PB")[-1:] == [8192] if vals("learn", "PB") else False,
      "the first time at the ends (the range grows), then back at rest: 8192")
up = vals("up", "PB")
check(len(up) >= 10 and up == sorted(up) and up[-1] == 16383 and up[0] > 8192,
      f"the pitch wheel up: Pitch Bend rises above 8192 to 16383 ({len(up)} messages)")
check(res.get("held-top", (None, 1))[1] == 0 and res.get("held-mid", ([], 0))[1] == 1,
      "held at the top: no more messages; held in the middle: one message, then jitter of up to 5 counts sends nothing")
check(vals("back", "PB") == [8192], "back at rest: 8192 once")
dn = vals("down", "PB")
check(len(dn) >= 10 and dn == sorted(dn, reverse=True) and dn[-1] == 0 and dn[0] < 8192,
      f"the pitch wheel down: Pitch Bend falls below 8192 to 0 ({len(dn)} messages)")
check(vals("back2", "PB") == [8192], "a few counts from the centre is the rest: 8192")
mu = [int(x.split("=")[1]) for x in res.get("mod-up", ([], 0))[0] if x.startswith("CC1=")]
check(len(mu) >= 5 and mu == sorted(mu) and mu[-1] == 127 and all(x.startswith("CC1=") for x in res.get("mod-up", ([], 0))[0]),
      f"the mod wheel up: CC 1 rises to 127 ({len(mu)} messages, only CC 1)")
check(res.get("mod-held", (None, 1))[1] == 0, "the mod wheel held at the top, a count of jitter: nothing more")
check(res.get("mod-down", ([], 0))[0] == ["CC1=0"], "the mod wheel down: CC 1 0")
check(res.get("leave", ([], 0))[0] == ["PB8192", "CC1=0"],
      "leaving Loopy mode with both wheels moved: Pitch Bend 8192 and CC 1 0, once")
check(res.get("drums", (None, 1))[1] == 0, "outside Loopy mode the wheels send nothing")
check(res.get("back-loopy", (None, 1))[1] == 0, "back in Loopy mode at rest: nothing")
check(res.get("busy", (None, 1))[1] == 0, "while a project loads or saves: nothing")

check("CK_FN static void tzr_ck_wheel_send(uint32_t st, uint32_t d1, uint32_t d2) { ck_send(st | ck.ch, d1, d2); }" in main,
      "the wheels go out through ck_send on the keys' channel (USB LOOP.Y Control, Bluetooth, TRS)")
check("    smk_wheels();\n    tzr_wheels_midi();" in main
      and "            smk_wheels();                           /* (the wheels follow the hand, not the screen) */\n            tzr_wheels_midi();" in main,
      "it runs each frame and between frames, after smk_wheels")
check(main.index("CK_FN static void tzr_wheels_midi(void)") < main.index("static void smk_wheels(void)"),
      "tzr_wheels_midi is outside smk_wheels (which the sound tests cut out unchanged)")

print(f"tzr-wheels-midi: {fails} fail(s)")
sys.exit(1 if fails else 0)
