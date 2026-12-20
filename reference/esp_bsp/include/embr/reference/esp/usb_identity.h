/**
 * @file usb_identity.h
 * @ingroup embr_reference_esp_board
 * @brief The ESP reference bootloader's USB identity: the common strings,
 *        Espressif's vendor ID, and the board's product string and ID
 *        (board_data.h).
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/reference/common/usb_identity.h>
#include <embr/reference/esp/board_data.h>

/** @brief USB vendor ID: Espressif's. */
#define EMBR_REF_USB_VID 0x303AU
