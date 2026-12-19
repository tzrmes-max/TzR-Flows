#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""LOOP.Y Flow: with GLO > MIDI + CLOCK > AUDIO off the drum parts are DRUM MACHINE and DRUM MACHINE 2, and their
settings say so too: DRUM MIDI CH and DRUM 2 MIDI CH, the part on/off and song rows, and the pattern LEN and RATE
rows of the lists (SEQ's own page keeps LENGTH and RATE). With AUDIO on, and in the host builds (always on), the
names stay 909 and 808. The check reads ui.c pref_name."""
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ui = (ROOT / "firmware/src/app/ui.c").read_text()
fails = 0


def check(ok, msg):
    global fails
    fails += not ok
    print(("PASS " if ok else "FAIL ") + msg)


body = ui.split("static const char *pref_name(pref_t r)\n{")[1].split("\n}\n")[0]
head = body.split("static const char *const MIXN")[0]
check("if (!tzr_audio && (r.kind == R_MIDICH || r.kind == R_PARTON || r.kind == R_SPAT) &&" in head
      and '"DRUM MIDI CH" : "DRUM 2 MIDI CH"' in head and ": tzr_drum_name(r.a % NPARTS, 0);" in head,
      "AUDIO off: the drum parts' MIDI CH, part on/off and song rows say DRUM / DRUM 2 / DRUM MACHINE")
check("if (!tzr_audio && r.kind >= R_DLEN && r.kind <= R_DRATE && ui.view != V_SEQ)" in head
      and '"DRUM 2 LEN" : "DRUM LEN"' in head and '"DRUM 2 RATE" : "DRUM RATE"' in head,
      "AUDIO off: the pattern rows of the lists say DRUM LEN / RATE, SEQ's own page keeps LENGTH and RATE")
check(head.index("tzr_audio") < head.index("part_is_303"), "the MIDI-mode names come before the other rules")
check('return part == PART_909 ? (s ? "DRM" : "DRUM MACHINE") : (s ? "DR2" : "DRUM MACHINE 2");' in ui,
      "tzr_drum_name: DRUM MACHINE and DRUM MACHINE 2 (short DRM, DR2)")
check("#if X0X_AUDIO_ROW && ((defined(X0X_UAC) && !X0X_UAC) || X0X_TZR_NOSOUND)   /* (NOSOUND: no AUDIO row, always 0) */"
      "\nvolatile uint8_t tzr_audio = 0;\n#else\nvolatile uint8_t tzr_audio = 1;" in ui,
      "host builds keep AUDIO on, so their names do not change (the MIDI package, and 1.0.9's no sound, start OFF)")
print(f"tzr-midi-mode-names: {fails} fail(s)")
sys.exit(1 if fails else 0)
