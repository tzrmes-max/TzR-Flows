#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# LOOP.Y Flow 1.0.9 (TZR-SND-00): GLO > MIDI + CLOCK with sound and with X0X_TZR_NOSOUND=1 (tzr_nosound_ui_test.c),
# on the SMK-37 UI harness with the AUDIO row's switch in. PNGs in the out dir.
set -eu
cd "$(dirname "$0")/../.."
OUT=${1:-build/host/tzr-nosound-ui}
for ns in 0 1; do
    echo "== X0X_TZR_NOSOUND=$ns"
    SMC_UI_TEST_FILE=tests/host/tzr_nosound_ui_test.c SMC_UI_OUT="$OUT/nosound$ns" \
        X0X_HOST_DEFS="-DX0X_AUDIO_ROW=1 -DX0X_TZR_NOSOUND=$ns" sh tests/host/smc_ui_test.sh
done
