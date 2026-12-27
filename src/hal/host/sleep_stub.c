/**
 * @file sleep_stub.c
 * @brief embrHalSleepUntil() on the host: asks again after a millisecond.
 */

/* ==== Application Includes ================================================ */
#include "../irq/sleep.h"

/* ==== Library Includes ==================================================== */
#include <embr/hal/system.h>

/* ==== Function Implementations ============================================ */

bool
embrHalChipSleepUnless
(
    embrHalSleepIsOverFn_t isOver,
    void                  *pCtx
)
{
    if (isOver(pCtx))
    {
        return true;
    }
    embrHalSystemDelayMs(1U);
    return false;
}
