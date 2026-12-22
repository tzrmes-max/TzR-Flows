#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# LOOP.Y Flow 1.0.18: GLO with and without Bluetooth (X0X_TZR_NO_BT, tzr_no_bt_ui_test.c), on the SMK-37 UI harness,
# as the MIDI package (X0X_TZR_NOSOUND=1, the AUDIO row's switch in). PNGs in the out dir.
set -eu
cd "$(dirname "$0")/../.."
OUT=${1:-build/host/tzr-no-bt-ui}
for nb in 0 1; do
    echo "== X0X_TZR_NO_BT=$nb"
    SMC_UI_TEST_FILE=tests/host/tzr_no_bt_ui_test.c SMC_UI_OUT="$OUT/nobt$nb" \
        X0X_HOST_DEFS="-DX0X_AUDIO_ROW=1 -DX0X_TZR_NOSOUND=1 -DX0X_TZR_NO_BT=$nb" sh tests/host/smc_ui_test.sh
done
