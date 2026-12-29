#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# X0X host tests: the maths, the sequencer + TB-3PO (against schwung-tb3po), each engine
# against its reference implementation, and the whole firmware app in the simulator
# (tests/scenarios/*.x0x: UI, patterns, persistence, MIDI clock), with screenshots and
# audio in build/scenarios/. Needs the reference sources (see tests/host/run_*.sh).
#   tests/run_tests.sh
#   tests/run_tests.sh <name>...           only the named tests (the names of the result lines). Also X0X_TESTS="<name> ...".
#   X0X_TEST_JOBS=1 tests/run_tests.sh    serial: one test at a time, in order.
#   The default is X0X_TEST_JOBS=8: host-only tests run 8 at a time. See test_class below.
#     Install, update, package, BLE and mocked-device tests always run serially, one at a time, after
#     the parallel tests end. Each parallel test gets its own HOME and TMPDIR (build/host/iso/<test>/).
#     The scenarios run serially after them. The result lines come in the serial order, after all tests end.
#   X0X_TEST_TIME_SCALE=1 tests/run_tests.sh    the real waits of the updater in install-slots-web.
#     The default is X0X_TEST_TIME_SCALE=20 (dev and branch runs): in web/test_install_slots.mjs, waits of
#     1000 ms or more take 1/20 of the time. The pre-install gate (tools/gate.sh) always uses 1.
#     build/host/.results/*.time gives the time of each test.
#   The tests in needs_gen (drum-pan, stereo, rec-live, rec-live-smk) include the headers in build/gen.
#     host-build writes them. When X0X_TESTS selects those alone (no host-build), each compile self-gens:
#     drum-pan/stereo fill x0x_drum_tables.h (project-save-preflight style; no Pillow); rec-live* use
#     build_host.sh --generate-only (song-actions style; Pillow-gated).
#     In parallel mode, such a test starts only after build/host/iso/.gen-done, and it does not hold a job slot
#     while it waits. In serial mode, host-build runs before them. .gen-done is published only after generation
#     succeeds. A generation failure fails the suite and does not publish .gen-done: a waiter stops on
#     build/host/iso/.gen-fail, records FAIL, takes no job slot, and does not use a stale header.
#     When host-build itself ran, it still publishes .gen-done after the test (also on FAIL) so waiters report.
#     gen-nonfont-tables mutates shared build/gen: class G so it cannot race stereo/drum-pan/project-* /
#     wave-motion-migrate / project-save-preflight / smp-begin-cancel compiles.
#   A missing optional input prints "  not-run <name> (<reason>)". It does not write a .fail file and does not set FAIL.
#     Pillow: python3 cannot import PIL. ASan runtime: ${CC:-cc} -fsanitize=address,undefined does not link.
#     Parallel tests use a private HOME. Python's user site follows HOME, so the Pillow check and those tests
#     keep the invoker's user base (PYTHONUSERBASE if set, otherwise this python3's site.getuserbase()).
#     A pip --user Pillow stays visible. The default is not hard-coded: macOS uses ~/Library/Python, not ~/.local.
#     Reference trees: 9W9, 8W8, or schwung-303 is absent. breaks and drum909-adpcm stay in-tree and still run.
#     The sequencer still runs when TB-3PO is absent (it prints its own skip sentence). The SMK package block stays a skip note.
#   If this run admits host-build as not-run because Pillow is absent, drum samples and the break bank are still
#     generated (they do not need Pillow). A parallel run writes .gen-done only when that generation succeeds.
#     The host-build line stays not-run. A failed gen_nonfont is a separate failure and does not publish .gen-done.
#   The install-path tests (class S and W, but not rec-live: installers, mocked devices, packages, update loaders, BLE)
#     take a shared lock on the gate lock (flock -s on X0X_GATE_LOCK, default /workspace/x0x37-refs/gate.lock) while
#     they run. Thus they wait while a gate holds its exclusive lock, and a gate waits for them. Dev runs can share.
#     All other tests take no lock. The lock stays in the flock process (flock -o), so a test never holds it.
#     The gate sets X0X_GATE_HOLDS_LOCK=1 (it holds the exclusive lock), and then the tests take no lock.
# Reference sources (read-only): NINEW9_DIR, EIGHTW8_DIR, SCHWUNG303, TB3PO_REF (see tests/host/run_*.sh).
set -u
unset GIT_DIR GIT_WORK_TREE GIT_INDEX_FILE GIT_OBJECT_DIRECTORY GIT_ALTERNATE_OBJECT_DIRECTORIES GIT_COMMON_DIR GIT_PREFIX GIT_QUARANTINE_PATH GIT_NAMESPACE   # a hook sets these; a scratch repository must not use the repository of the hook
[ $# -gt 0 ] && X0X_TESTS="$*"
X0X_TESTS="${X0X_TESTS:-}"
cd "$(dirname "$0")/.."
# Opt-in strict setup gate for zero-skip qualification; ordinary and scoped runs stay unchanged.
if [ "${X0X_STRICT_PREFLIGHT:-0}" = 1 ]; then
    if [ -n "$X0X_TESTS" ]; then
        # The runner already treats X0X_TESTS as a whitespace-delimited list of names.
        python3 -B tests/host/preflight_full_suite.py --tests $X0X_TESTS || exit 1
    else
        python3 -B tests/host/preflight_full_suite.py || exit 1
    fi
fi
CC="${CC:-cc}"
FAIL=0
GEN_FAILED=0        # 1 after gen_nonfont actually ran and failed (host-build was not-run). Not a Pillow skip.
# Captured before any test replaces HOME. See the Pillow note above.
if [ -n "${PYTHONUSERBASE:-}" ]; then
    X0X_PYTHONUSERBASE=$PYTHONUSERBASE
else
    X0X_PYTHONUSERBASE=$(python3 -c 'import site; print(site.getuserbase())')
fi
export X0X_PYTHONUSERBASE
PIL_SKIP=0          # tests_body sets 1 when python3 cannot import PIL
ASAN_SKIP=0         # tests_body sets 1 when the ASan runtime does not link
ASAN_CHECKED=0
OUT=build/host
mkdir -p "$OUT"
JOBS="${X0X_TEST_JOBS:-8}"
export X0X_TEST_TIME_SCALE="${X0X_TEST_TIME_SCALE:-20}"
export X0X_HOST_LOAD="${X0X_HOST_LOAD:-0}"   # x0x_host: the overload guard sees 0% until a "load N" line, not the time of a busy host
export X0X_TEST_RUN=1   # tools/status.sh (check 30): a test run never writes the live orchestrator folder
case "$JOBS" in ''|*[!0-9]*) JOBS=1 ;; esac
PHASE=0                 # parallel mode: W = class W, 1 = class P and G (parallel), 2 = class S (serial), 3 = class C (serial)
T_SEQ=0
RES="$OUT/.results"
# The class of a test. S: serial and alone (install, update, package, BLE, mocked device).
# W: install-slots-web (a long node test with a temp folder and a mocked keyboard, no port): it starts with
# phase 1 and runs beside the class P and G tests only. It ends before phase 2 starts.
# G: host-only, shares build/gen (one at a time). C: scenario (needs host-build; serial, because the
# simulator's CPU guard uses the host time, so a busy host changes the result). P: host-only, parallel.
test_class() {
    case "$1" in
    drum909-tanh-pair) TEST_CLASS=G ;;
    install-slots-web) TEST_CLASS=W ;;
    installer|installer-f02-bind|installer-f02-bind-web|installer-targets|installer-slots|slot-build-safe|installer-restore-status|slot-backup|slot-backup-durable|slot-archive-zone|slot-verify-order|slot-read-reply|slot-ack-integrity|slot-echo-7bit|ctl-publish-atomic|upload-tools|\
    breaks-page|projects-page|ble-acl-start-flags|ble-hci-completed|ble-acl-zero-credit|ble-zero-conn|ble-link-epoch-reset|smc-reconnect-epoch|smc-boot-saved-roles|smc-ble-payload|ble-central-first-notification|ble-dual-peer|ble-one-peer-command|ble-one-peer-contract|ble-command-credit|ble-controller-heap|ble-ctl-fail-return|ble-disconnect-status|ble-sysex-bounds|ble|ble-package|smk-package|smk-ota-entry*|smk-update-loader|smk-build-package*|\
    smk-clip-ble-clear|smk-clip-ble-notify|installer-ctl|ctl-read-framing|installer-backup-snapshot) TEST_CLASS=S ;;
    composed-features|composed-panic-cutover|panic-clear|panic-order|panic-mutants|live-key-epoch|midi-epoch-step|roadmap-evidence-check|composed-ui-identity|drone-slot|juno-slot-integration|held-chord-integration|poly-chord-integration|project-rates-companion|composed-smc-panic) TEST_CLASS=G ;;
    rec-live-smk) TEST_CLASS=S ;;   # these read build/gen from host-build (phase 1)
    save-note-quiet|original-release-integration|original-release-ui|freeplay-rate-pads|freeplay-live-keys|synth-bus-mute|storage-warning|freeplay-latency|pads-in-settings|boot-screen|ui-theme) TEST_CLASS=G ;;
    rec-held-duration|rec-endpoint-lifecycle|rec-endpoint-storage|rec-nonforward-guard|pattern-preset-notelock) TEST_CLASS=G ;;
    dsp-host-linkage|drum-pan|stereo|drum909-adpcm|drum909|copy-semantics|song-actions|ui-feedback|home-overview|part-order|tzr-drum-bar|sound-matrix|sound-layout|chicago-presentation|chicago-readout|matrix-knob-caption|preset-navigation-noop|ui-303-entry|host-build|gen-nonfont-tables|project-protocol|project-runtime|project-stage|project-save-preflight|smp-begin-cancel|smc-fx-caption|smc-fx-page-port|smc-fx-two-page-strip|smc-fx-echo-page|smc-fx-peer-view|smc-fx-preset-preserve|smc-reachability|smc-ui|smc-ui-popup|ui-shared-glyph|ui-glyph-polish|ui-chicago-env-motion|ui-drum-mix-material|smc-mixer-page|smc-ui-bounds|smc-ui-negative|smc-drum-mutes|smc-drum-rs|smc-performance-abort|smc-record-feedback|smc-lock|smc-lock-beat|smc-multi-peer|smc-multi-peer-negative|smc-select-mode|smc-pause-loss|smk-wheel-mode|perf-wheel-motion|miami-mw-wobble|smc-pickup-acceptance) TEST_CLASS=G ;;
    adaptive-break-controls|adaptive-break-storage|audio-stress) TEST_CLASS=G ;;
    dsp-host-linkage|drum-pan|stereo|drum909-adpcm|drum909|copy-semantics|song-actions|ui-feedback|home-overview|part-order|tzr-drum-bar|sound-matrix|sound-layout|chicago-presentation|chicago-readout|matrix-knob-caption|preset-navigation-noop|ui-303-entry|host-build|gen-nonfont-tables|project-protocol|project-runtime|project-stage|project-save-preflight|smp-begin-cancel|smc-fx-caption|smc-fx-page-port|smc-fx-two-page-strip|smc-fx-echo-page|smc-fx-peer-view|smc-fx-preset-preserve|smc-reachability|smc-ui|smc-ui-popup|smc-remainder|smc-popup-engine|smc-audit-core|smc-audit-contract|ui-shared-glyph|ui-glyph-polish|ui-chicago-env-motion|ui-drum-mix-material|smc-mixer-page|smc-ui-bounds|smc-ui-negative|smc-drum-mutes|smc-drum-rs|smc-performance-abort|smc-record-feedback|smc-lock|smc-lock-beat|smc-multi-peer|smc-multi-peer-negative|smc-select-mode|smc-pause-loss|smk-wheel-mode|perf-wheel-motion|miami-mw-wobble|smc-pickup-acceptance) TEST_CLASS=G ;;
    adaptive-break-controls|adaptive-break-storage) TEST_CLASS=G ;;
    synth-param-jump|param-write-sources) TEST_CLASS=G ;;
    chicago-adsr-graph|ui-settings-sections|tzr-nosound|tzr-nosound-ui) TEST_CLASS=G ;;
    bass-presets-map|bass-presets-export|bass-presets-live|bass-legacy-display|bass-tagged-storage|bass-303-adapt) TEST_CLASS=G ;;
    scenario-*|perf-scratch) TEST_CLASS=C ;;   # perf-scratch compares with scenario perfsave: it runs after the scenarios
    *) TEST_CLASS=P ;;
    esac
}
# Prepare fixtures only after selection and phase admission. Failure is a test failure.
prepare_test() {
    case "$1" in
    scenario-*) mkdir -p "build/scenarios/${1#scenario-}" ;;
    perf-scratch)
        printf 'static unsigned short host_scratch[2048] __attribute__((aligned(4), unused));\n#define LZ_SCRATCH host_scratch\n#define PERF_SCRATCH host_scratch\n' > $OUT/scratch_defs.h ;;
    esac
}
run_test() { prepare_test "$1" && lk "$@"; }
run_one() {             # key name command...: the result goes to $RES/key (and $RES/key.fail)
    k="$1"; n="$2"; shift 2
    t0=$(date +%s)
    if run_test "$n" "$@" > "$OUT/$n.log" 2>&1; then
        echo "  ok   $n" > "$RES/$k"
    else
        { echo "  FAIL $n (see $OUT/$n.log)"; tail -15 "$OUT/$n.log" | sed 's/^/       /'; } > "$RES/$k"
        : > "$RES/$k.fail"
    fi
    echo "$(( $(date +%s) - t0 )) s $n" > "$RES/$k.time"
}
GLOCK="${X0X_GATE_LOCK:-/workspace/x0x37-refs/gate.lock}"
install_path() { test_class "$1"; case "$TEST_CLASS" in W) return 0 ;; S) case "$1" in rec-live-smk) return 1 ;; *) return 0 ;; esac ;; *) return 1 ;; esac; }
lk() {                  # name command...: start the command. An install-path test holds the shared gate lock while it runs
    n_="$1"; shift
    if install_path "$n_" && [ "${X0X_GATE_HOLDS_LOCK:-0}" != 1 ] && [ -w "$GLOCK" ] && command -v flock >/dev/null 2>&1; then
        flock -s -n "$GLOCK" true || echo "  $n_ waits for the gate lock (a gate holds it): $GLOCK" >&2
        flock -s -o "$GLOCK" "$@"
    else
        "$@"
    fi
}
needs_gen() {           # name: the test includes the headers in build/gen (host-build writes them)
    case "$1" in drum909-tanh-pair|save-note-quiet) return 0 ;; esac
    case "$1" in dsp-host-linkage|bass-presets-map|bass-presets-export|bass-presets-live|bass-legacy-display|rec-held-duration|rec-endpoint-lifecycle|rec-endpoint-storage|rec-nonforward-guard|drum-pan|stereo|rec-live|rec-live-smk|copy-semantics|song-actions|ui-feedback|ui-303-entry|project-protocol|project-runtime|project-stage|project-save-preflight|smp-begin-cancel) return 0 ;; *) return 1 ;; esac
}
gen_wait() {            # name: 0 if the test must wait for host-build (host-build runs in this run and did not end)
    needs_gen "$1" || return 1
    [ -e "$OUT/iso/.gen-done" ] && return 1
    [ -z "$X0X_TESTS" ] && return 0
    case " $X0X_TESTS " in *" host-build "*) return 0 ;; *) return 1 ;; esac
}
gen_lock() { until mkdir "$OUT/iso/.lock-gen" 2>/dev/null; do sleep 0.1; done; }
gen_unlock() { rmdir "$OUT/iso/.lock-gen"; }
asan_links() {      # 0 if ${CC} can link the sanitizers the BLE host tests use
    d=$(mktemp -d "${TMPDIR:-/tmp}/x0x-asan.XXXXXX") || return 1
    printf 'int main(void){return 0;}\n' > "$d/t.c" || { rm -rf "$d"; return 1; }
    "$CC" -fsanitize=address,undefined -o "$d/t" "$d/t.c" >/dev/null 2>&1
    rc=$?
    rm -rf "$d"
    return $rc
}
gen_nonfont() {     # drum samples and the break bank, the part of host-build that does not import PIL
    mkdir -p build/gen build/host || return 1
    # Same gate as host/build_host.sh: samples alone can linger while tables vanish;
    # custom X0X_BREAK_BANK skips gen_builtin_break.sh, so tables must be filled here.
    if [ ! -f build/gen/x0x_drum_samples.h ] || [ ! -f build/gen/x0x_drum_tables.h ]; then
        python3 tools/gen_drum_samples.py build/gen/x0x_drum_samples.h >/dev/null || return 1
    fi
    if [ -n "${X0X_BREAK_BANK:-}" ]; then
        python3 tools/gen_break_bank.py "$X0X_BREAK_BANK" build/gen/x0x_break_bank.h >/dev/null || return 1
    else
        sh tools/gen_builtin_break.sh build/gen >/dev/null || return 1
    fi
}
# name: print the missing reference file and return 0. Return 1 when the file is there, or the test is not optional.
optional_ref() {
    case "$1" in
    drum909) f="${NINEW9_DIR:-../schwung-9W9}/src/dsp/er99_engine.c" ;;
    drum808) f="${EIGHTW8_DIR:-../schwung-8W8}/src/dsp/sc808_engine.cpp" ;;
    bass303) f="${SCHWUNG303:-../schwung-303}/src/dsp/open303/rosic_Open303.cpp" ;;
    *) return 1 ;;
    esac
    [ -f "$f" ] && return 1
    printf '%s\n' "$f"
}
mark_gen_fail() {   # gen_nonfont ran and failed. Separate from the not-run line. Does not publish .gen-done.
    GEN_FAILED=1
    FAIL=1
    mkdir -p "$OUT/iso"
    rm -f "$OUT/iso/.gen-done"
    : > "$OUT/iso/.gen-fail"   # needs_gen waiters stop on this, not on a stale header
    if [ "$JOBS" -le 1 ]; then
        echo "  FAIL gen-nonfont"
        return
    fi
    echo "  FAIL gen-nonfont" > "$RES/$(printf '%04d' "$T_SEQ")-gen"
    : > "$RES/$(printf '%04d' "$T_SEQ")-gen.fail"
}
not_run() {         # name reason: same T_SEQ and phase admission as run, but do not execute the test
    name=$1; reason=$2
    T_SEQ=$((T_SEQ + 1))
    if [ -n "$X0X_TESTS" ]; then case " $X0X_TESTS " in *" $name "*) ;; *) return ;; esac; fi
    if [ "$JOBS" -le 1 ]; then
        echo "  not-run $name ($reason)"
        if [ "$name" = host-build ] && [ "$reason" = Pillow ]; then
            if ! gen_nonfont; then mark_gen_fail; fi
        fi
        return
    fi
    test_class "$name"
    cls=$TEST_CLASS
    case "$PHASE$cls" in WW|1P|1G|2S|3C) ;; *) return ;; esac
    echo "  not-run $name ($reason)" > "$RES/$(printf '%04d' "$T_SEQ")"
    if [ "$name" = host-build ] && [ "$reason" = Pillow ]; then
        if gen_nonfont; then
            mkdir -p "$OUT/iso"
            : > "$OUT/iso/.gen-done"   # generation succeeded: needs_gen may start
        else
            mark_gen_fail
        fi
    fi
}
run() {
    name="$1"; shift
    T_SEQ=$((T_SEQ + 1))
    if [ -n "$X0X_TESTS" ]; then case " $X0X_TESTS " in *" $name "*) ;; *) return ;; esac; fi
    if [ "$GEN_FAILED" = 1 ] && needs_gen "$name"; then
        # Do not compile stale build/gen headers, and do not take a job slot.
        if [ "$JOBS" -le 1 ]; then
            echo "  FAIL $name (gen-nonfont failed)"
            FAIL=1
            return
        fi
        test_class "$name"
        cls=$TEST_CLASS
        case "$PHASE$cls" in WW|1P|1G|2S|3C) ;; *) return ;; esac
        key=$(printf '%04d' "$T_SEQ")
        echo "  FAIL $name (gen-nonfont failed)" > "$RES/$key"
        : > "$RES/$key.fail"
        echo "0 s $name" > "$RES/$key.time"
        return
    fi
    if [ "$JOBS" -le 1 ]; then
        if run_test "$name" "$@" > "$OUT/$name.log" 2>&1; then
            echo "  ok   $name"
        else
            echo "  FAIL $name (see $OUT/$name.log)"
            tail -15 "$OUT/$name.log" | sed 's/^/       /'
            FAIL=1
        fi
        return
    fi
    test_class "$name"
    cls=$TEST_CLASS
    case "$PHASE$cls" in WW|1P|1G|2S|3C) ;; *) return ;; esac
    key=$(printf '%04d' "$T_SEQ")
    if [ "$cls" = S ] || [ "$cls" = C ]; then
        run_one "$key" "$name" "$@"
        return
    fi
    gw=0; gen_wait "$name" && gw=1
    [ "$cls" = W ] || [ $gw = 1 ] || read -r _ <&3       # wait for a free job slot (class W does not use one)
    (                                       # xtrace goes to the file on the next line so sh -x lines do not tear
        export HOME="$PWD/$OUT/iso/$name/home" TMPDIR="$PWD/$OUT/iso/$name/tmp"
        export PYTHONUSERBASE="$X0X_PYTHONUSERBASE"   # pip --user Pillow must survive the private HOME
        mkdir -p "$HOME" "$TMPDIR"
        if [ $gw = 1 ]; then      # wait for generation without a job slot, then take a slot
            until [ -e "$OUT/iso/.gen-done" ] || [ -e "$OUT/iso/.gen-fail" ]; do sleep 0.1; done
            if [ -e "$OUT/iso/.gen-fail" ]; then
                echo "  FAIL $name (gen-nonfont failed)" > "$RES/$key"
                : > "$RES/$key.fail"
                echo "0 s $name" > "$RES/$key.time"
                exit 0            # no job-slot read: the pool must not deadlock on a failed generation
            fi
            [ "$cls" = W ] || read -r _ <&3
        fi
        [ "$cls" = G ] && gen_lock
        run_one "$key" "$name" "$@"
        [ "$cls" = G ] && gen_unlock
        [ "$name" = host-build ] && : > "$OUT/iso/.gen-done"   # also after a FAIL: the waiting tests then start and report
        [ "$cls" = W ] || echo >&3
    ) 2>>"$OUT/$name.xtrace" &
}
note() {                # a skip line, in the serial order
    T_SEQ=$((T_SEQ + 1))
    if [ "$JOBS" -le 1 ]; then echo "$1"
    elif [ "$PHASE" = 2 ]; then echo "$1" > "$RES/$(printf '%04d' "$T_SEQ")"
    fi
}
tests_body() {
PIL_SKIP=0
PYTHONUSERBASE="$X0X_PYTHONUSERBASE" python3 -c 'import PIL' >/dev/null 2>&1 || PIL_SKIP=1
if [ "$ASAN_CHECKED" != 1 ]; then
    ASAN_CHECKED=1
    ASAN_SKIP=0
    asan_links || ASAN_SKIP=1
fi
W="-O2 -ffp-contract=off -Wall -Wextra -Wdouble-promotion -Werror"
# Composed 0.0.25 regressions exercise the production UI, engine, storage and MIDI paths.
run composed-features sh tests/host/composed_features_test.sh
run juno6-runtime sh tests/host/juno6_runtime_test.sh "$OUT/juno6-runtime"
run juno6-slot sh -c "$CC -std=c99 -O2 -Iexperiments/original_synth tests/host/juno6_slot_test.c firmware/src/app/original_sound.c experiments/original_synth/miami_program.c experiments/original_synth/chicago_program.c experiments/original_synth/fused_reference.c -lm -o $OUT/juno6_slot && $OUT/juno6_slot"
run drone-string sh -c "$CC -std=c99 -O2 tests/host/drone_string_test.c -lm -o $OUT/drone_string && $OUT/drone_string"
run juno6-dsp sh -c "$CC -std=c99 -O2 -Wall -Wextra -Werror -Ifirmware/src/dsp -o $OUT/juno6_test tests/host/juno6_test.c firmware/src/dsp/juno6.c -lm && $OUT/juno6_test"
run usb-retry sh tests/host/run_usb_retry.sh
run drum909-tanh-pair sh tests/host/run_drum909_tanh_pair.sh
run composed-smc-panic env SMC_UI_TEST_FILE=tests/host/composed_smc_panic_test.c SMC_UI_OUT=build/host/composed-smc-panic sh tests/host/smc_ui_test.sh
run composed-panic-cutover sh tests/host/panic_cutover_integration_test.sh
run panic-clear sh tests/host/panic_clear_test.sh
run composed-ui-identity env SMC_UI_TEST_FILE=tests/host/composed_ui_identity_test.c SMC_UI_OUT=build/host/composed-ui sh tests/host/smc_ui_test.sh
run drone-slot env SMC_UI_TEST_FILE=tests/host/drone_slot_test.c SMC_UI_OUT=build/host/drone-slot sh tests/host/smc_ui_test.sh
run juno-slot-integration env SMC_UI_TEST_FILE=tests/host/juno_slot_integration_test.c SMC_UI_OUT=build/host/juno-slot sh tests/host/smc_ui_test.sh
run poly-chord-integration sh tests/host/poly_chord_integration_test.sh
run project-rates-companion sh tests/host/project_rates_companion_test.sh
run composed-midi-epoch python3 tests/host/m1_midi_epoch_test.py build/host/composed-midi-epoch --baseline-usb tests/host/reference/usb_before_midi_epoch.c
run break-retrigger-lut sh -c "$CC -O1 -std=c99 -ffp-contract=off tests/host/break_retrigger_lut_test.c -lm -o $OUT/break_retrigger_lut && $OUT/break_retrigger_lut"
run dsp-host-linkage sh tests/host/run_dsp_host_linkage.sh
run fastmath sh -c "$CC -DX0X_HOST -O2 -ffp-contract=off -Wall -Wextra -Werror -o $OUT/fastmath_test tests/host/fastmath_test.c -lm && $OUT/fastmath_test"   # its reference is double on purpose
run fastmath-ubsan sh tests/host/run_fastmath_ubsan.sh  # negative exponent shifts must be defined
TB3PO_REF="${TB3PO_REF:-../schwung-tb3po/src/dsp/tb3po.c}"
seq_test() {
    if [ -f "$TB3PO_REF" ]; then
        ref="$(cd "$(dirname "$TB3PO_REF")" && pwd)/$(basename "$TB3PO_REF")"
        $CC -O2 -ffp-contract=off -Wall -Wextra "-DREF_TB3PO=\"$ref\"" -o $OUT/seq_test tests/host/seq_test.c \
            firmware/src/seq/sequencer.c firmware/src/seq/tb3po.c firmware/src/seq/pattern.c || return 1
    else
        echo "(no schwung-tb3po checkout at $TB3PO_REF: the TB-3PO comparison is skipped)"
        $CC -O2 -ffp-contract=off -Wall -Wextra -o $OUT/seq_test tests/host/seq_test.c \
            firmware/src/seq/sequencer.c firmware/src/seq/tb3po.c firmware/src/seq/pattern.c || return 1
    fi
    $OUT/seq_test
}
tzr_screen_test() {   # LOOP.Y Flow 1.0.17: the screen version's copy of the panel, its messages and the viewer
    $CC -O2 -Wall -Wextra -Wno-unused-function -o $OUT/tzr_screen tests/host/tzr_screen_test.c || return 1
    $OUT/tzr_screen
}
tzr_drum_rec_midi_test() {   # LOOP.Y Flow: a key-recorded drum hit goes out as MIDI once (real sequencer)
    $CC -O2 -ffp-contract=off -Wall -Wextra -o $OUT/tzr_drum_rec_midi tests/host/tzr_drum_rec_midi_test.c \
        firmware/src/seq/sequencer.c firmware/src/seq/tb3po.c firmware/src/seq/pattern.c || return 1
    $OUT/tzr_drum_rec_midi
}
run home-tie-semantics sh tests/host/home_tie_semantics_test.sh
run sequencer seq_test
run seq-chain-atomic sh -c "$CC $W -o $OUT/seq_chain_atomic_test tests/host/seq_chain_atomic_test.c firmware/src/seq/tb3po.c firmware/src/seq/pattern.c -lm && $OUT/seq_chain_atomic_test"
run chain-longest-playing sh -c "$CC $W -o $OUT/chain_longest_playing_test tests/host/chain_longest_playing_test.c firmware/src/seq/sequencer.c firmware/src/seq/tb3po.c firmware/src/seq/pattern.c -lm && $OUT/chain_longest_playing_test"
run bass-prob-midi sh -c "$CC -O2 -Wall -Wextra -Werror -o $OUT/bass_probability_midi_test tests/host/bass_probability_midi_test.c firmware/src/seq/sequencer.c firmware/src/seq/tb3po.c firmware/src/seq/pattern.c && $OUT/bass_probability_midi_test"
run bass-303-adapt sh tests/host/bass_303_adapt_test.sh
run seq-tb3po-bars sh -c "$CC $W -Ifirmware/src/seq -o $OUT/seq_tb3po_bar_test tests/host/seq_tb3po_bar_test.c firmware/src/seq/sequencer.c firmware/src/seq/tb3po.c firmware/src/seq/pattern.c -lm && $OUT/seq_tb3po_bar_test"
run seq-random-swing sh -c "$CC $W -Ifirmware/src/seq -o $OUT/seq_random_swing_test tests/host/seq_random_swing_test.c firmware/src/seq/sequencer.c firmware/src/seq/tb3po.c firmware/src/seq/pattern.c -lm && $OUT/seq_random_swing_test"
run seq-random-clock-handoff sh -c "$CC $W -Ifirmware/src/seq -o $OUT/seq_random_clock_handoff_test tests/host/seq_random_clock_handoff_test.c firmware/src/seq/sequencer.c firmware/src/seq/tb3po.c firmware/src/seq/pattern.c -lm && $OUT/seq_random_clock_handoff_test"
run seq-eighth-quarter sh tests/host/seq_eighth_quarter_test.sh
run held-chords sh tests/host/held_chords_test.sh
run held-chord-integration sh tests/host/held_chord_integration_test.sh
run queued-mutes sh tests/host/queued_mutes_test.sh
run break-rate sh tests/host/break_rate_test.sh
run seq-long-notes sh -c "$CC $W -o $OUT/seq_long_note_test tests/host/seq_long_note_test.c firmware/src/seq/sequencer.c firmware/src/seq/tb3po.c firmware/src/seq/pattern.c && $OUT/seq_long_note_test"
run seq-pingpong-resize python3 tests/host/seq_pingpong_resize_test.py   # 303 live-length shrink never emits disabled steps
run clk-lock sh -c "$CC $W -o $OUT/clk_lock_test tests/host/clk_lock_test.c firmware/src/seq/sequencer.c firmware/src/seq/tb3po.c firmware/src/seq/pattern.c && $OUT/clk_lock_test"   # MID-15: one clock input
run seq-random-tie-preview sh -c "$CC $W -Ifirmware/src/seq -o $OUT/seq_random_tie_lookahead_test tests/host/seq_random_tie_lookahead_test.c firmware/src/seq/sequencer.c firmware/src/seq/tb3po.c firmware/src/seq/pattern.c && $OUT/seq_random_tie_lookahead_test"   # BAS-03/06 RANDOM TIE gate prediction
run encoder sh -c "$CC -O2 -w -Ifirmware/hal -o $OUT/encoder_test tests/host/encoder_test.c && $OUT/encoder_test"
run bass-midi-pending-native python3 tests/host/bass_midi_pending_native_test.py
run usb-product-names python3 -B tests/host/usb_product_names_test.py  # model-specific USB names, version, bounds, VID/PID, loader
run nightly-version python3 -B tests/host/test_nightly_version.py
run nightly-package python3 -B tests/nightly_package_test.py
run uac sh -c "$CC -O2 -w -Ifirmware/src -Ifirmware/hal -o $OUT/uac_test tests/host/uac_test.c -lm && $OUT/uac_test"
run uac-out sh -c "$CC -O2 -w -Ifirmware/src -Ifirmware/hal -o $OUT/uac_out_test tests/host/uac_out_test.c -lm && $OUT/uac_out_test"
run uac-out-irq sh tests/host/uac_out_irq_test.sh   # nested EP4 ingress must see consumed ring slots
run usb-audio-descriptors env CC="$CC" python3 -B tests/host/usb_audio_descriptors_test.py  # UAC1 in+out, iOS rules
run trs sh -c "$CC -O2 -w -Ifirmware/src -Ifirmware/hal -o $OUT/trs_test tests/host/trs_test.c && $OUT/trs_test"
run undo sh -c "$CC -O2 -Wall -Wextra -Wno-unused-function -o $OUT/undo_test tests/host/undo_test.c && $OUT/undo_test"
run undo-capacity sh tests/host/run_undo_capacity.sh
run lz sh -c "$CC $W -o $OUT/lz_test tests/host/lz_test.c && $OUT/lz_test"
run motion sh -c "$CC $W -o $OUT/motion_test tests/host/motion_test.c firmware/src/seq/motion.c && $OUT/motion_test"
run motion-pattern-handoff sh -c "$CC $W -Ifirmware/src/seq -o $OUT/motion_pattern_handoff_test tests/host/motion_pattern_handoff_test.c firmware/src/seq/motion.c && $OUT/motion_pattern_handoff_test"   # N6: restore base before incoming pattern locks
if [ "$PIL_SKIP" = 1 ]; then not_run host-build Pillow; else run host-build sh host/build_host.sh; fi   # it writes build/gen: the tests in needs_gen wait for it (see the top)
run original-release-integration sh tests/host/original_release_integration_test.sh build/ui-theme/original-integration
run chicago-fx2-inserts sh tests/host/chicago_fx2_inserts_test.sh build/chicago_fx2_inserts
run original-sound-cell sh tests/host/original_sound_cell_test.sh build/original-sound-cell
run original-release-ui sh tests/host/original_release_ui_test.sh build/ui-theme/original-ui
run original-build python3 tests/host/test_original_build_composition.py
run load-guard-diagnostic python3 tests/host/test_load_guard_diagnostic.py
run state-trace-diagnostic python3 tests/host/test_state_trace_diagnostic.py
run play-question sh tests/host/play_question_test.sh
run play-question-ui sh tests/host/play_question_ui_test.sh
run sound-reset sh tests/host/sound_reset_test.sh
run held-step-release sh tests/host/held_step_release_test.sh
run lz-max-match sh -c "$CC $W -o $OUT/lz_max_match_test tests/host/lz_max_match_test.c && $OUT/lz_max_match_test"
run panic-chord sh tests/host/panic_chord_test.sh
run panic-notes sh tests/host/panic_notes_test.sh
run drum-fill sh tests/host/drum_fill_test.sh
run cq-reclaim sh tests/host/cq_reclaim_test.sh   # 42de2893 accept-order queue repair
run cq-shift-preempt python3 tests/host/cq_shift_preempt_test.py   # one masked copy; a mid-shift pick sees no tear
run panic-order sh tests/host/panic_order_test.sh
run panic-mutants sh tests/host/panic_mutants.sh
run panic-mutants-runner python3 tests/host/panic_mutants_test.py
run live-key-epoch python3 tests/host/live_key_epoch_test.py
run midi-epoch-step python3 tests/host/midi_epoch_step_test.py
run roadmap-evidence-check sh tests/host/roadmap_evidence_check_test.sh
run optimization-equivalence sh tests/host/run_optimization_equivalence.sh
run sdk-pin python3 tests/sdk_pin_test.py   # SDK V1.2.14 pins; a wrong SDK stops the build
run native-nightly-probe python3 tests/host/test_native_nightly_build_probe.py
run freeplay-rate-pads python3 tests/host/test_freeplay_rate_pad_port.py
run freeplay-live-keys sh tests/host/freeplay_live_keys_test.sh
run synth-bus-mute sh tests/host/synth_bus_mute_test.sh
run storage-warning sh tests/host/storage_warning_test.sh
run freeplay-latency sh tests/host/freeplay_latency_test.sh
run lcd-bounded-tiles sh tests/host/lcd_bounded_test.sh
run pads-in-settings sh tests/host/pads_in_settings_test.sh
run boot-screen sh tests/host/boot_screen_test.sh
run ui-theme env ORIGINAL_UI_TEST_FILE=tests/host/ui_theme_test.c sh tests/host/original_release_ui_test.sh build/ui-theme/theme
run project-protocol sh tests/host/run_project_protocol.sh
run project-save-preflight sh tests/host/run_project_save_preflight.sh   # BF-021 memory-full + FNV32 sound collision
run editor-ota-dispatch python3 -B tests/host/editor_ota_dispatch_test.py
run editor-read-area python3 -B tests/host/editor_read_area_test.py
run sample-header-alignment python3 -B tests/host/sample_header_alignment_test.py
run editor-diagnostic-count python3 -B tests/host/editor_diagnostic_count_test.py
run storage-scratch sh tests/host/run_storage_scratch.sh
run project-stage sh tests/host/run_project_stage.sh
run pattern-preset-notelock sh tests/host/pattern_preset_notelock_test.sh build/pattern-preset-notelock
if [ "$PIL_SKIP" = 1 ]; then not_run project-runtime Pillow; else run project-runtime sh tests/host/project_runtime_test.sh; fi
if [ "$PIL_SKIP" = 1 ]; then not_run save-note-quiet Pillow; else run save-note-quiet sh tests/host/save_note_quiet_test.sh; fi
if [ "$PIL_SKIP" = 1 ]; then not_run font-pack Pillow; else run font-pack python3 tests/font_pack_test.py; fi
run smc-protocol sh -c "$CC -std=c99 -O2 -Wall -Wextra -Werror -o $OUT/smc_protocol_test tests/host/smc_protocol_test.c && $OUT/smc_protocol_test"
run smc-fader python3 tests/host/smc_fader_test.py
run smc-buttons python3 tests/host/smc_buttons_test.py
run smc-select-mode sh tests/host/smc_select_mode_test.sh
run smc-fx sh -c "$CC -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Ifirmware/src/dsp -Ifirmware/src/app -o $OUT/smc_fx_test tests/host/smc_fx_test.c firmware/src/app/smc_fx_map_tables.c -lm && $OUT/smc_fx_test"
run smc-mixer-edges sh tests/host/smc_mixer_edges_test.sh
run smc-action-source python3 tests/host/smc_action_source_test.py
run smc-fx-caption sh tests/host/smc_fx_caption_test.sh
run smc-fx-page-port sh tests/host/smc_fx_page_port_test.sh
run smc-fx-two-page-strip sh tests/host/smc_fx_two_page_strip_test.sh
run smc-fx-echo-page sh tests/host/smc_fx_echo_page_test.sh
run smc-fx-peer-view python3 tests/host/smc_fx_peer_view_test.py
run smc-fx-preset-preserve python3 tests/host/smc_fx_preset_preserve_test.py
run smc-queue python3 tests/host/smc_queue_test.py
run smc-solo-overflow python3 tests/host/smc_solo_overflow_test.py
run engine-cq-rec-overflow python3 tests/host/engine_cq_rec_overflow_test.py   # atomic REC word retains critical priority
run engine-cq-isr-preemption python3 tests/host/engine_cq_isr_preemption_test.py   # source-masked critical publication survives consumer ISR
run engine-cq-boff-overflow python3 tests/host/engine_cq_boff_overflow_test.py   # full CQ must keep C_BOFF (displace param)
run engine-cq-brk-overflow python3 tests/host/engine_cq_brk_overflow_test.py   # full CQ must keep C_BRK press+release (displace param)
run engine-cq-bon-overflow python3 tests/host/engine_cq_bon_overflow_test.py   # full CQ must keep C_BON (displace param)
run engine-cq-drum-overflow python3 tests/host/engine_cq_drum_overflow_test.py   # full CQ must keep C_DRUM (displace param)
run engine-808-scratch-alias sh tests/host/engine_808_scratch_alias_test.sh   # 808 scratch in the out window: bit-identical to separate t0/tr
run midi-mq-noteoff-overflow python3 tests/host/midi_mq_noteoff_overflow_test.py   # full MIDI-in MQ must keep Note Off (displace CC)
run midi-mq-rt-overflow python3 tests/host/midi_mq_rt_overflow_test.py   # full MIDI-in MQ must keep Start/Continue/Stop (displace CC)
run midi-overflow-order python3 tests/host/midi_overflow_order_test.py   # FIFO under full MIDI/BLE queues, rollover and TIMER5 boundaries
run midi-out-mq-noteoff-overflow python3 tests/host/midi_out_mq_noteoff_overflow_test.py   # full MIDI-out MQ must keep Note Off (displace CC)
run ble-out-noteoff-overflow python3 tests/host/ble_out_noteoff_overflow_test.py   # full BLE out mirror must keep Note Off (displace CC)
run ble-out-rt-overflow python3 tests/host/ble_out_rt_overflow_test.py   # full BLE out mirror must keep Start/Continue/Stop (displace CC)
run usb-sxq-sticky-apc python3 tests/host/usb_sxq_sticky_apc_test.py   # full SXQ must sticky-retry APC inquiry/intro
run usb-live-update python3 -B tests/host/usb_live_update_test.py   # legacy update keys cannot interrupt live notes/transport
run live-a-mix-report python3 -B tests/host/live_a_mix_report_test.py   # measurement fixture/provenance contracts, no firmware render
run smc-host-data7 python3 tests/host/smc_host_data7_test.py
run smc-host-overflow-data7 python3 tests/host/smc_host_overflow_data7_test.py
run smc-sender-isolation python3 tests/host/smc_sender_isolation_test.py
run ble-ctl-fail-return python3 tests/host/ble_ctl_fail_return_test.py   # BT lib reset in a poll returns core 1 (BLE-13)
run smc-ble-payload python3 tests/host/smc_ble_payload_test.py
run smc-link python3 tests/host/smc_link_test.py
run smc-reconnect-epoch python3 tests/host/smc_ble_reconnect_epoch_test.py   # prevent stale central MIDI after BLE reconnect
run smc-boot-saved-roles python3 tests/host/test_smc_boot_saved_roles.py
run ble-central-first-notification python3 tests/host/ble_central_first_notification_test.py
# Verify the normal firmware configuration, not a test-only -DBLEC_TWO_PEER override.
# The #700 single-peer command-credit fallback remains exercised explicitly.
run ble-active-peer-contract python3 tests/host/ble_active_peer_contract_test.py
run ble-smc-outbound-slots python3 tests/host/ble_smc_outbound_slot_test.py
run ble-one-peer-command env SAN_FLAGS="${SAN_FLAGS:-} -DBLEC_TWO_PEER=0" sh tests/host/ble_one_peer_command_retry_test.sh
run ble-single-peer-status sh -c "${CC:-cc} -std=c99 -O1 -g -Wall -Wextra -Werror -o $OUT/ble_single_peer_status_test tests/host/ble_single_peer_status_test.c && $OUT/ble_single_peer_status_test"
run ble-dual-peer env SAN_FLAGS="${SAN_FLAGS:-} -DBLEC_TWO_PEER=1" sh tests/host/ble_dual_peer_test.sh
run ble-command-credit env SAN_FLAGS="${SAN_FLAGS:-} -DBLEC_TWO_PEER=1" sh tests/host/ble_command_credit_event_test.sh
run ble-controller-heap python3 tests/host/ble_controller_heap_test.py
if [ "$ASAN_SKIP" = 1 ]; then not_run ble-midi-receive "ASan runtime"; else run ble-midi-receive sh tests/host/ble_midi_receive_test.sh; fi
if [ "$ASAN_SKIP" = 1 ]; then not_run ble-capture-replay "ASan runtime"; else run ble-capture-replay python3 tests/host/ble_capture_replay_test.py; fi
run ble-acl-start-flags sh -c "$CC -std=c99 -O2 -Wall -Wextra -Werror -Ifirmware/src/ble -o $OUT/ble_acl_start_flags_test tests/host/ble_acl_start_flags_test.c firmware/src/ble/ble_midi_host.c && $OUT/ble_acl_start_flags_test"
run ble-hci-completed sh -c "$CC -std=c99 -O2 -Wall -Wextra -Werror -Ifirmware/src/ble -o $OUT/ble_hci_completed_packets_test tests/host/ble_hci_completed_packets_test.c firmware/src/ble/ble_midi_host.c && $OUT/ble_hci_completed_packets_test"
run ble-acl-zero-credit sh -c "$CC -std=c99 -O2 -Wall -Wextra -Werror -Ifirmware/src/ble -o $OUT/ble_acl_zero_credit_test tests/host/ble_acl_zero_credit_test.c firmware/src/ble/ble_midi_host.c && $OUT/ble_acl_zero_credit_test"
run ble-zero-conn sh -c "for d in 0 1; do $CC -std=c99 -O1 -Wall -Wextra -Werror -D_POSIX_C_SOURCE=200809L -DBLEC_TWO_PEER=\$d -Ifirmware/src -Ifirmware/src/ble -o $OUT/ble_zero_conn_test\$d tests/host/ble_zero_conn_test.c firmware/src/ble/ble_midi_central.c && $OUT/ble_zero_conn_test\$d || exit 1; done"
run ble-link-epoch-reset sh -c "$CC -std=c99 -O2 -Wall -Wextra -Werror -Ifirmware/src/ble -o $OUT/ble_link_epoch_reset_test tests/host/ble_link_epoch_reset_test.c firmware/src/ble/ble_midi_host.c && $OUT/ble_link_epoch_reset_test"
run ble-disconnect-status sh -c "$CC -std=c99 -O2 -Wall -Wextra -Werror -Ifirmware/src/ble -o $OUT/ble_disconnect_status_test tests/host/ble_disconnect_status_test.c firmware/src/ble/ble_midi_host.c && $OUT/ble_disconnect_status_test"
if [ "$PIL_SKIP" = 1 ]; then not_run smc-reachability Pillow; else run smc-reachability sh tests/host/smc_reachability_test.sh; fi
run smc-pickup-acceptance sh tests/host/smc_pickup_acceptance_test.sh
run smc-lock sh tests/host/smc_lock_test.sh
run smc-lock-beat sh tests/host/smc_lock_beat_test.sh
run smc-multi-peer sh tests/host/smc_multi_peer_test.sh
run ui-peer-names sh tests/host/ui_peer_names_test.sh   # BT NAME row: joined connected peer names, 700 ms hold, 24 px/s scroll
run ble-peer-name-bounds sh tests/host/ble_peer_name_bounds_test.sh
run irq-state python3 tests/host/irq_state_test.py
run outer-pack sh tests/host/outer_pack_test.sh
run usb-sysex-parser python3 tests/host/usb_hygiene_test.py sysex
run midi-ring-displace python3 tests/host/usb_hygiene_test.py ring
run midi-ingress-busy python3 tests/host/midi_ingress_busy_test.py
run midi-mq-pb-overflow python3 tests/host/midi_pb_overflow_test.py in
run midi-out-mq-pb-overflow python3 tests/host/midi_pb_overflow_test.py out
run ble-out-pb-overflow python3 tests/host/midi_pb_overflow_test.py ble
run ble-device-setting-flow python3 tests/host/ble_device_setting_flow_test.py   # BLUETOOTH row: independent bit-0 save, BT SAVE PENDING, retry
run ble-toggle-persistence-gate python3 tests/host/ble_toggle_persistence_gate_test.py
run smc-multi-peer-negative python3 tests/host/smc_multi_peer_negative_test.py
run smc-pause-loss sh tests/host/smc_pause_loss_test.sh
run smk-wheel-mode sh tests/host/smk_wheel_mode_test.sh
run miami-table-interpolation sh tests/host/run_miami_table_interpolation.sh
run legacy-303-project sh tests/host/legacy_303_project_test.sh   # old bass303 projects load as the Chicago default, no crash, no save
run smc-interaction-negative python3 tests/host/smc_interaction_negative_test.py
run corner-coverage python3 tests/host/corner_coverage_test.py
run part-order sh tests/host/part_order_test.sh
run smc-ui sh tests/host/smc_ui_test.sh
run smc-ui-popup sh tests/host/smc_ui_popup_test.sh
run smc-remainder sh tests/host/smc_remainder_test.sh
run smc-popup-engine sh tests/host/smc_popup_engine_test.sh
run smc-audit-core sh tests/host/smc_audit_core_test.sh
run smc-audit-contract sh tests/host/smc_audit_contract_test.sh
run smc-mode-page sh tests/host/smc_mode_page_test.sh
run smc-mixer-page sh tests/host/smc_mixer_page_test.sh
run ui-shared-glyph sh tests/host/ui_shared_glyph_test.sh  # shared glyphs across live UI pages
run ui-drum-mix-material sh tests/host/ui_drum_mix_material_test.sh  # 808/909 captions, rails and pan
run ui-waveform-truth sh tests/host/ui_waveform_truth_test.sh  # Miami TRI/SQR/PUL value-cell shapes
run ui-page-wrap python3 tests/host/ui_page_wrap_test.py  # production SELECT handler; no generated inputs
run chicago-adsr-graph sh tests/host/chicago_adsr_graph_test.sh
run ui-settings-sections sh tests/host/ui_settings_sections_test.sh
run smc-ui-bounds sh tests/host/smc_ui_bounds_test.sh
run smc-ui-negative python3 tests/host/smc_ui_negative_test.py
run smc-mapping python3 tests/host/smc_mapping_test.py
if [ "$PIL_SKIP" = 1 ]; then not_run smc-drum-mutes Pillow; else run smc-drum-mutes sh tests/host/smc_drum_mutes_test.sh; fi
if [ "$PIL_SKIP" = 1 ]; then not_run smc-drum-rs Pillow; else run smc-drum-rs sh tests/host/smc_drum_rs_test.sh; fi
if [ "$PIL_SKIP" = 1 ]; then not_run smc-performance-abort Pillow; else run smc-performance-abort sh tests/host/smc_performance_abort_test.sh; fi
run smc-filter python3 tests/host/smc_filter_test.py
run smc-feedback python3 tests/host/smc_feedback_test.py
if [ "$PIL_SKIP" = 1 ]; then not_run smc-record-feedback Pillow; else run smc-record-feedback sh tests/host/smc_record_feedback_test.sh; fi
run smc-part-select sh tests/host/smc_part_select_test.sh
run smc-clip-visibility sh tests/host/smc_clip_visibility_test.sh
# Cold / filtered-alone trees: fill drum tables before compile (host-build may be filtered out).
run drum-pan sh -c "mkdir -p build/gen && ([ -f build/gen/x0x_drum_tables.h ] || python3 tools/gen_drum_samples.py build/gen/x0x_drum_samples.h >/dev/null) && $CC -O2 -ffp-contract=off -w -Ifirmware/src/dsp -Ifirmware/src -Ibuild/gen -o $OUT/drum_pan_test tests/host/drum_pan_test.c firmware/src/dsp/drum909.c firmware/src/dsp/drum808.c firmware/src/dsp/x0x_param.c -lm && $OUT/drum_pan_test"
run stereo sh -c "mkdir -p build/gen && ([ -f build/gen/x0x_drum_tables.h ] || python3 tools/gen_drum_samples.py build/gen/x0x_drum_samples.h >/dev/null) && $CC -O2 -ffp-contract=off -w -Ifirmware/src/dsp -Ifirmware/src -Ibuild/gen -o $OUT/stereo_test tests/host/stereo_test.c firmware/src/dsp/master.c firmware/src/dsp/fxbus.c -lm && $OUT/stereo_test"
run master sh -c "$CC $W -Wno-double-promotion -o $OUT/master_test tests/host/master_test.c firmware/src/dsp/master.c -lm && $OUT/master_test"
run drum-kit-identity sh tests/host/drum_kit_identity_test.sh   # independent 909 and 808 voices
run drum909-adpcm sh tests/host/run_drum909_adpcm.sh   # the 909 cymbals as IMA ADPCM (A/B study reference)
for t in drum909 drum808 breaks; do
    [ -f "tests/host/run_$t.sh" ] || continue
    if miss=$(optional_ref "$t"); then not_run "$t" "$miss"
    else run "$t" sh "tests/host/run_$t.sh"; fi
done
# Keep the restored adaptive BREAK, MIDI and GCC-portable performance gates in the full suite.
run break-suite-registration python3 tests/host/test_break_suite_registration.py
run adaptive-break-dsp sh tests/host/run_adaptive_break_dsp.sh
run adaptive-break-controls sh tests/host/run_adaptive_break_controls.sh
run adaptive-break-storage sh tests/host/run_adaptive_break_storage.sh
run adaptive-break-midi-pair python3 tests/host/run_adaptive_break_midi_pair.py
run break-performance sh tests/host/run_break_performance.sh
run engine-brk-mute python3 -B tests/host/engine_brk_mute_test.py   # real BREAK gate, immediate mute and abrupt-cut control
run brk-loops-seamless python3 -B tests/host/engine_brk_loops_seamless_gate_test.py   # no brk_hold mute; engine_brk_loops flushes deferred bank publish (#354)
run brk-outline sh -c "$CC -std=c11 -O1 -Wall -Wextra -Werror -o $OUT/brk_outline_test tests/host/brk_outline_test.c && $OUT/brk_outline_test"   # abs(-32768) outline peaks must not wrap to blank
run brk-outline-gate python3 -B tests/host/engine_brk_outline_gate_test.py   # engine_brk_outline stores through brk_outline_peak_u8 clamp
run chicago-fx-bridge sh tests/host/run_chicago_fx_bridge.sh   # Chicago SEND FX Type/Edit Mix/fxbus bridge (+ Crush/Ring/EQ/Cho/Ens/Phaser/SDly/BPM/Hall/GateRev insert flags)
# chicago-fx-runtime is retired: it probed the bass303 chi_fx_process insert path that 18481a63 removed.
run au-compare-align python3 tests/host/test_au_compare_align.py   # lag search law for Chicago/Miami AU compares
run au-compare-battery python3 tests/host/test_au_compare_battery.py   # preset vs matrix modes + quick/full timing
run install-gate-guard sh tests/host/test_install_gate_guard.sh   # tools/require_gate_pass.sh: the install needs the gate PASS of the exact tree
run queue-guard sh tests/host/test_queue_guard.sh   # tools/require_gate_pass.sh check 6: each open QUEUE.md line is in the install commit
run install-guards sh tests/host/test_install_guards.sh   # tools/fm1_install.py (checks 3, 14): foreground or screen session, one hardware job at a time
run install-head sh tests/host/test_install_head.sh   # tools/fm1_install.py (check 4): the package bootloader bytes = the reference read-back
run release-tree sh tests/host/test_release_tree.sh   # tools/release_tree_check.sh (check 7): no refs/jieli or refs/oscuro path, no refs-oscuro commit in a release
run prepush-trim sh tests/host/test_prepush_trim.sh   # tools/prepush-check.sh: the box update hook runs the quick check, so the client does not
run prepush-allow sh tests/host/test_prepush_allow.sh   # tools/pre-push.hook part 0 (check 6): push only to the box path or x0x37.allowedRemote
run gate-configs sh tests/host/test_gate_configs.sh   # tools/gate.sh: the dev and rel configs, the caller build variables removed
run gate-trap bash tests/host/test_gate_trap.sh   # tools/gate.sh (checks 5, 13): the KILLED lines name the sender PID and cwd, SCRIPT CHANGED in gate.log
run quickcheck-plan python3 tests/host/test_quickcheck_plan.py
run host-failure-summary python3 -B tests/host/test_host_failure_summary.py  # fail-closed source-bound results
run ctl-compile python3 tests/host/test_ctl_compile.py
run host-setup python3 tests/host/test_host_setup.py
run gen-nonfont-tables sh tests/host/test_gen_nonfont_tables.sh   # Pillow skip + X0X_BREAK_BANK still fills x0x_drum_tables.h
run stereo-alone-gen sh tests/host/test_stereo_alone_gen.sh   # filtered stereo/drum-pan alone fills tables without host-build
run runner-admission python3 tests/host/test_runner_admission.py
run update-names bash tests/host/test_update_names.sh   # tools/update.hook parts 1c, 1d (checks 9, 8): new branch names, integration needs -o by=merge-integrator
run gate-reason python3 tests/host/test_gate_reason.py
run validation-inputs python3 tests/host/test_validation_inputs.py
run stage-handoff python3 tests/host/test_stage_handoff.py   # tools/stage_handoff.py: advance only after the next stage thread id is stored
run dev-validate python3 tests/host/test_dev_validate.py DevelopmentValidation
run dev-validate-composed python3 tests/host/test_dev_validate_composed.py ComposedValidation
run nightly-publish python3 tests/host/test_publish_nightly.py
run gen-cache python3 tests/host/test_gen_cache.py
run smk-update-contract python3 tests/host/test_smk_update_contract.py
if [ "$PIL_SKIP" = 1 ]; then not_run gen-order Pillow; else run gen-order sh tests/host/test_gen_order.sh; fi   # this file: drum-pan and stereo start after host-build (build/gen), with 8 jobs and 1 job
run quickcheck-devbug bash tests/host/test_quickcheck_devbug.sh   # tools/quickcheck.sh device bug step (checks 16, 17): an INLOG replay test that fails on the parent
run status-lanes bash tests/host/test_status_lanes.sh   # tools/status.sh (check 12): lane/<agent>-* commits count as agent output
run status-isolation bash tests/host/test_status_isolation.sh   # tools/status.sh (check 30): output folder, no write to the live orchestrator folder
run loop-bars sh tests/host/run_loop_bars.sh            # engine.c loop_bars: the bar guess uses the loop's rate
# Shared installer protocol and model guards use synthetic devices; package parity uses SMK builds.
run installer python3 tests/install_test.py
run installer-f02-bind python3 tests/install_f02_loader_bind_test.py   # F02: loader/restart wait accepts only one newly appeared port
command -v node >/dev/null 2>&1 && run installer-f02-bind-web node web/test_f02_loader_bind.mjs   # F02 web waitFor: same fail-closed newly-appeared rule
command -v node >/dev/null 2>&1 && run ota-request-guards-web node web/test_ota_request_guards.mjs   # strict read framing, terminal/zero-length reads, bounded receive queue
command -v node >/dev/null 2>&1 && run installer-six-stage-web node web/test_installer_six_stage_flow.mjs   # six-stage installer projection
# SMK-37 update fixtures use the Pro app/loader. Elite and MKE identities exercise the same layout.
run locked-settings python3 tools/check_locked_settings.py   # hardware-relevant settings
run smk-update-protection sh -c "$CC -O2 -Wall -Wextra -Werror -Wno-unused-function -Wno-type-limits -DBOARD_SMK37=1 -DX0X_SMC_VENDOR_TEST=1 -Ifirmware/hal -o $OUT/smk_update_protection_test tests/host/smk_update_protection_test.c && $OUT/smk_update_protection_test"
run smk-vendor-update-gate sh -c "for m in 0 1; do for d in 0 1; do $CC -O2 -Wall -Wextra -Werror -Wno-sign-compare -Wno-unused-function -DBOARD_SMK37=1 -DT_MODEL=\$m -DT_DEFAULT_GATE=\$d -o $OUT/smk_vendor_update_gate_test\$m-\$d tests/host/smk_vendor_update_gate_test.c && $OUT/smk_vendor_update_gate_test\$m-\$d || exit 1; done; done"
run smk-flash sh -c "$CC -O2 -Wall -Wno-unused-function -DBOARD_SMK37=1 -Ifirmware/hal -o $OUT/smk_flash_test \
    tests/smk_flash_test.c && $OUT/smk_flash_test"
run smk-storage sh -c "$CC -O2 -DBOARD_SMK37=1 -o $OUT/storage_test_smk tests/storage_test.c && $OUT/storage_test_smk"
run smk-apc40-map sh -c "$CC -std=c99 -O2 -Wall -Wextra -Werror -Ifirmware/src -o $OUT/smk_apc40_map_test tests/smk_apc40_map_test.c && $OUT/smk_apc40_map_test"
run smk-apc40 python3 tests/smk_apc40_test.py
run smk-clip-ble-clear sh -c "$CC -std=c99 -O2 -Wall -Wextra -Werror -Ifirmware/src -Ifirmware/src/ble -o $OUT/smk_clip_ble_clear_test tests/smk_clip_ble_clear_test.c && $OUT/smk_clip_ble_clear_test"
run smk-clip-keys sh -c "$CC -std=c99 -O2 -Wall -Wextra -Werror -Ifirmware/src -o $OUT/smk_clip_keys_test tests/smk_clip_keys_test.c firmware/src/app/smk_clip_arp_share.c && $OUT/smk_clip_keys_test"
run ck-follow sh -c "$CC -std=c99 -O2 -Wall -Wextra -Werror -Ifirmware/src -o $OUT/ck_follow_test tests/host/ck_follow_test.c && $OUT/ck_follow_test"   # 1.0.21: CHORD FOLLOW, every chord in range
run smk-chord-recognize sh -c "$CC -std=c99 -O2 -Wall -Wextra -Werror -Ifirmware/src -o $OUT/smk_chord_recognize_test tests/smk_chord_recognize_test.c && $OUT/smk_chord_recognize_test"
if [ "$PIL_SKIP" = 1 ]; then not_run smk-clip-chord-display Pillow; else run smk-clip-chord-display sh tests/host/smk_clip_chord_display_test.sh; fi
run smk-ck-page-layout python3 tests/smk_ck_page_layout_test.py   # CLP-75: no top bar on the stage page, help line at the bottom
run smk-arrows sh -c "$CC -std=c99 -O2 -Wall -Wextra -Werror -Ifirmware/src -o $OUT/smk_arrows_test tests/smk_arrows_test.c && $OUT/smk_arrows_test"   # < > route and hold repeat
run smk-arrows-owner python3 tests/smk_arrows_owner_test.py   # one owner for each < > press in clip mode (CLP-27)
run apc40-tables sh -c "python3 tools/apc_pad_colors.py --pad-h $OUT/apc40_pad_default_gen.h --lcd-h $OUT/apc40_lcd565_gen.h --gamma-h $OUT/apc40_pad_gamma_gen.h && \
    $CC -std=c99 -O2 -Wall -Wextra -Werror -Ifirmware/src -I$OUT -o $OUT/apc40_tables_test tests/apc40_tables_test.c && $OUT/apc40_tables_test"   # the LCD table and the pad calibration start point against their tool
run smk-clip-idle python3 tests/smk_clip_idle_test.py   # CLP-05: idle clip squares = half of the group full shade
run smk-clip-idle-pad python3 tests/smk_clip_idle_pad_test.py   # CLP-13: idle clip pads send the full owner level
run tzr-idle-pads python3 tests/host/tzr_idle_pads_test.py   # LOOP.Y Flow: idle pads glow in the full shade (GLO IDLE PADS)
run tzr-stage-leds python3 tests/host/tzr_stage_leds_test.py   # LOOP.Y Flow 1.0.19: in Loopy mode SCALE, CHORD and ARP are lit only while ON
run tzr-midi-mode-names python3 tests/host/tzr_midi_mode_names_test.py   # LOOP.Y Flow: DRUM names in the settings with AUDIO off
run tzr-loopy-screen sh tests/host/tzr_loopy_screen_test.sh   # LOOP.Y Flow: the Loopy screen (cell rule, PNGs)
run tzr-loopy-rec sh tests/host/tzr_loopy_rec_test.sh   # LOOP.Y Flow: recording, loop length, CC toast (real clip code)
run tzr-drum-screen sh tests/host/tzr_drum_screen_test.sh   # LOOP.Y Flow: the drum machine screen (colours, playhead, PNGs)
run tzr-clock-one-port python3 tests/host/tzr_clock_one_port_test.py   # LOOP.Y Flow: clock from one USB port (TZR-CLK-01)
run tzr-drum-key-midi python3 tests/host/tzr_drum_key_midi_test.py   # LOOP.Y Flow: drum keys send their notes (TZR-DRM-01)
run tzr-drum-rec-midi tzr_drum_rec_midi_test   # LOOP.Y Flow: a key-recorded hit goes out once, external ones as before
run tzr-boot-anim sh tests/host/tzr_boot_anim_test.sh   # LOOP.Y Flow 1.0.8: the boot flower draws in, ends on the still flower
run tzr-chord-split sh tests/host/tzr_chord_split_test.sh   # LOOP.Y Flow 1.0.8: CHORD on the lowest octave only, single notes above
run tzr-pad-drums python3 tests/host/tzr_pad_drums_test.py   # LOOP.Y Flow 1.0.9/1.0.10: FADER BANK hold = PADS: DRUMS (also in Loopy), 16 notes and colours, steady light
run tzr-knob-sens python3 tests/host/tzr_knob_sens_test.py   # LOOP.Y Flow 1.0.12: GLO KNOB SENS (FINE, NORMAL, FAST, MAX), the Loopy CC knobs and the drum machine's
run tzr-play-note python3 tests/host/tzr_play_note_test.py   # LOOP.Y Flow 1.0.12: GLO PLAY NOTE, PLAY's note 0x5B on channel 16 outside Loopy only when on
run tzr-wheels-midi python3 tests/host/tzr_wheels_midi_test.py   # LOOP.Y Flow 1.0.13: Loopy mode's wheels as Pitch Bend and CC 1 on the keys' channel
run tzr-screen tzr_screen_test   # LOOP.Y Flow 1.0.17: the screen version: the panel's copy, whole messages after the MIDI, the viewer's pixels
run tzr-pad-drum-ui sh tests/host/tzr_pad_drum_ui_test.sh   # LOOP.Y Flow 1.0.9: a drum pad plays always, records with REC
run tzr-midi-mon python3 tests/host/tzr_midi_mon_test.py   # LOOP.Y Flow 1.0.9: the MIDI monitor's messages and words
run tzr-drum-bar sh tests/host/tzr_drum_bar_test.sh   # LOOP.Y Flow 1.0.9: the drum bar and panel, the MIDI monitor (PNGs)
run tzr-no-break python3 tests/host/tzr_no_break_test.py   # LOOP.Y Flow 1.0.9: BREAK without its engine (X0X_TZR_NO_BREAK)
run tzr-nosound python3 tests/host/tzr_nosound_test.py   # LOOP.Y Flow 1.0.9: the MIDI package with no sound (X0X_TZR_NOSOUND)
run tzr-nosound-ui sh tests/host/tzr_nosound_ui_test.sh   # LOOP.Y Flow 1.0.9: its GLO > MIDI + CLOCK, no AUDIO row
run tzr-no-bt-ui sh tests/host/tzr_no_bt_ui_test.sh   # LOOP.Y Flow 1.0.18: no Bluetooth support for now: GLO has no BLUETOOTH
run apc40-pad-owner python3 tests/apc40_pad_owner_test.py   # CLP-13: the owner-calibrated pad table, the export, the clip pad bytes
run smk-padcal sh -c "$CC -std=c99 -O2 -Wall -Wextra -Werror -Ifirmware/src -o $OUT/smk_padcal_test tests/smk_padcal_test.c && $OUT/smk_padcal_test"   # CLP-79: pad calibration logic
run padcal-view python3 tests/padcal_view_test.py   # CLP-79: selected LCD square boost, entry names; pads unchanged
run smk-padcal-export sh -c "$CC -std=c99 -O2 -Wall -Wextra -Werror -Ifirmware/src -o $OUT/smk_padcal_export_bin tests/smk_padcal_test.c && python3 tests/smk_padcal_export_test.py $OUT/smk_padcal_export_bin"   # CLP-79: export round trip
run smk-padcal-wiring python3 tests/smk_padcal_wiring_test.py   # CLP-79: menu row, keys, knobs, pads, LCD
run pad-placement-doc python3 tests/pad_placement_doc_test.py   # PAD_MAP.md physical pad placement = PADLED_SLOT, SMK_PADMUX
run padcal-flag python3 tests/padcal_flag_test.py   # X0X_DEV_PADCAL: flag 0 (release) has no pad calibration code, flag 1 keeps it
run apc40-lcd565-csv python3 tests/apc40_lcd565_csv_test.py   # CLP-05: the LCD table is plain RGB565 of the Akai CSV, all 128
run apc-palette python3 tests/apc_palette_test.py   # one source, hue order, distinct colours, INLOG replay
run installer-targets python3 tests/make_pages_test.py
run diag-size python3 tests/diag_size_test.py           # a76: ED_DIAG stays in its buffers
run smk-inlog sh -c "$CC -std=c99 -O2 -Wall -Wextra -Werror -Ifirmware/src -o $OUT/smk_inlog_test tests/smk_inlog_test.c && $OUT/smk_inlog_test"   # a76: inbound recorder ring
run ble-central-diag python3 -B tests/ble_central_diag_test.py
if [ "$ASAN_SKIP" = 1 ]; then not_run ble-role-switch "ASan runtime"; else run ble-role-switch sh tests/host/ble_role_switch_test.sh; fi
run inlog-tool python3 tests/inlog_tool_test.py      # a76: ED_INLOG dump text
run smk-pad-inputs python3 tests/smk_pad_inputs_test.py   # read-only sensor snapshot and strict decoder
run smk-clip-ble-notify sh -c "$CC -std=c99 -O2 -Wall -Wextra -Wno-unused-function -Werror -Ifirmware/src -Ifirmware/hal -Ifirmware/src/ble -o $OUT/smk_clip_ble_notify_test tests/smk_clip_ble_notify_test.c && $OUT/smk_clip_ble_notify_test"   # a76: no pad colour while notify is off
run smk-clip-dark sh tests/smk_clip_dark_test.sh   # a76: real clip and pad LED code: dark 10 s after Loopy goes away
run smk-clip-usb-clear sh tests/host/smk_clip_usb_clear_test.sh   # CLP-18: a link end clears only the cells of that link (real usb.c)
run smk-clip-isolation python3 tests/host/smk_clip_isolation_test.py
run smk-clip-knob sh tests/host/smk_clip_knob_test.sh   # clip mode knobs 2-8 send CC 111-117 on channel 16 (LOOP.Y Flow 1.0.12: bank A) on USB and Bluetooth (real usb.c)
run smk-fader-pickup sh tests/host/smk_fader_pickup_test.sh   # fader pickup and input draining across project holds
run smk-clip-wait sh tests/host/smk_clip_wait_test.sh   # CLP-80: the clip screen waits for Loopy Pro (no host: no grid)
run smk-apc40-violet python3 tests/smk_apc40_violet_test.py   # a76: violet, purple and pink clips are not blue
if [ -f build/smk37/x0x.bin ] && [ -f build/smk37/loader/ota.bin ] && [ -n "${AC79_SDK:-}" ]; then
    run smk-package sh -c "python3 tools/fm1pkg_make.py --board smk37 build/smk37/x0x.bin build/smk37/loader/ota.bin $OUT/smk_new.fwsc >/dev/null && \
        python3 tests/smk_pkg_test.py $OUT/smk_new.fwsc"
    run smk-ota-entry sh -c "$CC -DBOARD_SMK37=1 -o $OUT/ota_test_smk tests/ota_test.c && $OUT/ota_test_smk $OUT/smk_new.fwsc"
    for m in 1 2; do                     # the MODEL=elite / mke builds of ota.c
        run smk-ota-entry-model$m sh -c "$CC -DBOARD_SMK37=1 -DT_MODEL=$m -o $OUT/ota_test_smk_m$m tests/ota_test.c && \
            $OUT/ota_test_smk_m$m $OUT/smk_new.fwsc"
    done
    run smk-update-loader sh -c "head -c 200000 build/smk37/x0x.bin > $OUT/old_app.bin && \
        python3 tools/fm1pkg_make.py --board smk37 $OUT/old_app.bin build/smk37/loader/ota.bin $OUT/smk_old.fwsc >/dev/null && \
        $CC -DBOARD_SMK37=1 -o $OUT/ldr_test_smk tests/ldr_test.c && $OUT/ldr_test_smk $OUT/smk_old.fwsc $OUT/smk_new.fwsc"
else
    note "  skip SMK-37 Pro package tests (needs build/smk37 app/loader and AC79_SDK; run ./build.sh --board smk37)"
fi
[ -f build/x0x-smk37.fwsc ] && run smk-build-package python3 tests/smk_pkg_test.py build/x0x-smk37.fwsc
[ -f build/x0x-smk37-elite.fwsc ] && run smk-build-package-elite python3 tests/smk_pkg_test.py build/x0x-smk37-elite.fwsc "SMK-37 Elite_900"
[ -f build/x0x-smk37-mke.fwsc ] && run smk-build-package-mke python3 tests/smk_pkg_test.py build/x0x-smk37-mke.fwsc "MKE-P37_900"
# SMK-37 Bluetooth MIDI: the HCI mailbox, the BLE-MIDI host, the image check, the park handshake (tests/ble_test.c);
# the controller image in a package, Python and JavaScript (tests/ble_pkg_test.py, needs the SMK build)
run ble-sysex-bounds sh -c "$CC -std=c11 -O2 -Wall -Wextra -Werror -Ifirmware/src -o $OUT/ble_sysex_bounds_test tests/host/ble_sysex_bounds_test.c firmware/src/ble/ble_midi_host.c && $OUT/ble_sysex_bounds_test"
run ble sh -c "$CC $W -Ifirmware/hal -Ifirmware/src/ble -o $OUT/ble_test tests/ble_test.c -lpthread && $OUT/ble_test"
run ble-model-identity python3 -B tests/host/ble_identity_test.py
[ -f build/x0x-smk37.fwsc ] && run ble-package python3 tests/ble_pkg_test.py
run upload-images sh -c "python3 tests/host/make_test_loops.py build/test_loops && \
    python3 tools/upload_breaks.py --rate 22050 --nslots 2 --dry-run build/test_upload build/test_loops/loop*.wav && \
    python3 tools/upload_breaks.py --dry-run build/test_upload44 --slot-kb 80,120 build/test_loops/loop*.wav && \
    python3 tools/upload_breaks.py --rate 22050 --slots 3 --slot-kb 80,120,32 --dry-run build/test_upload44s3 build/test_loops/loop1.wav"   # 22.05 kHz (2 x 80), the 44.1 kHz default (80/120), slot 3 (32 KiB)
run upload-tools python3 tests/upload_tools_test.py   # upload_breaks.py on a mocked device; one-shot trim
run builtin-break-output python3 tests/host/test_builtin_break_output.py
run break-pack python3 tests/break_pack_test.py   # optional factory-loop pack: full ADPCM, free tail, C parser
command -v node >/dev/null 2>&1 && run break-pack-web node web/test_break_pack.mjs
command -v node >/dev/null 2>&1 && run breaks-web node web/test_breaks.mjs   # the browser uploader: upload_breaks.py's bytes
command -v node >/dev/null 2>&1 && run breaks-page node web/test_breaks_page.mjs   # the page against a mocked device
command -v node >/dev/null 2>&1 && run project-adoption-identities node --test web/test_project_adoption_identities.mjs
run offline-sequencer node --test web/offline-sequencer/*.test.mjs
run offline-sequencer-browser python3 web/offline-sequencer/f6b-browser.test.py
run offline-touchosc-pack python3 web/offline-sequencer/touchosc/pack.test.py
run offline-touchosc-lua lua5.1 web/offline-sequencer/touchosc/controller.test.lua
command -v node >/dev/null 2>&1 && run projects-web node web/test_projects.mjs   # exact project and sample bundles, transfer and recovery
command -v node >/dev/null 2>&1 && run installer-project-handoff node web/test_installer_project_handoff.mjs
command -v node >/dev/null 2>&1 && run projects-page node web/test_projects_page.mjs   # actual project page handlers against a mocked device
run site-generation-web python3 web/test_site_generation.py   # shared font and immutable catalog/history generation
command -v node >/dev/null 2>&1 && run install-slots-web node web/test_install_slots.mjs   # the installer keeps the slots over a slot map change
command -v node >/dev/null 2>&1 && run installer-backup-selection node web/test_install_backup_selection.mjs   # recheck approval after backup before OTA write
run slot-build-safe python3 -B tests/host/sample_slot_build_safety_test.py tools/fm1_sample_upload.py   # no-clobber pair; owner inspects unidentified files rather than risk foreign deletion
run wav-import-integrity python3 -B tests/host/wav_import_safety_test.py  # reject corrupted WAV before offline slot write; preserve valid PCM/float
run slot-backup python3 tests/x0x_slots_test.py            # tools/x0x_slots.py against a mocked device
run slot-begin-cancel python3 tests/x0x_slots_begin_cancel_test.py  # SMP_BEGIN cancel keeps last-good sample
run smp-begin-cancel sh tests/host/run_smp_begin_cancel.sh          # firmware editor.c: BEGIN alone keeps last-good
run sample-integrity-dispatch sh tests/host/run_sample_integrity_dispatch.sh # actual editor frames, NOR retries/recovery/lifecycle
run slot-backup-durable python3 tests/x0x_slots_durable_backup_test.py   # directory fsync before OTA
run slot-archive-zone python3 tests/x0x_slots_zone_guard_test.py   # CRC-valid malformed slot zones fail before flash writes
run slot-verify-order python3 tests/x0x_slots_verify_order_test.py   # fail closed before a later slot write
run slot-read-reply python3 tests/x0x_slots_read_reply_test.py   # malformed/noncanonical SMP_READ backup framing
run slot-ack-integrity python3 tests/x0x_slots_ack_integrity_test.py   # refuse stale or malformed SMP_WRITE/BEGIN/END/ERASE ACKs
run slot-echo-7bit python3 tests/x0x_slots_echo_7bit_test.py   # refuse aliased non-7-bit sample-slot read/write echoes
run slot-migration-matching python3 tests/x0x_slots_migration_matching_test.py   # safe maximum matching for pre-OTA slot backup restoration
run slot-break-menu-migration python3 tests/x0x_slots_break_menu_migration_test.py   # migration must not reorder LOOP menu (pattern slot_a/slot_b)
run installer-slots python3 tests/install_slots_test.py   # fm1_install.py: backup, install, restore over a slot map change
run installer-restore-status python3 tests/fm1_install_restore_status_test.py   # installed-but-unrestored slots are never a successful install
run installer-ota-finish-ack python3 tests/fm1_install_finish_ack_test.py   # failed FINISH_CHECK/WRITE reply is not completion
run installer-backup-snapshot python3 tests/fm1_install_backup_snapshot_test.py   # refresh migration plan after verified SMP_INFO backup
run installer-ctl python3 tests/install_ctl_test.py       # fm1_install.py: the Bluetooth image read-back (CTL_READ) and its CRC32
run ctl-read-framing python3 tests/ctl_read_framing_test.py  # reject corrupt/overlong Bluetooth controller readback before accepting CRC
run ctl-publish-atomic python3 tests/add_ctl_atomic_test.py   # atomic controller-package publication and failure handling
run rec-held-duration sh tests/host/rec_held_duration_test.sh
run original-stale-release python3 tests/host/test_original_runtime_lost_off.py
run rec-endpoint-lifecycle sh tests/host/rec_endpoint_lifecycle_test.sh
run rec-endpoint-storage sh tests/host/rec_endpoint_storage_test.sh
run rec-nonforward-guard sh tests/host/rec_nonforward_guard_test.sh
# live recording on the whole app (host/x0x_host.c without its script main; needs build/gen from host-build)
# SMK-37 only (owner 2026-10-30: FM-1 is no longer a target). Full generate-only: needs Pillow.
if [ "$PIL_SKIP" = 1 ]; then not_run rec-live-smk Pillow; else
run rec-live-smk sh tests/host/run_rec_live.sh smk37
fi
if [ "$PIL_SKIP" = 1 ]; then not_run ext-midi-rec Pillow; else
run ext-midi-rec-smk sh tests/host/run_ext_midi_rec.sh smk37
fi
if [ "$PIL_SKIP" = 1 ]; then not_run copy-semantics Pillow; else run copy-semantics sh tests/host/copy_semantics_test.sh; fi
if [ "$PIL_SKIP" = 1 ]; then not_run song-actions Pillow; else run song-actions sh tests/host/song_actions_test.sh; fi
if [ "$PIL_SKIP" = 1 ]; then not_run ui-feedback Pillow; else run ui-feedback sh tests/host/ui_feedback_test.sh; fi
run remaining-feature-proof-selftest python3 -B tests/host/remaining_feature_proof_test.py
run home-pattern-glyph sh tests/host/home_pattern_glyph_test.sh
if [ "$PIL_SKIP" = 1 ]; then not_run home-overview Pillow; else run home-overview sh tests/host/home_overview_test.sh; fi
if [ "$PIL_SKIP" = 1 ]; then not_run sound-matrix Pillow; else run sound-matrix sh tests/host/sound_matrix_test.sh; fi
if [ "$PIL_SKIP" = 1 ]; then not_run sound-layout Pillow; else run sound-layout sh tests/host/sound_layout_test.sh; fi
run perf-wheel-motion sh tests/host/perf_wheel_motion_test.sh
run perf-wheel-noise sh tests/host/perf_wheel_noise_test.sh
run control-recompile sh tests/host/control_recompile_test.sh
run chicago-span-hold sh tests/host/chicago_span_hold_test.sh
run fma-exact-identity sh tests/host/fma_exact_identity_test.sh
run audio-stress sh tests/host/audio_stress_test.sh
run synth-param-jump sh tests/host/synth_param_jump_test.sh
run param-write-sources sh tests/host/param_write_sources_test.sh
if [ "$PIL_SKIP" = 1 ]; then not_run chicago-presentation Pillow; else run chicago-presentation sh tests/host/chicago_presentation_test.sh; fi
if [ "$PIL_SKIP" = 1 ]; then not_run chicago-readout Pillow; else run chicago-readout sh tests/host/chicago_readout_test.sh; fi
run ui-drum-glyph sh tests/host/ui_drum_glyph_test.sh
run ui-glyph-polish sh tests/host/ui_glyph_polish_test.sh
run ui-chicago-env-motion sh tests/host/ui_chicago_env_motion_test.sh
if [ "$PIL_SKIP" = 1 ]; then not_run matrix-knob-caption Pillow; else run matrix-knob-caption sh tests/host/matrix_knob_caption_test.sh; fi
if [ "$PIL_SKIP" = 1 ]; then not_run preset-navigation-noop Pillow; else run preset-navigation-noop sh tests/host/preset_navigation_noop_test.sh; fi
if [ "$PIL_SKIP" = 1 ]; then not_run ui-303-entry Pillow; elif [ "$ASAN_SKIP" = 1 ]; then not_run ui-303-entry ASan; else run ui-303-entry sh tests/host/pro_303_entry_crash_test.sh; fi
# When X0X_TESTS selects scenarios alone, host-build is filtered out — build x0x_host here
# (same pattern as perf-scratch) so filtered-alone runs do not fail on a missing binary.
for s in tests/scenarios/*.x0x; do
    n=${s##*/}; n=${n%.x0x}
    if [ "$PIL_SKIP" = 1 ]; then not_run "scenario-$n" Pillow
    else run "scenario-$n" sh -c "(test -x build/host/x0x_host || sh host/build_host.sh) && build/host/x0x_host \"$s\" \"build/scenarios/$n\""; fi
done
# the device scratch (x0x.c): the PERF TEST patterns and the LZ hash table of a save in the same 4 KiB.
# The test must play the same sound as with its own buffers (scenario perfsave: a save just before the test).
# When X0X_TESTS selects only perf-scratch, scenario-perfsave is filtered out — build the
# baseline WAV here so cmp does not depend on a prior full-suite scenario pass.
if [ "$PIL_SKIP" = 1 ]; then not_run "perf-scratch" Pillow; return; fi
run perf-scratch sh -c "(test -x build/host/x0x_host || sh host/build_host.sh) && \
    mkdir -p build/scenarios/perfsave && \
    build/host/x0x_host tests/scenarios/perfsave.x0x build/scenarios/perfsave && \
    X0X_HOST_DEFS='-include $OUT/scratch_defs.h' X0X_HOST_OUT=$OUT/x0x_host_scratch sh host/build_host.sh 2>/dev/null && \
    mkdir -p $OUT/perf-scratch && $OUT/x0x_host_scratch tests/scenarios/perf.x0x $OUT/perf-scratch && \
    $OUT/x0x_host_scratch tests/scenarios/perfsave.x0x $OUT/perf-scratch && \
    cmp $OUT/perf-scratch/perfsave.wav build/scenarios/perfsave/perfsave.wav"
}
if [ "$JOBS" -le 1 ]; then
    tests_body
else
    rm -rf "$RES" "$OUT/iso"; mkdir -p "$RES" "$OUT/iso"
    fifo="$OUT/iso/.jobs"; mkfifo "$fifo"; exec 3<>"$fifo"; rm -f "$fifo"
    i=0; while [ $i -lt "$JOBS" ]; do echo >&3; i=$((i + 1)); done
    for PHASE in W 1 2 3; do      # no wait after W: class W runs beside phase 1, and the wait of phase 1 ends it
        T_SEQ=0
        tests_body
        [ "$PHASE" = W ] || wait
    done
    exec 3>&-
    for f in $(ls "$RES" | grep -v -e '\.fail$' -e '\.time$' | sort); do cat "$RES/$f"; done
    ls "$RES" | grep -q '\.fail$' && FAIL=1
fi
[ $FAIL -eq 0 ] && echo "all tests passed" || echo "TESTS FAILED"
exit $FAIL

