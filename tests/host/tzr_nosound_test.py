#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""LOOP.Y Flow 1.0.9 (TZR-SND-00): X0X_TZR_NOSOUND=1, the MIDI package with no sound at all. The sequencer, its
timing and every MIDI message it sends stay the same; the drum machines, the bass synths, BREAK, the FX and the master
make no sound, and nothing calls their sound code, so the link leaves it out of the image.

1. the switch reaches every unit (tools/build.py) and each file has it;
2. app/engine.c and app/original_runtime.c, compiled with it, call no sound code (their undefined symbols), and
   without it they do (so the check can fail);
3. the host simulator, built with and without it, runs the scenarios that send notes with NOTES OUT on and a channel
   for each part: the MIDI out of every part but BREAK is the same, message for message and millisecond for
   millisecond (BREAK has no engine and sends nothing, as with X0X_TZR_NO_BREAK); the engine's output is all zeros
   with it, and not without it."""
import os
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


def text(p):
    return (ROOT / p).read_text()


# 1. the switch
check('"X0X_TZR_NOSOUND"' in text("tools/build.py"), "tools/build.py passes X0X_TZR_NOSOUND to every unit")
check("#define X0X_TZR_NOSOUND 0" in text("firmware/src/app/tzr_brand.h"), "app/tzr_brand.h: off unless the build says")
eng = text("firmware/src/app/engine.c")
check("#define X0X_TZR_NOSOUND 0" in eng and "render_sub_nosound(k);" in eng,
      "app/engine.c: the switch, and the render's control work without the sound")
check("#if X0X_TZR_NOSOUND" in text("firmware/src/app/original_runtime.c"), "app/original_runtime.c: the switch")
brk = text("firmware/src/dsp/breaks.c")
check("#if defined(X0X_TZR_NOSOUND) && X0X_TZR_NOSOUND" in brk and "#define X0X_TZR_NO_BREAK 1" in brk,
      "dsp/breaks.c: no sound means BREAK without its engine")
check("#if X0X_AUDIO_ROW && !X0X_TZR_NOSOUND" in text("firmware/src/app/ui.c"), "app/ui.c: no AUDIO row with no sound")
pj = text("firmware/src/app/project.c")
check("#if defined(X0X_TZR_NOSOUND) && X0X_TZR_NOSOUND\n    s->keysound = 1;" in pj and "#else\n    s->keysound = 0;" in pj,
      "app/project.c (1.0.10): KEY SOUND starts ALWAYS in the MIDI package (a drum key heard while playing, no REC)")

# 2. what the engine and the bass runtime call (they include build/gen's headers)
r = subprocess.run(["sh", "host/build_host.sh", "--generate-only"], cwd=ROOT, capture_output=True, text=True)
check(r.returncode == 0, "build/gen is ready")
CFLAGS = ["-O2", "-ffp-contract=off", "-std=c99", "-w", "-c", "-DBOARD_SMK37=1", "-DX0X_ORIGINAL_SYNTH=1",
          "-DX0X_WOBBLE=0", "-DX0X_DEV_WOBBLE=1", "-fno-fast-math", "-DORIGINAL_USE_SOFT_FMA", "-DMIAMI_FX_NO_HOST_FENV",
          "-Iexperiments/original_synth", "-Iexperiments/wobble", "-Ifirmware/src", "-Ifirmware/src/dsp", "-Ibuild/gen"]
SOUND_CALLS = {"drum909_init", "drum909_trigger", "drum909_set", "drum909_render_st_masked", "drum909_all_off",
               "drum808_init", "drum808_trigger", "drum808_set", "drum808_render_st_masked", "drum808_render_st_lanes",
               "drum808_all_off", "fxbus_init", "fxbus_set", "fxbus_set_bpm", "fxbus_process_st", "master_process_st",
               "master_key", "breaks_render", "original_chicago_tuning_bind", "original_chicago_fx2_compact_init"}
SYNTHS = ("original_chicago_backend_", "original_miami_backend_", "juno6_", "drone_string_")


def undefined(src, ns, tmp):
    o = Path(tmp) / f"{Path(src).stem}-{ns}.o"
    r = subprocess.run([os.environ.get("CC", "cc"), *CFLAGS, f"-DX0X_TZR_NOSOUND={ns}", src, "-o", str(o)],
                       cwd=ROOT, capture_output=True, text=True)
    if r.returncode:
        print(r.stderr[-2000:])
        return None
    out = subprocess.run(["nm", "-u", str(o)], capture_output=True, text=True).stdout.split()
    return {s for s in out if s != "U"}


with tempfile.TemporaryDirectory() as tmp:
    for ns in (0, 1):
        e = undefined("firmware/src/app/engine.c", ns, tmp)
        r = undefined("firmware/src/app/original_runtime.c", ns, tmp)
        if e is None or r is None:
            check(False, f"app/engine.c and app/original_runtime.c compile (X0X_TZR_NOSOUND={ns})")
            continue
        se = sorted(e & SOUND_CALLS)
        sr = sorted(s for s in r if s.startswith(SYNTHS))
        if ns:
            check(not se, f"no sound: the engine calls no sound code {se}")
            check(not sr, f"no sound: the bass runtime calls no synth {sr[:4]}")
        else:
            check(len(se) == len(SOUND_CALLS), f"with sound: the engine calls the {len(SOUND_CALLS)} checked")
            check(len(sr) > 20, f"with sound: the bass runtime calls the synths ({len(sr)})")

# 3. the same MIDI, no sound
SCENARIOS = ["getting_started", "groove", "guard", "jam", "perf", "perfsave", "showcase", "tour", "autosave",
             "edit_midi_rec_guard", "patterns", "plock"]
# NOTES OUT on (GLO > MIDI + CLOCK, row 2) and a channel for each part: 909 10, 808 11, BREAK 3, bass A 1, bass B 2
PREAMBLE = "wait 300\npartch 0 10\npartch 1 11\npartch 2 1\npartch 3 2\npartch 4 3\n" \
           "tap GLO\ntap SEL\nturn SELECT 2\nturn ALGO 1\ntap GLO\ntap EDIT\n"
BREAK_CH = "2"          # BREAK's channel 3, the status byte's low digit
with tempfile.TemporaryDirectory() as tmp:
    tmp = Path(tmp)
    sims = {}
    # (BREAK and the basses stay shown here, X0X_TZR_HIDE_BREAK=0 X0X_TZR_HIDE_BASS=0: the scenarios turn the same
    #  knobs to the same parts on both; the MIDI package's hidden parts are tzr_nosound_ui_test's. "hidden": the
    #  package as it is, 1.0.11: no bass and no BREAK sends a note)
    for name, defs in (("sound", ""), ("nosound", "-DX0X_TZR_NOSOUND=1 -DX0X_TZR_HIDE_BREAK=0 -DX0X_TZR_HIDE_BASS=0"),
                       ("hidden", "-DX0X_TZR_NOSOUND=1")):
        exe = tmp / f"x0x_host_{name}"
        env = dict(os.environ, X0X_HOST_OUT=str(exe), X0X_HOST_DEFS=defs)
        r = subprocess.run(["sh", "host/build_host.sh"], cwd=ROOT, env=env, capture_output=True, text=True)
        check(r.returncode == 0 and exe.exists(), f"the host simulator builds ({name})")
        if r.returncode:
            print(r.stderr[-3000:])
            sys.exit(1)
        sims[name] = exe
    same = notes = 0
    chans = {}
    hidden_notes = [0]
    for sc in SCENARIOS:
        script = tmp / f"{sc}.x0x"
        script.write_text(PREAMBLE + (ROOT / "tests/scenarios" / f"{sc}.x0x").read_text())
        logs, raw = {}, {}
        for name, exe in sims.items():
            out = tmp / name / sc
            out.mkdir(parents=True)
            env = dict(os.environ, X0X_HOST_LOAD="0", X0X_RAW=str(out / "raw.bin"))
            subprocess.run([str(exe), str(script), str(out)], cwd=ROOT, env=env, capture_output=True, text=True)
            logs[name] = (out / "midi_out.txt").read_text().splitlines()
            data = (out / "raw.bin").read_bytes()
            raw[name] = (len(data), any(data))
        other = [ln for ln in logs["sound"] if ln.split()[2][1] != BREAK_CH or ln.split()[2][0] not in "89"]
        nb = [ln for ln in logs["nosound"] if ln.split()[2][1] == BREAK_CH and ln.split()[2][0] in "89"]
        ok = other == logs["nosound"] and not nb
        same += ok
        n = sum(ln.split()[2][0] == "9" for ln in logs["nosound"])
        notes += n
        for ln in logs["nosound"]:
            st = ln.split()[2]
            if st[0] == "9":
                chans[st[1]] = chans.get(st[1], 0) + 1
        check(ok, f"{sc}: the same MIDI out but BREAK's ({len(logs['nosound'])} messages, {n} note-ons)")
        hid = [ln.split()[2] for ln in logs["hidden"] if ln.split()[2][0] == "9"]
        hidden_notes[0] += sum(st[1] in "9A" for st in hid)
        check(not [st for st in hid if st[1] in "012"],
              f"{sc}: the package as it is (1.0.11): no note of a bass or BREAK ({len(hid)} note-ons)")
        check(raw["nosound"][0] > 0 and not raw["nosound"][1] and raw["sound"][1],
              f"{sc}: no sound gives {raw['nosound'][0] // 8} silent frames (with sound: not silent)")
    print(f"note-ons by channel (0 = 1): {dict(sorted(chans.items()))}")
    check(same == len(SCENARIOS) and notes > 1000, f"{same} of {len(SCENARIOS)} scenarios the same, {notes} note-ons")
    check(all(chans.get(c, 0) > 50 for c in "019A"),
          "DRUM MACHINE (10), DRUM MACHINE 2 (11), bass A (1) and bass B (2) all send notes")
    check(hidden_notes[0] > 300, f"the package as it is: the drum machines send notes ({hidden_notes[0]} note-ons)")

print("tzr-nosound:", "FAILED" if fails else "OK")
sys.exit(1 if fails else 0)
