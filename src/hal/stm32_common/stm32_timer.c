/**
 * @file stm32_timer.c
 * @brief Finding, clocking and timing the chip's timers.
 */

/* ==== Application Includes ================================================ */
#include "stm32_timer.h"

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Static Constants ==================================================== */

static const stm32Timer_t kTimers[] = {EMBR_HAL_STM32_TIMERS};

/* ==== Function Implementations ============================================ */

const stm32Timer_t *
embrHalStm32TimerFind
(
    uint8_t id
)
{
    for (size_t i = 0U; i < (sizeof kTimers / sizeof kTimers[0]); ++i)
    {
        if (kTimers[i].id == id)
        {
            return &kTimers[i];
        }
    }
    return NULL;
}

void
embrHalStm32TimerEnableClock
(
    const stm32Timer_t *pTimer
)
{
    SET_BIT(*pTimer->pClockEnable, pTimer->clockMask);
    // Reading it back waits until the clock runs, as ST's macros do.
    (void)READ_BIT(*pTimer->pClockEnable, pTimer->clockMask);
}

uint32_t
embrHalStm32TimerClockHz
(
    const stm32Timer_t *pTimer
)
{
    RCC_ClkInitTypeDef clocks       = {0};
    uint32_t           flashLatency = 0U;
    HAL_RCC_GetClockConfig(&clocks, &flashLatency);
    const uint32_t busHz =
        pTimer->bApb2 ? HAL_RCC_GetPCLK2Freq() : HAL_RCC_GetPCLK1Freq();
    const uint32_t divider =
        pTimer->bApb2 ? clocks.APB2CLKDivider : clocks.APB1CLKDivider;
    // Timers run at twice the bus clock when the bus is divided.
    return (divider == RCC_HCLK_DIV1) ? busHz : (busHz * 2U);
}
