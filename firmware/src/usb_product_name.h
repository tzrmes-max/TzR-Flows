/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <stdint.h>
#include "app/version.h"
#ifndef TZR_NAME                    /* LOOP.Y Flow: as app/tzr_brand.h (this file is also built alone) */
#define TZR_NAME "LOOP.Y Flow"
#endif

/* USB display identity only; OTA model admission and USB VID/PID stay unchanged.
 * LOOP.Y Flow: the keyboard shows as "LOOP.Y Flow 1.0 SMK37 ELITE" (the update loader keeps its name). */
#if !BOARD_SMK37 || (defined(X0X_USB_37PRO) && defined(X0X_USB_37ELITE))
#error USB product name requires an SMK board and unambiguous model
#endif
#if defined(FELUCCA_LOADER)
#ifndef SMK_MODEL
#error SMK_MODEL is required for an SMK loader USB descriptor
#endif
#define X0X_USB_PRODUCT_TEXT u"" SMK_MODEL " Update"
#elif defined(X0X_USB_37ELITE)
#define X0X_USB_PRODUCT_TEXT u"" TZR_NAME " SMK37 ELITE"
#elif defined(X0X_USB_37PRO)
#define X0X_USB_PRODUCT_TEXT u"" TZR_NAME " SMK37 PRO"
#else
#ifndef SMK_MODEL
#error SMK_MODEL is required for an SMK USB descriptor
#endif
/* Direct/MKE builds must not fall back to the legacy non-keyboard name. */
#define X0X_USB_PRODUCT_TEXT u"" TZR_NAME " " SMK_MODEL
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
