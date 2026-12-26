/**
 * @file watchdog.c
 * @brief The RP2350's watchdog, on a 1 MHz tick.
 */

/* ==== Library Includes ==================================================== */
#include <embr/hal/watchdog.h>
#include <hardware/watchdog.h>

/* ==== Constants =========================================================== */

/** @brief 24 bits of microseconds. */
#define MAX_MS 16777U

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
    watchdog_enable(timeoutMs, true); // Stopped while a debugger halts the CPU
    return EMBR_HAL_OK;
}

void
embrHalWatchdogKick
(
    void
)
{
    watchdog_update();
}
