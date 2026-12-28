/**
 * @file main_nap.c
 * @brief The test app NAPS: with Embr's HAL it turns the chip off again and again, never
 *        confirms itself, and after #NAPS wake-ups asks for update mode. Each start must be a
 *        wake-up by the time; after any other it stops feeding the watchdog, which uses up its
 *        trials.
 */

/* ==== Library Includes ==================================================== */
#include <embr/boot/contract/mailbox.h>
#include <embr/example/example.h>
#include <embr/hal/power.h>
#include <embr/hal/retained.h>
#include <embr/hal/system.h>
#if defined(ESP_PLATFORM)
#include <embr/boot/app/espidf/app_port.h>
#endif

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Constants =========================================================== */

#if defined(ESP_PLATFORM)
#define NAPS 6U /**< Each start takes the emulator seconds. */
#else
#define NAPS 100U /**< Many more than an app has trials. */
#endif
#define NAP_MS 30U

/* ==== Static Variables ==================================================== */

#if !defined(ESP_PLATFORM)
/** @brief The bootloader's mailbox (embr_boot_app_link(): the top of RAM). */
__attribute__((
    section(".embr_boot_mailbox"),
    used
)) static embrBootMailbox_t s_mailbox;
#endif

/* ==== Forward Declarations ================================================ */

static embrBootMailbox_t *s_getMailbox(void);
static void               s_requireWakeUp(void);

/* ==== Function Implementations ============================================ */

int
main
(
    void
)
{
    embrExampleInit("naps");
    uint32_t naps = 0U;
    if (embrHalRetainedLoad(&naps, sizeof naps))
    {
        s_requireWakeUp();
    }
    embrExamplePrintValue("naps", naps);
    if (naps == NAPS)
    {
        naps                         = 0U;
        embrBootMailbox_t *pMailbox  = s_getMailbox();
        pMailbox->requests          |= EMBR_BOOT_MAILBOX_REQ_ENTER_BOOTLOADER;
        embrBootMailboxSeal(pMailbox);
        embrHalSystemReset();
    }
    ++naps;
    (void)embrHalRetainedSave(&naps, sizeof naps);
    static const embrHalSleepConfig_t kNap = {
        .deepest     = EMBR_HAL_SLEEP_OFF,
        .wakeAfterMs = NAP_MS,
    };
    (void)embrHalSleep(&kNap, NULL);
    embrExampleRequire(false, "it is still on");
    return 0;
}

/* ==== Static Function Implementations ===================================== */

static embrBootMailbox_t *
s_getMailbox
(
    void
)
{
#if defined(ESP_PLATFORM)
    return embrBootAppEspidfMailbox();
#else
    return &s_mailbox;
#endif
}

/** @brief The bootloader ran before, and both know what has happened. */
static void
s_requireWakeUp
(
    void
)
{
    embrHalSleepResult_t result = {0};
    embrExampleRequire(
        embrHalSystemResetCause() == EMBR_HAL_RESET_WAKE,
        "the HAL sees no wake-up"
    );
    embrExampleRequire(
        embrHalSleepLastWake(NULL, &result) &&
            result.wokenBy == EMBR_HAL_WAKE_TIME,
        "not by the time"
    );
    embrExampleRequire(
        s_getMailbox()->resetCause == EMBR_BOOT_RESET_WAKE,
        "the bootloader saw no wake-up"
    );
}
