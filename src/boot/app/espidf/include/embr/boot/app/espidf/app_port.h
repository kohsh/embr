/**
 * @file app_port.h
 * @ingroup embr_boot_app_espidf
 * @brief #embrBootAppPort_t for ESP-IDF apps started by Embr Boot's ESP-IDF
 *        2nd-stage bootloader.
 *
 * @defgroup embr_boot_app_espidf Embr Boot App Port: ESP-IDF (C11 firmware)
 * @brief The app's side of Embr Boot on ESP-IDF: flash through
 *        bootloader_support (offsets, not addresses), the RTC watchdog, the
 *        mailbox in the bootloader's RTC handoff, the bootloader's info block
 *        from its flash partition, and fault recording on panics.
 */
#pragma once

/* ==== Application Includes ================================================ */
#include <embr/boot/app/boot_app.h>

/* ==== Standard Library Includes =========================================== */
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Public Function Declarations ======================================== */

/**
 * @brief The port: addresses are flash offsets; the vector table is the
 *        running app partition's offset (the slot body).
 * @since boot_app_espidf 1.0.0
 */
const embrBootAppPort_t *embrBootAppEspidfPort(void);

/**
 * @brief The mailbox in the bootloader's RTC handoff (for
 *        embrBootAppConfig_t::pMailbox).
 * @since boot_app_espidf 1.0.0
 */
embrBootMailbox_t *embrBootAppEspidfMailbox(void);

/**
 * @brief The bootloader's info block, read once from flash offset
 *        @p address (for embrBootAppConfig_t::pInfoBlock).
 * @since boot_app_espidf 1.0.0
 */
const embrBootInfoBlock_t *embrBootAppEspidfInfoBlock(uint32_t address);

#ifdef __cplusplus
}
#endif
