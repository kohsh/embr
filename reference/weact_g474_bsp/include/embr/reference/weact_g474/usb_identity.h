/**
 * @file usb_identity.h
 * @ingroup embr_reference_weact_g474_board
 * @brief The USB identity of the WeAct G474 reference board's bootloader.
 */
#pragma once

/** @brief USB manufacturer string. */
#define EMBR_REF_USB_MANUFACTURER_STR "Embr"
/** @brief USB product string. */
#define EMBR_REF_USB_PRODUCT_STR "Embr Boot G4 Reference"
/** @brief USB serial prefix, followed by the MCU UID in hex. */
#define EMBR_REF_USB_SERIAL_PREFIX_STR "EMB-"
/** @brief `bcdDevice`: `0xB1` (protocol 1) and the minor version. */
#define EMBR_REF_USB_BCD_DEVICE 0xB100U
/** @brief USB vendor ID: ST's virtual COM port. */
#define EMBR_REF_USB_VID 0x0483U
/** @brief USB product ID: ST's virtual COM port. */
#define EMBR_REF_USB_PID 0x5740U
