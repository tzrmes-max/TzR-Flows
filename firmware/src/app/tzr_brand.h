/* SPDX-License-Identifier: GPL-3.0-only */
/* LOOP.Y Flow By TzR Flows: the names the user sees (boot screen, USB, Bluetooth, ABOUT).
 * The package identity (SMK_MODEL, the loader and the update record) does not change, so the
 * installer and M-Flasher still match the unit. Based on DnBOX, X0X and Felucca (see LICENSING.md). */
#pragma once

#ifndef TZR_NAME
#define TZR_NAME "LOOP.Y Flow"
#endif
#ifndef TZR_BY
#define TZR_BY "By TzR Flows"
#endif
#ifndef TZR_USB_NAME
#define TZR_USB_NAME "LOOP.Y"               /* 1.0.21: the keyboard's USB name, short (usb_product_name.h) */
#endif
#ifndef TZR_VERSION
#define TZR_VERSION "1.0.21"
#endif
/* The version as the keyboard shows it (the boot screen, ABOUT). SCRNCAST, the screen version, adds SC (screen cast)
 * next to it; the viewer's HELLO carries TZR_VERSION alone. */
#ifndef TZR_VERSION_SHOWN
#if X0X_TZR_SCREEN
#define TZR_VERSION_SHOWN TZR_VERSION " SC"
#else
#define TZR_VERSION_SHOWN TZR_VERSION
#endif
#endif
#ifndef TZR_MODEL
#if defined(X0X_USB_37PRO)
#define TZR_MODEL "SMK37 PRO"
#else
#define TZR_MODEL "SMK37 ELITE"
#endif
#endif

/* LOOP.Y Flow 1.0.9's screens, each with its switch (1: in, the default). The app's code area is almost full: the
 * build script tries them all, and leaves out first the MIDI monitor, then the drum screen's bar and panel, then the
 * MIDI lines, until the firmware fits (out/v3_tail.sh). */
#ifndef X0X_TZR_MON
#define X0X_TZR_MON 1                    /* GLO > MIDI + CLOCK > MIDI MONITOR (ui.c) */
#endif
#ifndef X0X_TZR_DRUMUI
#define X0X_TZR_DRUMUI 1                 /* the drum screen's bar and panel in the Loopy screen's style (ui.c) */
#endif
#ifndef X0X_TZR_MIDILINE
#define X0X_TZR_MIDILINE 1               /* the MIDI OUT line of the Loopy and drum panels (main_fm1.c, ui.c) */
#endif
#define TZR_MON_ON (X0X_TZR_MON || X0X_TZR_MIDILINE)   /* the last messages, for them (ui.c tzr_mon) */
/* LOOP.Y Flow 1.0.9 (TZR-SND-00): 1 is the MIDI package with no sound at all (the build script's choice). The
 * engine makes no sound and its sound code is not in the image (app/engine.c); GLO > MIDI + CLOCK has no AUDIO
 * row, and the drum parts are always DRUM MACHINE and DRUM MACHINE 2 (ui.c tzr_audio). */
#ifndef X0X_TZR_NOSOUND
#define X0X_TZR_NOSOUND 0
#endif
/* LOOP.Y Flow 1.0.9 (TZR-BRK-01): 1 shows the drum machine and the second one, for MIDI, and not BREAK, the third
 * (ui.c TZR_NPOS: the parts in their order with BREAK last, which no list, lane, strip, key or knob reaches). The
 * MIDI package with no sound sets it; its steps and settings stay in the project. */
#ifndef X0X_TZR_HIDE_BREAK
#define X0X_TZR_HIDE_BREAK X0X_TZR_NOSOUND
#endif
/* LOOP.Y Flow 1.0.10 (TZR-BAS-01, owner 16.12.2026): 1 shows the two drum machines only: the bass parts (CHICAGO and
 * MIAMI) are not shown either (ui.c TZR_NPOS 2: no list, lane, strip, key, knob or fader reaches them) and play and
 * send nothing, as a part set OFF (seq/sequencer.h SEQ_PART_HIDDEN). The MIDI package with no sound sets it; their
 * patterns and settings stay in the project. */
#ifndef X0X_TZR_HIDE_BASS
#define X0X_TZR_HIDE_BASS X0X_TZR_NOSOUND
#endif
/* LOOP.Y Flow 1.0.18 (owner 22.12.2026: no Bluetooth support for now): 1 leaves Bluetooth out of what the keyboard
 * shows. GLO has no BLUETOOTH section (ui.c global_index), and the Loopy waiting screen says OVER USB. The packages
 * carry no Bluetooth controller (tools/add_ctl.py --remove), so Bluetooth never starts (src/ble.c); its settings stay
 * in the project. The build script sets it for every package. */
#ifndef X0X_TZR_NO_BT
#define X0X_TZR_NO_BT 0
#endif
