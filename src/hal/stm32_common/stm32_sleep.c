/**
 * @file stm32_sleep.c
 * @brief Stops the STM32's core: WFI also ends for an interrupt that is off by PRIMASK.
 */

/* ==== Application Includes ================================================ */
#include "../irq/sleep.h"
#include "stm32_family.h"

/* ==== Function Implementations ============================================ */

bool
embrHalChipSleepUnless
(
    embrHalSleepIsOverFn_t isOver,
    void                  *pCtx
)
{
    const uint32_t primask = __get_PRIMASK();
    __disable_irq();
    const bool bOver = isOver(pCtx);
    if (!bOver)
    {
        __DSB();
        __WFI();
    }
    __set_PRIMASK(primask);
    __ISB(); // The interrupt runs before anything after this
    return bOver;
}
