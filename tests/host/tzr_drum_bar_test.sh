#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# LOOP.Y Flow 1.0.9: the drum screen's bar and panel and the MIDI monitor, on the SMK-37 UI harness (PNGs in the out dir).
set -eu
cd "$(dirname "$0")/../.."
export SMC_UI_TEST_FILE=tests/host/tzr_drum_bar_test.c
export SMC_UI_OUT=${1:-build/host/tzr-drum-bar}
mkdir -p "$SMC_UI_OUT"
exec sh tests/host/smc_ui_test.sh
