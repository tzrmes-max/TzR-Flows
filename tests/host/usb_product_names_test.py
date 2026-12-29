#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Exercise the real UTF-16 USB product descriptor and exact model build flags."""
import importlib.util
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TOOLS = ROOT / "tools"
sys.path.insert(0, str(TOOLS))
spec = importlib.util.spec_from_file_location("x0x_usb_build", TOOLS / "build.py")
build = importlib.util.module_from_spec(spec)
spec.loader.exec_module(build)

HARNESS = r'''
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "usb_product_name.h"
#ifndef EXPECTED
#error EXPECTED is required
#endif
int main(void)
{
    const uint8_t *desc = (const uint8_t *)&STR2;
    const char *name = EXPECTED;
    size_t n = strlen(name), i;
    if (sizeof STR2 != 2u + 2u * n || desc[0] != sizeof STR2 || desc[1] != 3u)
        return 1;
    for (i = 0; i < n; i++)
        if (desc[2u + 2u * i] != (uint8_t)name[i] || desc[3u + 2u * i])
            return 2;
    printf("PASS USB descriptor: %s (%u bytes)\\n", name, desc[0]);
    return 0;
}
'''


def compile_one(source, dest, model, version=None, expected=None):
    args = ["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-DBOARD_SMK37=1",
            f"-DX0X_USB_37{model.upper()}=1", "-Ifirmware/src"]
    if version is not None:
        args.append(f'-DX0X_VERSION="{version}"')
    if expected is not None:
        args.append(f'-DEXPECTED="{expected}"')
    args.extend([str(source), "-o", str(dest)])
    return subprocess.run(args, cwd=ROOT, capture_output=True, text=True)


def mflasher_recognizes(name):
    # jvitkauskas/m-flasher v0.11.0 src/midi.rs NAMES/unit_of.
    # This is discovery only; OTA model admission must still verify identity.
    return any(token in name.lower() for token in
               ("fm-1", "fm1", "minifm", "smk-37", "smk37", "felucca"))


def main():
    assert not mflasher_recognizes("DnBOX 0.0.26 37PRO")
    assert not mflasher_recognizes("DnBOX 0.0.26 37ELITE")
    assert build.usb_product_define("smk37", "pro") == "-DX0X_USB_37PRO=1"
    assert build.usb_product_define("smk37", "elite") == "-DX0X_USB_37ELITE=1"
    assert build.usb_product_define("smk37", "mke") is None
    assert build.usb_product_define("fm1", "pro") is None

    with tempfile.TemporaryDirectory(prefix="x0x-usb-names-") as tmp:
        source, binary = Path(tmp) / "check.c", Path(tmp) / "check"
        source.write_text(HARNESS, encoding="utf-8")
        for model in ("pro", "elite"):
            for version in (None, "0.1.3", "99.99.99"):
                label = version if version is not None else "DEV"
                expected = "LOOP.Y"   # LOOP.Y Flow 1.0.21: short, so each port shows by its own name
                result = compile_one(source, binary, model, version, expected)
                assert result.returncode == 0, result.stderr
                result = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True)
                assert result.returncode == 0, result.stdout + result.stderr
                assert expected in result.stdout, result.stdout
                # M-Flasher v0.11 discovers USB MIDI units by a model token
                # in the OS port name (src/midi.rs NAMES/unit_of), not SysEx.
                # LOOP.Y Flow 1.0.21: the running app is no longer one of them
                # (its update mode is by the keys); the update loader is.
                assert not mflasher_recognizes(expected)
                assert "fm-1" not in expected.lower()
                print(result.stdout.strip())
        # Compile the real descriptor without the optional display flags. These
        # direct/MKE build paths previously fell through to the FM-1 descriptor.
        for model in ("SMK-37 Pro", "SMK-37 Elite", "MKE-P37"):
            expected = "LOOP.Y"
            args = ["cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                    "-DBOARD_SMK37=1", f'-DSMK_MODEL="{model}"',
                    f'-DEXPECTED="{expected}"', "-Ifirmware/src", str(source), "-o", str(binary)]
            result = subprocess.run(args, cwd=ROOT, capture_output=True, text=True)
            assert result.returncode == 0, result.stderr
            result = subprocess.run([str(binary)], capture_output=True, text=True)
            assert result.returncode == 0, result.stdout + result.stderr
            print(result.stdout.strip())
        for model in ("SMK-37 Pro", "SMK-37 Elite", "MKE-P37"):
            expected = model + " Update"
            assert mflasher_recognizes(expected) or model == "MKE-P37"   # M-Flasher finds the SMK loaders
            result = subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                                     "-DBOARD_SMK37=1", "-DFELUCCA_LOADER=1", f'-DSMK_MODEL="{model}"',
                                     f'-DEXPECTED="{expected}"', "-Ifirmware/src", str(source), "-o", str(binary)],
                                    cwd=ROOT, capture_output=True, text=True)
            assert result.returncode == 0, result.stderr
            result = subprocess.run([str(binary)], capture_output=True, text=True)
            assert result.returncode == 0, result.stdout + result.stderr
            print(result.stdout.strip())
        # Exercise the actual fallback OTA definition rather than a duplicate.
        x0x = (ROOT / "firmware/src/x0x.c").read_text()
        start = x0x.index("#ifndef FELUCCA_ID")
        stop = x0x.index('#include "usb.c"', start)
        ota = Path(tmp) / "ota.c"
        ota.write_text('#include <stdio.h>\n' + x0x[start:stop] +
                       '\nint main(void) { puts(FELUCCA_ID); return 0; }\n')
        for model in ("SMK-37 Pro", "SMK-37 Elite", "MKE-P37"):
            result = subprocess.run(["cc", "-DBOARD_SMK37=1", f'-DSMK_MODEL="{model}"',
                                     str(ota), "-o", str(binary)], capture_output=True, text=True)
            assert result.returncode == 0, result.stderr
            result = subprocess.run([str(binary)], capture_output=True, text=True)
            assert result.returncode == 0 and result.stdout.strip() == model + "_900", result.stdout
            print("PASS fallback OTA identity: " + result.stdout.strip())
        for defines in (["-DBOARD_SMK37=0", "-DX0X_USB_37PRO=1"],
                        ["-DBOARD_SMK37=1", "-DX0X_USB_37PRO=1", "-DX0X_USB_37ELITE=1"],
                        ["-DBOARD_SMK37=1"]):
            result = subprocess.run(["cc", "-std=c11", *defines, '-DEXPECTED="invalid"',
                                     "-Ifirmware/src", str(source), "-o", str(binary)],
                                    cwd=ROOT, capture_output=True, text=True)
            assert result.returncode != 0, "invalid board/model flags were accepted"
        print("PASS non-SMK, conflicting and missing model definitions rejected")
        too_long = "1" * 127   # 2 + 2 * 127 > 255 (1.0.21: the USB name alone, without the model)
        args = ["cc", "-std=c11", "-DBOARD_SMK37=1", "-DX0X_USB_37ELITE=1", f'-DTZR_USB_NAME="{too_long}"',
                '-DEXPECTED="x"', "-Ifirmware/src", str(source), "-o", str(binary)]
        result = subprocess.run(args, cwd=ROOT, capture_output=True, text=True)   # LOOP.Y Flow: a long USB name
        assert result.returncode != 0 and "USB product name exceeds" in result.stderr, result.stderr
        print("PASS oversized USB product name rejected at compile time")

    usb = (ROOT / "firmware/src/usb.c").read_text(encoding="utf-8")
    assert '#elif BOARD_SMK37\n#include "usb_product_name.h"' in usb
    assert '#if defined(FELUCCA_LOADER) && BOARD_SMK37\n#include "usb_product_name.h"' in usb
    assert '*d = (const uint8_t *)&STR2;' in usb
    assert '0x09, 0x12, FELUCCA_USB_PID & 0xFF' in usb  # existing VID/PID unchanged
    # LOOP.Y Flow: its own PID (1.0.16: 0x3737, for the public release), so an iPad shows its names and two ports,
    # not a cached "X0X FM-1". 1.0.21, for its new USB name: 0x3738, and the screen version (three ports) 0x0005.
    assert "#if BOARD_SMK37 && X0X_SEQ_PORT" in usb and "#define FELUCCA_USB_PID 0x3738" in usb
    assert "#if BOARD_SMK37 && X0X_SEQ_PORT && TZR_SCR_PORT" in usb and "#define FELUCCA_USB_PID 0x0005" in usb
    assert "#define FELUCCA_USB_PID 0x0001   /* the update loader is 0x0002 */" in usb      # DnBOX's builds keep 0x0001
    assert "#define FELUCCA_USB_PID 0x0002" in (ROOT / "firmware/loader/loader.c").read_text()   # the loader keeps 0x0002
    assert "'F', 0, 'e', 0, 'l', 0, 'u'" in usb  # loader name unchanged
    print("PASS USB wiring, unchanged VID/PID and legacy non-SMK loader descriptor")


if __name__ == "__main__":
    main()
