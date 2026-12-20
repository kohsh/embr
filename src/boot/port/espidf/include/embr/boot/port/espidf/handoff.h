/**
 * @file handoff.h
 * @ingroup embr_boot_port_espidf
 * @brief What ESP-IDF's 2nd-stage bootloader hands the app it starts: the
 *        mailbox and the boot decision, in RTC FAST memory that survives
 *        every reset but power loss.
 *
 * The area is ESP-IDF's custom reserved RTC memory
 * (`CONFIG_BOOTLOADER_CUSTOM_RESERVE_RTC`, at least
 * #EMBR_BOOT_ESPIDF_HANDOFF_SIZE bytes), at the same address in the
 * bootloader and every app.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/boot/contract/mailbox.h>
#include <embr/boot/core/bl_boot.h>

/* ==== Standard Library Includes =========================================== */
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/**
 * @brief The bootloader-to-app handoff.
 * @since boot_port_espidf 1.0.0
 */
typedef struct embrBootEspidfHandoff
{
    /** @brief The mailbox (embrBootMailbox_t's own seal guards it). */
    embrBootMailbox_t mailbox;
    /** @brief The last boot decision, for the update-mode app. */
    embrBootBootResult_t boot;
} embrBootEspidfHandoff_t;

/* ==== Defines ============================================================= */

/**
 * @brief The RTC memory the handoff needs
 *        (`CONFIG_BOOTLOADER_CUSTOM_RESERVE_RTC_SIZE` at least this).
 * @since boot_port_espidf 1.0.0
 */
#define EMBR_BOOT_ESPIDF_HANDOFF_SIZE (sizeof(embrBootEspidfHandoff_t))

/* ==== Public Function Declarations ======================================== */

/**
 * @brief The handoff in RTC memory, in the bootloader or an app.
 * @since boot_port_espidf 1.0.0
 */
embrBootEspidfHandoff_t *embrBootEspidfHandoff(void);

#ifdef __cplusplus
}
#endif
