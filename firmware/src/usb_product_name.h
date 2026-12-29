/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <stdint.h>
#include "app/version.h"
#ifndef TZR_NAME                    /* LOOP.Y Flow: as app/tzr_brand.h (this file is also built alone) */
#define TZR_NAME "LOOP.Y Flow"
#endif
#ifndef TZR_USB_NAME                /* LOOP.Y Flow 1.0.21: the keyboard's USB name (as app/tzr_brand.h) */
#define TZR_USB_NAME "LOOP.Y"
#endif

/* USB display identity only; OTA model admission stays unchanged.
 * LOOP.Y Flow 1.0.21 (29.12.2026, the owner's request): the keyboard's USB name is "LOOP.Y" (1.0.20: "LOOP.Y Flow
 * SMK37 ELITE"). An iPad names a port "<device> <port>", unless the port's name starts with the device's: its ports
 * now show as LOOP.Y Control, LOOP.Y Drums and LOOP.Y Screen alone. Loopy's mixer shows about the first 11 letters
 * of a port's name, and showed LOOP.Y FLOW on all three strips. M-Flasher finds a running unit by a model word in
 * its name (smk37 and the like), so it no longer finds LOOP.Y Flow: its update mode is by the keys (OCT- and OCT+,
 * 5 s). The update loader keeps its name ("SMK-37 Elite Update"), which M-Flasher finds. */
#if !BOARD_SMK37 || (defined(X0X_USB_37PRO) && defined(X0X_USB_37ELITE))
#error USB product name requires an SMK board and unambiguous model
#endif
#if defined(FELUCCA_LOADER)
#ifndef SMK_MODEL
#error SMK_MODEL is required for an SMK loader USB descriptor
#endif
#define X0X_USB_PRODUCT_TEXT u"" SMK_MODEL " Update"
#elif defined(X0X_USB_37ELITE) || defined(X0X_USB_37PRO)
#define X0X_USB_PRODUCT_TEXT u"" TZR_USB_NAME
#else
#ifndef SMK_MODEL
#error SMK_MODEL is required for an SMK USB descriptor
#endif
/* Direct/MKE builds must not fall back to the legacy non-keyboard name. */
#define X0X_USB_PRODUCT_TEXT u"" TZR_USB_NAME
#endif

enum { X0X_USB_PRODUCT_CHARS = sizeof(X0X_USB_PRODUCT_TEXT) / sizeof(uint16_t) - 1u };
_Static_assert(sizeof(uint16_t) == 2u, "USB strings use 16-bit UTF-16 code units");
_Static_assert(2u + 2u * X0X_USB_PRODUCT_CHARS <= 255u,
               "USB product name exceeds the USB string descriptor length limit");
static const struct {
    uint8_t length;
    uint8_t type;
    uint16_t text[X0X_USB_PRODUCT_CHARS];
} STR2 = {2u + 2u * X0X_USB_PRODUCT_CHARS, 3u, X0X_USB_PRODUCT_TEXT};
_Static_assert(sizeof STR2 == 2u + 2u * X0X_USB_PRODUCT_CHARS,
               "USB product descriptor must not contain padding");
