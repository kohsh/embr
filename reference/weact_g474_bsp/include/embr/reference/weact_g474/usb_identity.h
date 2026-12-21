/**
 * @file usb_identity.h
 * @ingroup embr_reference_weact_g474_board
 * @brief The USB identity of the STM32G474CE reference board's bootloader:
 *        the common strings, and its product string and ST's virtual COM
 *        port IDs.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/reference/common/usb_identity.h>

/** @brief USB product string. */
#define EMBR_REF_USB_PRODUCT_STR "Embr Boot G4 Reference"
/** @brief USB vendor ID: ST's virtual COM port. */
#define EMBR_REF_USB_VID 0x0483U
/** @brief USB product ID: ST's virtual COM port. */
#define EMBR_REF_USB_PID 0x5740U
