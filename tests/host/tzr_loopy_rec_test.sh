#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# LOOP.Y Flow: the Loopy screen's recording and loop length (main_fm1.c tzr_rec_track, the clock), on the real
# clip code cut out of main_fm1.c as tests/smk_clip_dark_test.sh does.
set -e
cd "$(dirname "$0")/../.."
OUT=build/host/tzr_loopy_rec
mkdir -p $OUT
SRC=${SRC:-firmware/src}
M=$SRC/app/main_fm1.c
awk '/^static volatile uint8_t clip_grid_mode;/{on=1} /^#include "app\/smk_clip_keys.h"/{on=0} on' $M > $OUT/apc_a.inc
awk '/^\/\* Loopy Undo \/ Redo/{on=0} on; /^static uint8_t knob_bank_prev;/{on=1}' $M > $OUT/apc_b.inc
awk '/^    int drum = drum_mix_page\(\);/ || /^    uint16_t c = PART_COL/{exit} /^static void smk_pads\(void\)/{on=1} on; END{print "}"}' $M > $OUT/apc_c.inc
awk '/^#define PADLED_N 16u/{on=1} on && /^#endif/{exit} on' "$SRC/lcd.c" > $OUT/padled.inc
for f in apc_a apc_b apc_c padled; do
    test -s $OUT/$f.inc || { echo "FAIL: marker for $f.inc not found"; exit 1; }
done
${CC:-cc} -std=c99 -O1 -w -I"$SRC" -I$OUT -o $OUT/tzr_loopy_rec_test tests/host/tzr_loopy_rec_test.c
$OUT/tzr_loopy_rec_test
