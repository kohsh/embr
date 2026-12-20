/**
 * @file usb_identity.h
 * @ingroup embr_reference_common
 * @brief The USB identity every reference bootloader shares; each board's
 *        `usb_identity.h` adds its product string, vendor ID and product ID.
 *
 * A product picks its own strings, so its host tools tell its bootloader
 * apart from its application and from other products.
 */
#pragma once

/** @brief USB manufacturer string. */
#define EMBR_REF_USB_MANUFACTURER_STR "Embr"
/** @brief USB serial prefix, followed by the MCU UID in hex. */
#define EMBR_REF_USB_SERIAL_PREFIX_STR "EMB-"
/** @brief `bcdDevice`: `0xB1` (protocol 1) and the minor version. */
#define EMBR_REF_USB_BCD_DEVICE 0xB100U
