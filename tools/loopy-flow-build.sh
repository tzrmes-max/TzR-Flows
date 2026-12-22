#!/usr/bin/env bash
# LOOP.Y Flow by TzR Flows: build the SMK-37 packages (.fwsc) from this repository.
# Run it inside Ubuntu, or Ubuntu in WSL on Windows, on an x86-64 computer:   bash tools/loopy-flow-build.sh
# It fetches the JieLi toolchain and the few JieLi SDK files the build uses (each checked by SHA-256).
# A first run takes 15-40 minutes. It makes, in out/ (and in Windows' Downloads folder under WSL):
#   LOOP.Y-Flow-<version>-SMK37-Elite-midi-only.fwsc   the SMK-37 Elite: USB MIDI only (two ports), no sound
#   LOOP.Y-Flow-<version>-SMK37-Pro-midi-only.fwsc     the same for the SMK-37 Pro
#   LOOP.Y-Flow-<version>-SMK37-Elite-SCRNCAST.fwsc    SCRNCAST, the screen version (ALPHA): the Elite firmware, and its
#                                                      screen live in a viewer page
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
VER=$(sed -n 's/^#define TZR_VERSION "\(.*\)"$/\1/p' "$ROOT/firmware/src/app/tzr_brand.h")
SDK_TAG=AC79NN_SDK_V1.2.14_2026-10-13
WORK="$HOME/tzr-flows"
OUT="$ROOT/out"
NAME="LOOP.Y-Flow-$VER-SMK37"
export JIELI_TOOLCHAIN="$HOME/.jieli/toolchain"
export AC79_SDK="$HOME/fw-AC79_AIoT_SDK"
export SDK_LOCAL="$AC79_SDK"
export BOARD=smk37 X0X_DEV_PADCAL=1 X0X_JOBS=2 CC=cc CXX=c++

step() { printf '\n\033[1;36m==== %s\033[0m\n' "$*"; }
die() { printf '\n\033[1;31mSTOPPED: %s\033[0m\n' "$*" >&2; exit 1; }
trap 'printf "\n\033[1;31mSTOPPED (line %s).\033[0m\n" "$LINENO" >&2' ERR

[ -n "$VER" ] || die "no TZR_VERSION in firmware/src/app/tzr_brand.h"
[ "$(uname -m)" = x86_64 ] || die "this computer is $(uname -m); the JieLi tools run only on x86_64"

step "1/7 Ubuntu packages (asks for your Linux password)"
sudo apt-get update
sudo apt-get install -y git curl xz-utils ca-certificates python3 python3-pil perl build-essential

step "2/7 LOOP.Y Flow $VER: checks"
mkdir -p "$WORK" "$OUT"
cd "$ROOT"
grep -q "0xB36014u" firmware/hal/fm1_flash_map.h || die "this is not the LOOP.Y Flow tree"
python3 tools/check_locked_settings.py
python3 tools/check_original_inputs.py --scope active

step "3/7 JieLi toolchain (JieLi's server)"
[ -x "$JIELI_TOOLCHAIN/pi32v2/bin/clang" ] || sh tools/get_toolchain.sh "$HOME/.jieli"
"$JIELI_TOOLCHAIN/pi32v2/bin/clang" --version | head -1

step "4/7 JieLi SDK files (gitee): only the ones the build uses, each checked by SHA-256"
GITEE=https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK
BLE_COMMIT=d179b4484759423312073f5fbb232501aa491047    # the commit ble/ctl/fetch_sdk.sh pins
sha() { sha256sum "$1" | cut -d' ' -f1; }
fetch() {   # ref path sha256: one file into $AC79_SDK/path, retried, kept only if its SHA-256 matches
    local dst="$AC79_SDK/$2" try
    if [ -f "$dst" ] && [ "$(sha "$dst")" = "$3" ]; then echo "ok     $2"; return 0; fi
    mkdir -p "$(dirname "$dst")"
    for try in 1 2 3 4 5; do
        if curl -fsSL --retry 3 --retry-delay 3 --retry-all-errors --connect-timeout 30 --max-time 900 \
                "$GITEE/raw/$1/$2" -o "$dst.tmp" && [ "$(sha "$dst.tmp")" = "$3" ]; then
            mv "$dst.tmp" "$dst"; echo "fetch  $2"; return 0
        fi
        echo "retry  $2 ($try)"; sleep 5
    done
    rm -f "$dst.tmp"; return 1
}
build_files_ok=1
while read -r h p; do
    fetch "$SDK_TAG" "cpu/wl82/tools/$p" "$h" || build_files_ok=0
done <<'LIST'
64ccc63e4df3238046fadb200f1b134311d8fe6ec6e3ccb8c8b81379231b867e uboot.boot
276579954f076886a6a7694f65dc71c034a63a2c204b76749065c0ac7b010d1b cfg_tool.bin
179ac9f4501d2cf8c3bdbc06fcda1e46228b7ace7e339342c767bb6568de57d8 cfg/eq_cfg_hw.bin
LIST
if [ "$build_files_ok" = 0 ]; then                    # the slow way: the whole SDK, over HTTP/1.1, three tries
    for try in 1 2 3; do
        rm -rf "$WORK/sdk-clone"
        if git -c http.version=HTTP/1.1 -c http.lowSpeedLimit=1000 -c http.lowSpeedTime=120 \
                clone --depth 1 --branch "$SDK_TAG" "$GITEE.git" "$WORK/sdk-clone"; then
            mkdir -p "$AC79_SDK/cpu/wl82/tools/cfg"
            for f in uboot.boot cfg_tool.bin cfg/eq_cfg_hw.bin; do
                cp "$WORK/sdk-clone/cpu/wl82/tools/$f" "$AC79_SDK/cpu/wl82/tools/$f"
            done
            break
        fi
        echo "clone failed ($try), again in 10 s"; sleep 10
    done
fi
[ -f "$AC79_SDK/cpu/wl82/tools/uboot.boot" ] || die "could not get the JieLi SDK files from gitee (try again later)"
while read -r h p; do                                 # the Bluetooth controller's files, so its build finds them here
    fetch "$BLE_COMMIT" "$p" "$h" || echo "(ble/ctl/fetch_sdk.sh will try $p again)"
done <<'LIST'
9ef4262444b49171c4a5eab906e3939b1d4943350ac4993c18d8474d01d773de cpu/wl82/liba/btctrler.a
ec50bb31af02ee3e2db9d87726c1b18b317f2acd72f233c9ce7b79a89ea324b2 cpu/wl82/liba/wl_rf_common.a
373251c39f8de0851204b623601b348254023e98b3d0b062ecab743b0c3aa35e cpu/wl82/liba/crypto_toolbox_Osize.a
bd3dd110197ae0084826538bfb5e432a6fadb3a001acadfdbd5f3a409fb5da2c cpu/wl82/liba/lib_ccm_aes.a
1170ac6819b2574bb78c89ab88c2f62074f0be227714f926e4d7c035ac1566a4 include_lib/newlib/pi32v2-lib/libc.a
141997ab6977c0c4abfb857bc32a897eb345f8d593e27e74c33bdebcf3fd5009 include_lib/newlib/pi32v2-lib/libcompiler_rt.a
697c798b6a9c992c75ee3959aa58d121d4eb3015474250ad8f9156a9a22fe6bb apps/common/net/wifi_conf.c
c71d239df91726fc519c6eb72d318ec65820627232b2f796219e87dcf35d0ab4 LICENSE
LIST

step "5/7 Firmware, twice: Elite MIDI only, Pro MIDI only (no USB-audio variant for now)"
BUILT=()
DONE=()
# The MIDI package with no sound (X0X_TZR_NOSOUND=1, app/engine.c): no sound engine in the image (BREAK's included).
# $VER fits the app's code area or not: then without the MIDI MONITOR page, then also without the new drum bar
# and panel, then also without the MIDI lines (app/tzr_brand.h). A level whose saving (the host's estimate, bytes)
# is smaller than what is too much is skipped; if the next one is still too big, the one after it is tried.
TZR_LEVELS=("" "X0X_TZR_MON=0" "X0X_TZR_MON=0 X0X_TZR_DRUMUI=0" "X0X_TZR_MON=0 X0X_TZR_DRUMUI=0 X0X_TZR_MIDILINE=0")
TZR_TEXT=("all of $VER" "$VER without the MIDI MONITOR page"
          "$VER without the MIDI MONITOR page and the new drum bar and panel"
          "$VER without the MIDI MONITOR page, the new drum bar and panel and the MIDI lines")
TZR_SAVE=(0 645 1550 2510)
LVL=0
build_one() {   # variant model uac builddir package [switches]: a variant that does not build is skipped, the others go on
    local log="$OUT/build-$1.log" ex next
    printf '\n-- %s (MODEL=%s X0X_UAC=%s)\n' "$1" "$2" "$3"
    while :; do
        rm -rf "build/$4" "$OUT/app-$1.fwsc" "$OUT/$NAME-$1.fwsc"   # each try compiles from scratch
        printf '   %s\n' "${TZR_TEXT[$LVL]}"
        if env X0X_TZR_NOSOUND=1 ${6:-} ${TZR_LEVELS[$LVL]} MODEL="$2" X0X_UAC="$3" bash build.sh --board smk37 2>&1 | tee "$log" &&
           cp "build/$5" "$OUT/app-$1.fwsc" &&
           python3 tools/check_native_build_output.py package "$OUT/app-$1.fwsc" --model "$2"; then
            BUILT+=("$1:$2")
            DONE+=("$1: ${TZR_TEXT[$LVL]}. $(grep -o 'app code area [0-9]* B, [0-9]* B free' "$log" | tail -1 || true)")
            return 0
        fi
        ex=$(sed -n 's/.*image \([0-9]*\) B exceeds the app code area (\([0-9]*\) B).*/\1 \2/p' "$log" | tail -1 |
             awk '{print $1 - $2}')
        if [ -n "$ex" ] && [ "$LVL" -lt 3 ]; then
            next=$((LVL + 1))
            while [ "$next" -lt 3 ] && [ "${TZR_SAVE[$next]}" -lt "$ex" ]; do next=$((next + 1)); done
            LVL=$next
            printf '\033[1;33m%s B too big for the code area: again, as %s\033[0m\n' "$ex" "${TZR_TEXT[$LVL]}"
            continue
        fi
        printf '\033[1;33mSKIPPED %s: it did not build (the lines above say why). The others go on.\033[0m\n' "$1"
        return 0
    done
}
build_one Elite-midi-only elite 0 smk37-elite x0x-smk37-elite.fwsc
build_one Pro-midi-only pro 0 smk37 x0x-smk37.fwsc
# SCRNCAST, the screen version (ALPHA: experimental, for testing only): the Elite one with its screen to the viewer page
build_one Elite-SCRNCAST elite 0 smk37-elite x0x-smk37-elite.fwsc X0X_TZR_SCREEN=1
[ -f "$OUT/app-Elite-midi-only.fwsc" ] || die "the Elite MIDI-only firmware did not build"

step "6/7 Bluetooth controller (JieLi's files, each checked by SHA-256)"
CTL_NATIVE=1 CTL_NO_CACHE=1 bash ble/ctl/build_ctl.sh
python3 tools/check_native_build_output.py controller ble/ctl/out/ctl.img
for v in "${BUILT[@]}"; do
    python3 tools/add_ctl.py "$OUT/app-${v%%:*}.fwsc" ble/ctl/out/ctl.img -o "$OUT/$NAME-${v%%:*}.fwsc"
    python3 tools/check_native_build_output.py package "$OUT/$NAME-${v%%:*}.fwsc" --model "${v##*:}"
done

step "7/7 Into Windows' Downloads folder"
WIN_HOME=$(cd /mnt/c 2>/dev/null && cmd.exe /c 'echo %USERPROFILE%' 2>/dev/null | tr -d '\r') || WIN_HOME=
DL=""
[ -n "$WIN_HOME" ] && DL="$(wslpath "$WIN_HOME" 2>/dev/null)/Downloads"
if [ -n "$DL" ] && [ -d "$DL" ]; then
    cp "$OUT/$NAME"-*.fwsc "$DL"/
    printf 'Copied to %s\\Downloads\n' "$WIN_HOME"
else
    printf 'Not copied. The files are in %s (Explorer: \\\\wsl$ > your Ubuntu > home)\n' "$OUT"
fi
ls -l "$OUT/$NAME"-*.fwsc
sha256sum "$OUT/$NAME"-*.fwsc
printf '\n%s\n' "${DONE[@]}"
printf '\n\033[1;32mDONE. Install a package with the web installer ("a file from this computer").\033[0m\n'
