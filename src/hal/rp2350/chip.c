/**
 * @file chip.c
 * @brief Why an RP2350 started, its flash chip's number, and resetting it.
 */

/* ==== Library Includes ==================================================== */
#include <embr/hal/system.h>
#include <hardware/flash.h>
#include <hardware/structs/powman.h>
#include <hardware/structs/watchdog.h>
#include <hardware/sync.h>
#include <hardware/watchdog.h>
#include <pico/platform.h>

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Constants =========================================================== */

#define UNIQUE_ID_BYTES FLASH_UNIQUE_ID_SIZE_BYTES

/* ==== Function Implementations ============================================ */

embrHalResetCause_t
embrHalSystemResetCause
(
    void
)
{
    // The watchdog's register speaks of the last reset only, so it goes first:
    // the other one still says what came before.
    const uint32_t reason = watchdog_hw->reason;
    if ((reason & WATCHDOG_REASON_TIMER_BITS) != 0U)
    {
        return EMBR_HAL_RESET_WATCHDOG;
    }
    if ((reason & WATCHDOG_REASON_FORCE_BITS) != 0U)
    {
        return EMBR_HAL_RESET_SOFTWARE;
    }
    const uint32_t chip = powman_hw->chip_reset;
    if ((chip & POWMAN_CHIP_RESET_HAD_SWCORE_PD_BITS) != 0U)
    {
        return EMBR_HAL_RESET_WAKE;
    }
    if ((chip & (POWMAN_CHIP_RESET_HAD_POR_BITS |
                 POWMAN_CHIP_RESET_HAD_BOR_BITS)) != 0U)
    {
        return EMBR_HAL_RESET_POWER;
    }
    if ((chip & POWMAN_CHIP_RESET_HAD_RUN_LOW_BITS) != 0U)
    {
        return EMBR_HAL_RESET_PIN;
    }
    if ((chip & POWMAN_CHIP_RESET_HAD_HZD_SYS_RESET_REQ_BITS) != 0U)
    {
        return EMBR_HAL_RESET_SOFTWARE;
    }
    return EMBR_HAL_RESET_UNKNOWN;
}

_Noreturn void
embrHalSystemReset
(
    void
)
{
    watchdog_reboot(0U, 0U, 0U);
    for (;;)
    {
        tight_loop_contents();
    }
}

size_t
embrHalSystemUniqueId
(
    uint8_t *pOut,
    size_t   len
)
{
    if (pOut == NULL)
    {
        return 0U;
    }
    uint8_t      id[UNIQUE_ID_BYTES] = {0U};
    const size_t count               = (len < sizeof id) ? len : sizeof id;
    // Asks the flash chip, which can't run code meanwhile.
    const uint32_t saved = save_and_disable_interrupts();
    flash_get_unique_id(id);
    restore_interrupts(saved);
    (void)memcpy(pOut, id, count);
    return count;
}
