#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""LOOP.Y Flow 1.0.12: GLO > KEYS + SCREEN > KNOB SENS (FINE, NORMAL, FAST, MAX; FAST at power-on, not saved),
and the knob banks swapped (bank A CC 110-117, bank B CC 102-109).

tzr_knob_sens.h tzr_ksens_mult gives how many steps a detent moves a value. NORMAL must be DnBOX's own
acceleration (ui.c accel before 1.0.12), FINE one step a detent, FAST two and MAX four (two on a range under
100), with a quick spin up to 16 (32 over 150). A range of 24 or less stays one step a detent.
The test builds the helper and Loopy mode's CC knob (main_fm1.c tzr_knob_cc, cut from the source) on the host,
turns the knob slowly and quickly in each setting, and checks the firmware source: the GLO row, the setting's
variable and that the drum machine's knobs (ui.c accel) take it, but not SELECT (the tempo) or an SMC strip."""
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
hdr = (APP / "tzr_knob_sens.h").read_text()
screen = (APP / "tzr_loopy_screen.h").read_text()
mc = re.search(r"^#define TZR_KNOB_CC0\(bank\) .*$", hdr, re.M)
check(mc is not None and mc.group(0) == "#define TZR_KNOB_CC0(bank) ((bank) ? 102u : 110u)",
      "1.0.12: the knob banks swapped, bank A (power-on) CC 110-117, bank B CC 102-109 (tzr_knob_sens.h)")
check('#include "tzr_knob_sens.h"' in screen and "(int)TZR_KNOB_CC0(s->knob_bank) + (int)k" in screen,
      "the Loopy screen's CC map shows the same numbers (tzr_loopy_screen.h)")

m = re.search(r"CK_FN static void tzr_knob_cc\(uint32_t k, int32_t d\)\n\{.*?\n\}\n", main, re.S)
check(m is not None, "main_fm1.c: tzr_knob_cc found")
knob_cc = m.group(0).replace("CK_FN ", "") if m else ""

C = r'''#include <stdio.h>
#include <stdint.h>
#include "app/tzr_knob_sens.h"
#define TZR_CC_STATUS 0xBFu
#define TZR_TOAST_KNOB 0
static uint32_t fm1_ms;
static uint8_t smk_kbank;
static uint8_t tzr_knob_val[2][8];
static volatile uint8_t tzr_knob_sens = TZR_KSENS_FAST;
static uint32_t tzr_knob_t[8];
static uint8_t tzr_knob_run[8];
static unsigned sent, last_cc, last_val;
static void ck_send(uint32_t st, uint32_t cc, uint32_t v) { (void)st; sent++; last_cc = cc; last_val = v; }
static void tzr_toast_set(int a, uint8_t b, uint8_t c, uint8_t d, uint8_t e) { (void)a; (void)b; (void)c; (void)d; (void)e; }
@KNOB_CC@
/* DnBOX's own acceleration (ui.c accel before LOOP.Y Flow 1.0.12), for a panel knob */
static uint32_t dnbox_mult(uint32_t run, uint32_t dt, int range)
{
    uint32_t m;
    if (range <= 24 || run < 4u) return 1u;
    m = dt < 12u ? 8u : dt < 25u ? 5u : dt < 45u ? 3u : 1u;
    if (range < 100 && m > 3u) m = 3u;
    if (range > 150 && m > 1u) m *= 2u;
    return m;
}
/* detents to turn knob 0 from 0 to 127, one detent every gap ms */
static int sweep(uint8_t ks, uint32_t gap)
{
    int n = 0;
    tzr_knob_sens = ks;
    tzr_knob_val[0][0] = 0;
    tzr_knob_run[0] = 0;
    fm1_ms += 1000u;
    tzr_knob_t[0] = fm1_ms - 1000u;
    while (tzr_knob_val[0][0] < 127 && n < 1000) {
        fm1_ms += gap;
        tzr_knob_cc(0, 1);
        n++;
    }
    return n;
}
int main(void)
{
    static const int ranges[] = {1, 24, 25, 48, 99, 100, 127, 150, 151, 200, 255};
    static const uint32_t dts[] = {0, 5, 11, 12, 20, 24, 25, 30, 44, 45, 59, 60, 200};
    unsigned bad = 0, r, t, run, ks;
    for (r = 0; r < sizeof ranges / sizeof ranges[0]; r++)
        for (t = 0; t < sizeof dts / sizeof dts[0]; t++)
            for (run = 0; run < 12; run++) {
                if (tzr_ksens_mult(TZR_KSENS_NORMAL, run, dts[t], ranges[r]) != dnbox_mult(run, dts[t], ranges[r])) bad |= 1;
                if (tzr_ksens_mult(TZR_KSENS_FINE, run, dts[t], ranges[r]) != 1u) bad |= 2;
                for (ks = TZR_KSENS_FAST; ks <= TZR_KSENS_MAX; ks++) {
                    uint32_t got = tzr_ksens_mult(ks, run, dts[t], ranges[r]);
                    uint32_t b = ranges[r] <= 24 ? 1u : ks == TZR_KSENS_MAX && ranges[r] >= 100 ? 4u : 2u;
                    uint32_t cap = ranges[r] > 150 ? 32u : 16u;
                    if (run < 4u && got != b) bad |= 4;                       /* a slow click: b steps */
                    if (got < b || got > (ranges[r] <= 24 ? 1u : cap)) bad |= 8;
                    if (ranges[r] > 24 && got < dnbox_mult(run, dts[t], ranges[r])) bad |= 16;   /* never slower than NORMAL */
                }
            }
    printf("table %u\n", bad);
    printf("run %u %u %u\n", tzr_ksens_run(0, 30, 1), tzr_ksens_run(3, 59, 2), tzr_ksens_run(9, 60, 1));
    printf("slow %d %d %d %d\n", sweep(TZR_KSENS_FINE, 200), sweep(TZR_KSENS_NORMAL, 200), sweep(TZR_KSENS_FAST, 200),
           sweep(TZR_KSENS_MAX, 200));
    printf("quick %d %d %d %d\n", sweep(TZR_KSENS_FINE, 8), sweep(TZR_KSENS_NORMAL, 8), sweep(TZR_KSENS_FAST, 8),
           sweep(TZR_KSENS_MAX, 8));
    /* one slow detent from 64, in each setting; then two detents in one read (a quick pair) */
    for (ks = 0; ks < 4; ks++) {
        tzr_knob_sens = (uint8_t)ks; tzr_knob_val[0][3] = 64; tzr_knob_run[3] = 0; fm1_ms += 1000u;
        sent = 0; tzr_knob_cc(3, -1);
        printf("down %u %u %u %u\n", ks, last_cc, last_val, sent);
    }
    tzr_knob_sens = TZR_KSENS_FAST; smk_kbank = 1; tzr_knob_val[1][7] = 126; tzr_knob_run[7] = 0; fm1_ms += 1000u;
    sent = 0; tzr_knob_cc(7, 1);
    printf("top %u %u %u\n", last_cc, last_val, sent);
    sent = 0; fm1_ms += 300u; tzr_knob_cc(7, 1);
    printf("end %u\n", sent);
    return 0;
}
'''

out = ""
if knob_cc:
    with tempfile.TemporaryDirectory() as d:
        src = Path(d) / "t.c"
        src.write_text(C.replace("@KNOB_CC@", knob_cc))
        exe = Path(d) / "t"
        cc = subprocess.run(["cc", "-std=c11", "-Wall", "-Werror", "-Wno-unused-function", "-I", str(ROOT / "firmware/src"),
                             str(src), "-o", str(exe)], capture_output=True, text=True)
        check(cc.returncode == 0, "the knob helper and tzr_knob_cc build on the host" + ("" if cc.returncode == 0 else "\n" + cc.stderr[-2000:]))
        if cc.returncode == 0:
            out = subprocess.run([str(exe)], capture_output=True, text=True).stdout
print(out, end="")
res = {}
for line in out.splitlines():
    k, *v = line.split()
    res.setdefault(k, []).append([int(x) for x in v])

check(res.get("table") == [[0]], "tzr_ksens_mult: NORMAL is DnBOX's acceleration, FINE one step, FAST 2 and MAX 4 a slow "
      "click (2 under 100, 1 at 24 or less), never slower than NORMAL, at most 16 (32 over 150)")
check(res.get("run") == [[1, 5, 1]], "a detent within 60 ms adds to the quick run, a slower one starts it again")
check(res.get("slow") == [[127, 127, 64, 32]], "a slow turn, 0 to 127: FINE and NORMAL 127 detents, FAST 64, MAX 32")
q = res.get("quick", [[0, 0, 0, 0]])[0]
check(q[0] == 127 and q[1] < 25 and q[2] < q[1] and q[3] <= q[2] and q[3] >= 8,
      f"a quick spin (a detent every 8 ms), 0 to 127: FINE 127, NORMAL under 25, FAST fewer, MAX no more than FAST ({q})")
check(res.get("down") == [[0, 113, 63, 1], [1, 113, 62 + 1, 1], [2, 113, 62, 1], [3, 113, 60, 1]],
      "one slow detent down from 64 on bank A knob 4 (CC 113): FINE 63, NORMAL 63, FAST 62, MAX 60, one CC each")
check(res.get("top") == [[109, 127, 1]] and res.get("end") == [[0]],
      "bank B knob 8 (CC 109) stops at 127 and sends nothing more at the end")

# the firmware source
check('static const char *const KNOBSENS_N[] = {"FINE", "NORMAL", "FAST", "MAX"};' in ui
      and 'static const x0x_param_t KNOBSENS_P = {"KNOB SENS", 3, 2, KNOBSENS_N};' in ui,
      "ui.c: KNOB SENS, FINE NORMAL FAST MAX, FAST the default")
check("case R_KNOBSENS: tzr_knob_sens = (uint8_t)(v < 0 ? 0 : v > 3 ? 3 : v); break;" in ui
      and "case R_KNOBSENS: return tzr_knob_sens;" in ui and "case R_KNOBSENS: return &KNOBSENS_P;" in ui,
      "ui.c: a change is kept between FINE and MAX and not saved (no proj.set field)")
sect = ui.split("static void global_section(int g)")[1].split("\n}\n")[0]
case3 = sect.split("case 3:")[1].split("case 4:")[0]
check("list_add(PR(R_LOOPBARS,0,0,0));                 /* LOOP.Y Flow: the Loopy screen's loop length */\n"
      "        list_add(PR(R_KNOBSENS,0,0,0));" in case3 and case3.index("#if X0X_AUDIO_ROW") < case3.index("R_KNOBSENS"),
      "GLO > KEYS + SCREEN lists KNOB SENS after LOOP BARS, in the firmware (X0X_AUDIO_ROW) only")
check("R_AUDIO, R_IDLEPADS, R_LOOPBARS, R_KNOBSENS, R_PLAYNOTE };" in ui, "ui.c: R_KNOBSENS and R_PLAYNOTE are the last row kinds, so no other value moves")
check(main.count("volatile uint8_t tzr_knob_sens = TZR_KSENS_FAST;") == 1, "main_fm1.c: KNOB SENS starts at FAST (not saved)")
acc = re.search(r"static int32_t accel\(int role, int32_t s, int range\)\n\{.*?\n\}\n", ui, re.S)
acc = acc.group(0) if acc else ""
check("m = tzr_ksens_mult(role == EN_SELECT ? (uint32_t)TZR_KSENS_NORMAL : (uint32_t)TZR_KSENS, ui.enc_run[role], dt, range);" in acc,
      "ui.c accel: the drum machine's knobs take KNOB SENS, SELECT (the tempo) stays NORMAL")
check(acc.find("if (accel_smc) {") >= 0 and acc.find("if (accel_smc) {") < acc.find("tzr_ksens_mult")
      and "if (range <= 24 || accel_off)\n        return s;" in acc,
      "ui.c accel: an SMC strip, a range of 24 or less and the simulator's exact steps are as before")
check("#define TZR_KSENS tzr_knob_sens\n#else\n#define TZR_KSENS TZR_KSENS_NORMAL" in ui,
      "ui.c: the host builds (no X0X_AUDIO_ROW) keep DnBOX's knobs")

print(f"tzr-knob-sens: {fails} fail(s)")
sys.exit(1 if fails else 0)
