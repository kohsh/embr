/**
 * @file watchdog.c
 * @brief The ESP32s' RTC watchdog, which resets the whole chip. ESP-IDF's own watchdogs, on its tasks and interrupts, are apart from it.
 */

/* ==== Library Includes ==================================================== */
#include <embr/hal/watchdog.h>
#include <hal/wdt_hal.h>
#include <soc/rtc.h>

/* ==== Standard Library Includes =========================================== */
#include <stdint.h>

/* ==== Constants =========================================================== */

/** @brief Far from what its 32 bits hold at 150 kHz. */
#define MAX_MS 3600000U

/* ==== Function Implementations ============================================ */

uint32_t
embrHalWatchdogMaxMs
(
    void
)
{
    return MAX_MS;
}

embrHalStatus_t
embrHalWatchdogStart
(
    uint32_t timeoutMs
)
{
    if (timeoutMs == 0U || timeoutMs > MAX_MS)
    {
        return EMBR_HAL_INVALID;
    }
    const uint32_t ticks =
        (uint32_t)((((uint64_t)timeoutMs * rtc_clk_slow_freq_get_hz()) + 999U) /
                   1000U);
    wdt_hal_context_t watchdog = RWDT_HAL_CONTEXT_DEFAULT();
    wdt_hal_write_protect_disable(&watchdog);
    wdt_hal_disable(&watchdog);
    wdt_hal_config_stage(
        &watchdog, WDT_STAGE0, ticks, WDT_STAGE_ACTION_RESET_SYSTEM
    );
    wdt_hal_enable(&watchdog);
    wdt_hal_feed(&watchdog);
    wdt_hal_write_protect_enable(&watchdog);
    return EMBR_HAL_OK;
}

void
embrHalWatchdogKick
(
    void
)
{
    wdt_hal_context_t watchdog = RWDT_HAL_CONTEXT_DEFAULT();
    wdt_hal_write_protect_disable(&watchdog);
    wdt_hal_feed(&watchdog);
    wdt_hal_write_protect_enable(&watchdog);
}
