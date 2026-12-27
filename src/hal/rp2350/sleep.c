/**
 * @file sleep.c
 * @brief Stops the RP2350's core, either kind: WFI also ends for an interrupt that is off.
 */

/* ==== Application Includes ================================================ */
#include "../irq/sleep.h"

/* ==== Library Includes ==================================================== */
#include <hardware/sync.h>

/* ==== Function Implementations ============================================ */

bool
embrHalChipSleepUnless
(
    embrHalSleepIsOverFn_t isOver,
    void                  *pCtx
)
{
    const uint32_t state = save_and_disable_interrupts();
    const bool     bOver = isOver(pCtx);
    if (!bOver)
    {
        __dsb();
        __wfi();
    }
    restore_interrupts(state);
    return bOver;
}
