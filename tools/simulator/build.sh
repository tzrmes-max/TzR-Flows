#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# LOOP.Y Flow: build the simulator (site/try/): the firmware's host build with the SMK-37 board, as the MIDI-only
# firmware, compiled to WebAssembly with clang and wasm-ld, then put into one HTML page.
#   sh tools/simulator/build.sh [OUT.html]      (needs clang, wasm-ld and python3)
#   SIM_EXTRA=-DX0X_TZR_SCREEN=1 builds the screen version's simulator, for tools/simulator/screen_e2e_test.mjs
set -e
D=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$D/../.." && pwd)
OUT=$D/build
PAGE=${1:-$OUT/index.html}
cd "$ROOT"
. tests/host/original_build.sh
mkdir -p build/gen && [ -f build/gen/x0x_break_bank.h ] || sh tools/gen_builtin_break.sh >/dev/null
RES=$(clang -print-resource-dir)/include
mkdir -p "$OUT"
CF="--target=wasm32-unknown-unknown -O2 -nostdinc -isystem $RES -isystem $D/libc/include -ffp-contract=off -std=c99 -w \
 -DX0X_HOST -DBOARD_SMK37=1 -DX0X_USB_37ELITE=1 '-DSMK_MODEL=\"SMK-37 Elite\"' -DX0X_DEV_PADCAL=0 -DX0X_AUDIO_ROW=1 -DX0X_UAC=0 \
 -DX0X_SEQ_PORT=1 -DX0X_TZR_NOSOUND=1 -Ifirmware/src -Ifirmware/src/dsp -Ibuild/gen $ORIGINAL_FLAGS ${SIM_EXTRA:-}"
M=firmware/src/app/main_fm1.c
awk '/^static volatile uint8_t clip_grid_mode;/{on=1} /^#include "app\/smk_clip_keys.h"/{on=0} on' $M > $OUT/apc_a.inc
awk '/^\/\* Loopy Undo \/ Redo/{on=0} on; /^static uint8_t knob_bank_prev;/{on=1}' $M > $OUT/apc_b.inc
awk '/^    int drum = drum_mix_page\(\);/ || /^    uint16_t c = PART_COL/{exit} /^static void smk_pads\(void\)/{on=1} on; END{print "}"}' $M > $OUT/apc_c.inc
awk '/^#define PADLED_N 16u/{on=1} on && /^#endif/{exit} on' firmware/src/lcd.c > $OUT/padled.inc
awk '/^static void smk_pads\(void\)/{exit} /^\/\* Loopy Undo \/ Redo/{on=1} on' $M > $OUT/apc_t.inc
awk '/^\/\* Clip mode on or off \(a KNOB BANK hold/{exit} /clip mode keybed \(Loopy Pro\) ---/{on=1} on' $M > $OUT/ck.inc
awk '/^CK_FN static void smk_frame\(void\)/{exit} /^\/\* Clip mode on or off \(a KNOB BANK hold/{on=1} on' $M > $OUT/apc_m.inc
awk '/static uint32_t oct_prev, oct_t0;/{on=1; d=1; print "static void sim_oct_view(void)\n{"} on{ o=gsub(/\{/,"{"); c=gsub(/\}/,"}"); d+=o-c; print; if (d==0) exit }' $M > $OUT/apc_o.inc
awk '/^static uint8_t tzr_fbank_tap\(/{on=1} on{print} on && /^}/{exit}' $M > $OUT/apc_f.inc
for f in apc_a apc_b apc_c apc_t ck apc_m apc_o apc_f padled; do
    test -s $OUT/$f.inc || { echo "FAIL: marker for $f.inc not found"; exit 1; }
done
CF="$CF -I$OUT -Ifirmware/hal"
for f in $D/sim_wasm.c $ORIGINAL_SOURCES; do
    o=$OUT/$(echo $f | tr '/' '_').o
    eval clang $CF -c $f -o $o
done
clang --target=wasm32-unknown-unknown -O2 -nostdinc -isystem $RES -isystem $D/libc/include -c $D/libc/libc.c -o $OUT/libc.o
wasm-ld --no-entry --strip-all --initial-memory=67108864 --stack-first -z stack-size=1048576 -o $OUT/x0x.wasm $OUT/*.o
# the version, as this build's firmware has it (1.0.17B: the screen version has its own, app/tzr_brand.h)
printf '#include "app/tzr_brand.h"\nTZR_VERSION\n' > $OUT/version.c
eval clang $CF -E -P $OUT/version.c | tail -1 > $OUT/version.txt
python3 - "$D/page_template.html" "$OUT/x0x.wasm" "$PAGE" $OUT/version.txt <<'PY'
import base64, re, sys, pathlib
t = pathlib.Path(sys.argv[1]).read_text()
w = base64.b64encode(pathlib.Path(sys.argv[2]).read_bytes()).decode()
v = re.fullmatch(r'\s*"([^"]+)"\s*', pathlib.Path(sys.argv[4]).read_text()).group(1)
assert t.count('"__WASM__"') == 1 and t.count("__LF_VERSION__") >= 1
t = t.replace("__LF_VERSION__", v)                   # the version shown on the page: the firmware's own
pathlib.Path(sys.argv[3]).write_text(t.replace('"__WASM__"', '"' + w + '"'))
print(sys.argv[3], len(t) + len(w), "bytes")
PY
