/**
 * @file main_espidf.c
 * @ingroup embr_reference_bootloader
 * @brief The reference bootloader's update mode on the ESP32-P4 reference
 *        board: the ESP-IDF `factory` app.
 *
 * ESP-IDF's 2nd-stage bootloader (with Embr Boot's boot decision,
 * src/boot/port/espidf/idf) already ran embrBootBoot() and starts this app
 * only for update mode; the decision and the mailbox arrive in RTC memory.
 * This app serves the update session over USB CDC and resets when it ends.
 */

/* ==== Library Includes ==================================================== */
#include <embr/boot/contract/info_block.h>
#include <embr/boot/core/bl_session.h>
#include <embr/boot/port/espidf/bootloader.h>
#include <embr/boot/port/espidf/hal.h>
#include <embr/boot/port/espidf/handoff.h>
#include <embr/boot/port/espidf/platform.h>
#include <embr/boot/protocol/bl_protocol.h>
#if defined(EMBR_REF_BOARD_ESP32S3_FEATHER)
#include <embr/reference/esp32s3/board.h>
#include <embr/reference/esp32s3/usb_identity.h>
#else
#include <embr/reference/esp32p4/board.h>
#include <embr/reference/esp32p4/usb_identity.h>
#endif

/* ==== System Includes ===================================================== */
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

/* ==== Build Configuration ================================================= */

#ifndef EMBR_REF_BL_VERSION
#error "EMBR_REF_BL_VERSION must be defined by the build"
#endif

/* ==== Private Variables =================================================== */

static embrBootConfig_t  s_config;
static embrBootSession_t s_session;

/* ==== Entry Point ========================================================= */

void app_main(void);

void
app_main
(
    void
)
{
    static const embrLiteUsbIdentity_t kIdentity = {
        .vid           = EMBR_REF_USB_VID,
        .pid           = EMBR_REF_USB_PID,
        .bcdDevice     = EMBR_REF_USB_BCD_DEVICE,
        .pManufacturer = EMBR_REF_USB_MANUFACTURER_STR,
        .pProduct      = EMBR_REF_USB_PRODUCT_STR,
        .pSerialPrefix = EMBR_REF_USB_SERIAL_PREFIX_STR,
    };
    embrLiteChipWatchdogKick();
    const embrBootBsp_t *pBsp  = embrBootEspidfConfigure(&s_config);
    s_config.bootloaderVersion = EMBR_REF_BL_VERSION;
    s_config.capabilities = EMBR_BOOT_CAP_ED25519 | EMBR_BOOT_CAP_RESUME |
                            EMBR_BOOT_CAP_CONSENT | EMBR_BOOT_CAP_CRASH_REPORT;
    embrLiteChipUid(s_config.uid);
    const embrBootHal_t     *pHal     = embrBootPortHal(pBsp, NULL);
    embrBootEspidfHandoff_t *pHandoff = embrBootEspidfHandoff();

    if (!embrLiteClockInit(&pBsp->clock) ||
        !embrLiteUsbStart(&pBsp->usb, &kIdentity))
    {
        /* Nothing to serve: let the watchdog bring us round again (the
         * mailbox counts the resets). */
        for (;;)
        {
            vTaskDelay(1);
        }
    }
    embrBootSessionInit(
        &s_session, pHal, &s_config, &pHandoff->mailbox, &pHandoff->boot
    );
    uint8_t rx[64];
    for (;;)
    {
        embrLiteChipWatchdogKick();
        const size_t n = embrLiteUsbRead(rx, sizeof(rx));
        if (n > 0U)
        {
            embrBootSessionFeed(&s_session, rx, n);
        }
        if (embrBootSessionPoll(&s_session) == EMBR_BOOT_SESSION_RESET)
        {
            /* Let the last reply leave before the bus goes away. */
            embrLiteClockDelayMs(20U);
            embrLiteUsbStop();
            embrLiteChipReset();
        }
        if (n == 0U)
        {
            /* Idle: let lower-priority tasks (and ESP-IDF's idle) run. */
            vTaskDelay(1);
        }
    }
}
