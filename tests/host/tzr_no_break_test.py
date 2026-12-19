#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""LOOP.Y Flow 1.0.9: X0X_TZR_NO_BREAK=1 builds the BREAK part without its engine (dsp/breaks.c): TzR Flows' images
have no break loops (a separate install), so the engine had nothing to play, and the code area needs the room. The part
keeps its parameters (the same table, so projects and menus do not change), takes no loop, renders zeros and is
always silent. Builds dsp/breaks.c both ways on the host and runs the same calls on each: with no loop the full engine
is silent too, so nothing that can be heard changes. Also checks that the build passes the switch."""
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
fails = 0


def check(ok, msg):
    global fails
    fails += not ok
    print(("PASS " if ok else "FAIL ") + msg)


build = (ROOT / "tools/build.py").read_text()
check('"X0X_TZR_NO_BREAK"' in build, "tools/build.py passes X0X_TZR_NO_BREAK to every unit")
src = (ROOT / "firmware/src/dsp/breaks.c").read_text()
check("#if !X0X_TZR_NO_BREAK" in src and "#else   /* X0X_TZR_NO_BREAK */" in src,
      "dsp/breaks.c: the engine is behind the switch, the parameters are shared")

driver = r'''
#include <stdio.h>
#include <string.h>
#include "breaks.h"
static breaks_t b;
int main(int argc, char **argv)
{
    float out[256];
    int i, silent = 1;
    (void)argc;
    breaks_init(&b);
    printf("nparams %d\n", breaks_nparams());
    for (i = 0; i < breaks_nparams(); i++) {
        const x0x_param_t *p = breaks_param(i);
        printf("param %s %d %d %d\n", p->name, p->max, p->def, breaks_get(&b, i));
    }
    breaks_set(&b, BRK_LEVEL, 500);
    breaks_set(&b, BRK_PITCH, -4);
    printf("clamp %d %d\n", breaks_get(&b, BRK_LEVEL), breaks_get(&b, BRK_PITCH));
    breaks_set(&b, BRK_LEVEL, 100);
    printf("count %d %d\n", breaks_count(&b, 0), breaks_count(&b, 1));
    for (i = 0; i < 64; i++) {                      /* four bars of steps, slices held and played, no loop */
        int k;
        breaks_step(&b, i & 15, i >> 4, 5512.5f / 4.0f, 1);
        if (i == 5) breaks_slice_on(&b, 2);
        if (i == 9) breaks_live(&b, 8, 1);
        breaks_pin(&b, i & 7);
        for (k = 0; k < 6; k++) {
            memset(out, 0x7f, sizeof out);
            breaks_render(&b, out, 256);
            for (int j = 0; j < 256; j++)
                silent &= out[j] == 0.0f;
        }
    }
    breaks_stop(&b);
    printf("silent %d %d\n", silent, breaks_silent(&b));
    printf("%s done\n", argv[0]);
    return 0;
}
'''
outs = {}
with tempfile.TemporaryDirectory() as d:
    d = Path(d)
    (d / "drv.c").write_text(driver)
    for name, flag in (("full", []), ("none", ["-DX0X_TZR_NO_BREAK=1"])):
        exe = d / name
        cmd = ["cc", "-std=c99", "-O1", "-Wall", "-Wno-unused-function", "-DX0X_HOST", "-DX0X_IMA_TABLES_DEFINE", *flag,
               "-I" + str(ROOT / "firmware/src"), "-I" + str(ROOT / "firmware/src/dsp"),
               "-I" + str(ROOT / "firmware/src/app"), "-I" + str(ROOT / "build/gen"),
               str(ROOT / "firmware/src/dsp/breaks.c"), str(d / "drv.c"), "-lm", "-o", str(exe)]
        r = subprocess.run(cmd, capture_output=True, text=True)
        warn = [ln for ln in r.stderr.splitlines() if "warning" in ln]
        check(r.returncode == 0, f"dsp/breaks.c builds {'without' if flag else 'with'} the engine")
        check(not warn, f"  and without warnings ({len(warn)})")
        if r.returncode:
            print(r.stderr)
            continue
        outs[name] = subprocess.run([str(exe)], capture_output=True, text=True).stdout

if "full" in outs and "none" in outs:
    full, none = outs["full"].splitlines(), outs["none"].splitlines()
    pf = [ln for ln in full if ln.startswith(("nparams", "param", "clamp", "count"))]
    pn = [ln for ln in none if ln.startswith(("nparams", "param", "clamp", "count"))]
    check(pf == pn and len(pf) > 16, "the same parameters, defaults, limits and slice count both ways")
    check("silent 1 1" in none, "without the engine: every render is zeros, and it says it is silent")
    check(any(ln.startswith("silent 1 ") for ln in full),
          "with the engine and no loop: every render is zeros too, so nothing that can be heard changes")
    print("\n".join(pn[:4]))

print(f"tzr-no-break: {'ok' if not fails else 'FAILED'}")
sys.exit(1 if fails else 0)
