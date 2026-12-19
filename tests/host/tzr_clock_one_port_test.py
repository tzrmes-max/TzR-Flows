#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""LOOP.Y Flow TZR-CLK-01: a host that sends its MIDI clock to both USB ports of the keyboard (Loopy: LOOP.Y Control
and LOOP.Y Drums both ticked) gives the sequencer every tick once, not twice. Runs usb.c's real usb_rt_port_take
and the real ep1_rx branch logic on packets of both cables."""
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
usb = (ROOT / "firmware/src/usb.c").read_text()
fails = 0


def check(ok, msg):
    global fails
    fails += not ok
    print(("PASS " if ok else "FAIL ") + msg)


m = re.search(r"static uint8_t usb_rt_port;.*?\nstatic int usb_rt_port_take\(.*?\n\}\n", usb, re.S)
check(bool(m), "usb.c: usb_rt_port_take is there")
rx = usb[usb.index("static void ep1_rx(void)"):]
rx = rx[:rx.index("\n}\n")]
check("if ((cin == 0xFu || cin == 3u) && !usb_rt_port_take(port2, ep1rx[i + 1], fm1_ms))" in rx and
      rx.index("usb_rt_port_take(port2") < rx.index("(void)midi_in_put(pkt & ~0xF0u);"),
      "ep1_rx: Clock/Start/Stop/Song Position pass usb_rt_port_take before the MIDI in ring")
check(usb.index("static int usb_rt_port_take(") < usb.index("static void ep1_rx(void)"), "declared before ep1_rx")
if not m:
    sys.exit(1)
prog = r'''
#include <stdint.h>
#include <stdio.h>
''' + m.group() + r'''
static uint32_t now, put[256], nput;
/* the ep1_rx branch of a real-time packet (cable, status) */
static void rx(uint32_t cable, uint32_t st)
{
    uint32_t cin = st == 0xF2u ? 3u : 0xFu;
    if ((cin == 0xFu || cin == 3u) && !usb_rt_port_take(cable, st, now))
        return;
    if (nput < 256u) put[nput++] = st;
}
#define CHECK(c, m) do { if (!(c)) { printf("FAIL %s\n", m); fails++; } else printf("PASS %s\n", m); } while (0)
int main(void)
{
    int fails = 0, k;
    uint32_t clocks = 0;
    now = 1000u;
    /* Loopy: Start and 96 clocks (1 bar) to both ports, the same instant each */
    rx(0u, 0xFAu); rx(1u, 0xFAu);
    for (k = 0; k < 96; k++) { now += 22u; rx(1u, 0xF8u); rx(0u, 0xF8u); }
    for (k = 0; k < (int)nput; k++) clocks += put[k] == 0xF8u;
    CHECK(put[0] == 0xFAu && (nput < 2u || put[1] != 0xFAu), "one Start, not two");
    CHECK(clocks == 96u, "96 clocks in, 96 to the sequencer (not 192)");
    /* Loopy stops: one Stop */
    nput = 0; now += 22u; rx(0u, 0xFCu); rx(1u, 0xFCu);
    CHECK(nput == 1u && put[0] == 0xFCu, "one Stop");
    /* the clock only to LOOP.Y Drums now (Control unticked): after a pause its Start and clocks are taken */
    nput = 0; now += 2000u; rx(1u, 0xFAu); now += 22u; rx(1u, 0xF8u);
    CHECK(nput == 2u && put[0] == 0xFAu && put[1] == 0xF8u, "after a pause the other port's Start and clock are taken");
    /* the port with the clock goes quiet while the other goes on: it gets the clock after 300 ms */
    nput = 0;
    for (k = 0; k < 30; k++) { now += 22u; rx(0u, 0xF8u); }
    CHECK(nput > 0u && nput < 30u, "the other port's clock is taken once the first has sent none for 300 ms");
    /* Song Position goes with the clock's port; Active Sensing is not the clock */
    nput = 0; now += 22u; rx(1u, 0xF2u); rx(0u, 0xF2u);
    CHECK(nput == 1u, "one Song Position");
    CHECK(usb_rt_port_take(1u, 0xFEu, now) && usb_rt_port_take(0u, 0xFEu, now), "Active Sensing passes on both ports");
    printf("tzr-clock-one-port: %d fail(s)\n", fails);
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
print(f"tzr_clock_one_port_test.py: {fails} fail(s)")
sys.exit(1 if fails else 0)
