/**
 * @file stm32_watchdog.c
 * @brief The independent watchdog (IWDG), on its own clock of nominally 32 kHz.
 */

/* ==== Application Includes ================================================ */
#include "../irq/sleep_hold.h"
#include "stm32_family.h"

/* ==== Library Includes ==================================================== */
#include <embr/hal/watchdog.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>

/* ==== Constants =========================================================== */

#define KEY_START  0xCCCCU
#define KEY_ACCESS 0x5555U
#define KEY_KICK   0xAAAAU

#define CLOCK_HZ       32000U
#define MAX_COUNTS     0x1000U /**< The reload register has 12 bits. */
#define MAX_PRESCALER  256U
#define SYNC_MAX_LOOPS 1000000U

/* ==== Forward Declarations ================================================ */

static bool s_waitSynced(void);

/* ==== Function Implementations ============================================ */

uint32_t
embrHalWatchdogMaxMs
(
    void
)
{
    return (MAX_COUNTS * MAX_PRESCALER) / (CLOCK_HZ / 1000U);
}

embrHalStatus_t
embrHalWatchdogStart
(
    uint32_t timeoutMs
)
{
    if (timeoutMs == 0U || timeoutMs > embrHalWatchdogMaxMs())
    {
        return EMBR_HAL_INVALID;
    }
    // Prescalers are 4, 8, ... 256, as 0, 1, ... 6. The smallest that reaches.
    const uint32_t ticks   = timeoutMs * (CLOCK_HZ / 1000U);
    uint32_t       code    = 0U;
    uint32_t       divider = 4U;
    while ((ticks + divider - 1U) / divider > MAX_COUNTS)
    {
        divider *= 2U;
        ++code;
    }
    embrHalSleepWatchdogOn = true;
    IWDG->KR = KEY_START; // Turns its clock on, which the registers need
    IWDG->KR = KEY_ACCESS;
    if (!s_waitSynced())
    {
        return EMBR_HAL_TIMEOUT;
    }
    IWDG->PR  = code;
    IWDG->RLR = ((ticks + divider - 1U) / divider) - 1U;
    if (!s_waitSynced())
    {
        return EMBR_HAL_TIMEOUT;
    }
    IWDG->KR = KEY_KICK;
    return EMBR_HAL_OK;
}

void
embrHalWatchdogKick
(
    void
)
{
    IWDG->KR = KEY_KICK;
}

/* ==== Static Function Implementations ===================================== */

/** @brief Waits until the watchdog's clock has taken over what was written. */
static bool
s_waitSynced
(
    void
)
{
    for (uint32_t i = 0U; i < SYNC_MAX_LOOPS; ++i)
    {
        if ((IWDG->SR & (IWDG_SR_PVU | IWDG_SR_RVU)) == 0U)
        {
            return true;
        }
    }
    return false;
}
