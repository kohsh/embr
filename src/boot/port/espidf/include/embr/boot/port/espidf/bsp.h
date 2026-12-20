/**
 * @file bsp.h
 * @ingroup embr_boot_port_espidf
 * @brief The board support package Embr Boot links in on ESP-IDF.
 *
 * @defgroup embr_boot_port_espidf Embr Boot Port: ESP-IDF (C11 firmware)
 * @brief Embr Boot's core on ESP-IDF (ESP32-P4, ESP32-S3): the boot decision
 *        in ESP-IDF's 2nd-stage bootloader, update mode in the factory app,
 *        SPI flash through ESP-IDF, the RTC watchdog, and USB CDC on the
 *        DWC2 OTG controller.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/boot/core/bl_layout.h>
#include <embr/boot/port/espidf/types.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/**
 * @brief Everything the ESP-IDF port needs to know about a board.
 *
 * Layout addresses are flash offsets (the slot is not mapped linearly).
 *
 * @since boot_port_espidf 1.0.0
 */
typedef struct embrBootEspidfBsp
{
    /** @brief The flash map: the port erases and programs only the state sector and slot. */
    const embrBootLayout_t *pLayout;
    /** @brief The update-mode clock. */
    embrLiteClock_t clock;
    /** @brief The update button. */
    embrLiteButton_t button;
    /** @brief The USB controller. */
    embrLiteUsb_t usb;
} embrBootBsp_t;

#ifdef __cplusplus
}
#endif
