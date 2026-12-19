#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# LOOP.Y Flow 1.0.8: CHORD on the lowest octave only (tests/host/tzr_chord_split_test.c, the real clip keybed code).
set -eu
cd "$(dirname "$0")/../.."
SRC=${SRC:-firmware/src}
OUT=${OUT:-build/host/tzr_chord_split}
export SRC OUT
sh tests/host/smk_clip_knob_test.sh --extract-only
${CC:-cc} '-DSMK_MODEL="SMK-37 Elite"' -std=gnu99 -O1 -Wall -Wextra -Wno-unused-function -Wno-unused-variable -Wno-unknown-attributes \
  -I"$SRC" -Ifirmware/hal -I"$OUT" -o "$OUT/tzr_chord_split_test" \
  tests/host/tzr_chord_split_test.c firmware/src/app/smk_clip_arp_share.c
"$OUT/tzr_chord_split_test"
