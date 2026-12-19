#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# LOOP.Y Flow: the Loopy screen on the host (tests/host/tzr_loopy_screen_test.c): the cell rule and PNGs.
set -eu
cd "$(dirname "$0")/../.."
OUT=${TZR_LOOPY_OUT:-build/host/tzr-loopy}
mkdir -p "$OUT"
sh host/build_host.sh --generate-only > "$OUT/generate.log" 2>&1
. tests/host/original_build.sh
U=$ORIGINAL_SOURCES
# shellcheck disable=SC2086
${CC:-cc} -O1 -g -ffp-contract=off -std=c99 -Wall -Wextra -Wno-unused-function -Wno-unused-parameter ${SAN_FLAGS:-} \
    -DX0X_HOST -Ifirmware/src -Ifirmware/src/dsp -Ibuild/gen \
    tests/host/tzr_loopy_screen_test.c $ORIGINAL_FLAGS $U -lm -o "$OUT/test"
"$OUT/test" "$OUT"
