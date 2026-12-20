/**
 * @file bootloader_start.c
 * @ingroup embr_boot_port_espidf
 * @brief ESP-IDF's 2nd-stage bootloader with Embr Boot's boot decision: it
 *        replaces ESP-IDF's bootloader `main` component.
 *
 * Every reset: ESP-IDF's hardware set-up, then the mailbox, the button and
 * embrBootBoot(); the mailbox and the decision stay in RTC memory for the
 * app (embrBootEspidfHandoff()). ESP-IDF then loads and starts the app
 * (`ota_0`) for a jump, or the update-mode app (`factory`).
 */

/* ==== Library Includes ==================================================== */
#include <embr/boot/core/bl_boot.h>
#include <embr/boot/port/espidf/bootloader.h>
#include <embr/boot/port/espidf/hal.h>
#include <embr/boot/port/espidf/handoff.h>
#include <embr/boot/port/espidf/platform.h>

/* ==== System Includes ===================================================== */
#include <bootloader_common.h>
#include <bootloader_config.h>
#include <bootloader_init.h>
#include <bootloader_utility.h>
#include <esp_log.h>

/* ==== Private Macros ====================================================== */

/** The app: the first OTA partition (`ota_0`). */
#define EMBR_ESPIDF_APP_INDEX 0

/* ==== Private Variables =================================================== */

static const char      *TAG = "embr";
static embrBootConfig_t s_config;

/* ==== Entry Point ========================================================= */

void __attribute__((noreturn)) call_start_cpu0(void);

void __attribute__((noreturn))
call_start_cpu0
(
    void
)
{
    if (bootloader_init() != ESP_OK)
    {
        bootloader_reset();
    }
    /* Re-arm the RTC watchdog bootloader_init() started as a system reset,
     * as Embr Boot's other ports arm theirs: nothing in the decision needs
     * the RTC domain reset ESP-IDF chose. The app's clock setup re-arms it
     * with ESP-IDF's own action; either way the app feeds it and the reset
     * counts as a watchdog reset (embrLiteChipTakeResetCause()). */
    embrLiteChipWatchdogStart(CONFIG_BOOTLOADER_WDT_TIME_MS);
    embrLiteClockStartAtReset();
    /* ESP-IDF zeroes the whole retain memory, the custom area with the
     * handoff included, when its CRC is invalid (first boot, power loss).
     * Settle that now, before the mailbox is read and the decision written,
     * so loading the image below finds it valid. Counting this boot (true)
     * matters: over all-zero memory the CRC is 0xFFFFFFFF, which ESP-IDF
     * never takes as valid, and the counter makes the bytes non-zero. */
    bootloader_common_update_rtc_retain_mem(NULL, true);

    const embrBootBsp_t     *pBsp     = embrBootEspidfConfigure(&s_config);
    const embrBootHal_t     *pHal     = embrBootPortHal(pBsp, NULL);
    embrBootEspidfHandoff_t *pHandoff = embrBootEspidfHandoff();

    embrBootMailboxOnReset(&pHandoff->mailbox, embrLiteChipTakeResetCause());
    embrLiteButtonInit(&pBsp->button);
    const bool bHeld = embrBootButtonHeld(pHal, &s_config);
    embrBootBoot(pHal, &s_config, &pHandoff->mailbox, bHeld, &pHandoff->boot);
    embrLiteButtonRelease(&pBsp->button);

    bootloader_state_t bs = {0};
    if (!bootloader_utility_load_partition_table(&bs))
    {
        ESP_LOGE(TAG, "no partition table");
        bootloader_reset();
    }
    if (pHandoff->boot.action == EMBR_BOOT_BOOT_JUMP)
    {
        ESP_LOGI(TAG, "app");
        bootloader_utility_load_boot_image(&bs, EMBR_ESPIDF_APP_INDEX);
    }
    else
    {
        ESP_LOGI(TAG, "update mode (reason %d)", (int)pHandoff->boot.reason);
        bootloader_utility_load_boot_image(&bs, FACTORY_INDEX);
    }
}
