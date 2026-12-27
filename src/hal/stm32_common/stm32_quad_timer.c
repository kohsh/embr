/**
 * @file stm32_quad_timer.c
 * @brief STM32 hardware quadrature timer HAL implementation (opaque handle,
 *        zero globals).
 */

/* ==== Application Includes ================================================ */
#include "../irq/chip.h"
#include "../irq/sleep_hold.h"
#include "stm32_pin.h"
#include "stm32_timer.h"

#include <embr/hal/quad_timer.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Internal Types ====================================================== */

typedef struct stm32QuadTimer
{
    TIM_HandleTypeDef htim;
    bool bHoldsClocks; /**< It misses what turns while they stop. */
} stm32QuadTimer_t;

_Static_assert(
    sizeof(stm32QuadTimer_t) <= EMBR_HAL_QUAD_TIMER_STORAGE_SIZE,
    "EMBR_HAL_QUAD_TIMER_STORAGE_SIZE is too small"
);
_Static_assert(
    _Alignof(stm32QuadTimer_t) <= 8U,
    "stm32QuadTimer_t alignment exceeds storage alignment"
);
_Static_assert(
    (offsetof(embrHalQuadTimerObj_t, storage) % 8U) == 0U,
    "embrHalQuadTimerObj_t.storage must be 8-byte aligned"
);

/* ==== Forward Declarations ================================================ */

static uint32_t s_mapFilter(uint32_t glitchNs, uint32_t clockHz);
static bool     s_quadStart(void *pCtx);
static uint16_t s_quadGetCount(void *pCtx);
static void     s_quadSetCount(void *pCtx, uint16_t count);

/* ==== Static Constants ==================================================== */

static const embrHalQuadTimerOps_t stm32QuadTimerOps = {
    .start    = s_quadStart,
    .getCount = s_quadGetCount,
    .setCount = s_quadSetCount,
};

/* ==== Public Function Implementations ===================================== */

bool
embrHalQuadTimerCreate
(
    embrHalQuadTimerObj_t          *pObj,
    const embrHalQuadTimerConfig_t *pCfg
)
{
    if (pObj == NULL || pCfg == NULL)
    {
        return false;
    }

    const stm32Timer_t *pTimer = embrHalStm32TimerFind(pCfg->unit);
    if (pTimer == NULL || !pTimer->bEncoder)
    {
        return false;
    }

    stm32QuadTimer_t *pHw = (stm32QuadTimer_t *)(void *)pObj->storage;
    memset(pHw, 0, sizeof(*pHw));

    embrHalStm32TimerEnableClock(pTimer);
    const uint32_t filter =
        s_mapFilter(pCfg->glitchNs, embrHalStm32TimerClockHz(pTimer));
    if (!embrHalStm32PinRoute(
            pCfg->pinA, EMBR_HAL_GPIO_PULL_UP, EMBR_HAL_GPIO_SPEED_LOW
        ) ||
        !embrHalStm32PinRoute(
            pCfg->pinB, EMBR_HAL_GPIO_PULL_UP, EMBR_HAL_GPIO_SPEED_LOW
        ))
    {
        return false;
    }

    pHw->htim.Instance               = pTimer->pInstance;
    pHw->htim.Init.Prescaler         = 0U;
    pHw->htim.Init.CounterMode       = TIM_COUNTERMODE_UP;
    pHw->htim.Init.Period            = 0xFFFFU;
    pHw->htim.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;
    pHw->htim.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;

    TIM_Encoder_InitTypeDef enc = {0};
    enc.EncoderMode             = TIM_ENCODERMODE_TI12;
    enc.IC1Polarity             = TIM_ICPOLARITY_RISING;
    enc.IC1Selection            = TIM_ICSELECTION_DIRECTTI;
    enc.IC1Prescaler            = TIM_ICPSC_DIV1;
    enc.IC1Filter               = filter;
    enc.IC2Polarity             = TIM_ICPOLARITY_RISING;
    enc.IC2Selection            = TIM_ICSELECTION_DIRECTTI;
    enc.IC2Prescaler            = TIM_ICPSC_DIV1;
    enc.IC2Filter               = filter;

    if (HAL_TIM_Encoder_Init(&pHw->htim, &enc) != HAL_OK)
    {
        return false;
    }

    pObj->iface.pOps = &stm32QuadTimerOps;
    pObj->iface.pCtx = pHw;
    return true;
}

/* ==== Static Function Implementations ===================================== */

/** @brief The shortest input filter that swallows a pulse of @p glitchNs, or the longest. */
static uint32_t
s_mapFilter
(
    uint32_t glitchNs,
    uint32_t clockHz
)
{
    // Clock ticks a level must hold, by the filter's number (ICxF).
    static const uint16_t kTicks[] = {
        0U,  2U,  4U,  8U,  12U,  16U,  24U,  32U,
        48U, 64U, 80U, 96U, 128U, 160U, 192U, 256U,
    };
    const uint64_t need   = ((uint64_t)glitchNs * clockHz) / 1000000000ULL;
    uint32_t       filter = 0U;
    while (filter < 15U && kTicks[filter] < need)
    {
        ++filter;
    }
    return filter;
}

static bool
s_quadStart
(
    void *pCtx
)
{
    stm32QuadTimer_t *pHw = (stm32QuadTimer_t *)pCtx;
    if (pHw == NULL || pHw->htim.Instance == NULL)
    {
        return false;
    }
    if (HAL_TIM_Encoder_Start(&pHw->htim, TIM_CHANNEL_ALL) != HAL_OK)
    {
        return false;
    }
    const uint32_t state = embrHalChipLock();
    embrHalSleepSetHold(&pHw->bHoldsClocks, true);
    embrHalChipUnlock(state);
    return true;
}

static uint16_t
s_quadGetCount
(
    void *pCtx
)
{
    stm32QuadTimer_t *pHw = (stm32QuadTimer_t *)pCtx;
    if (pHw == NULL || pHw->htim.Instance == NULL)
    {
        return 0U;
    }
    return (uint16_t)__HAL_TIM_GET_COUNTER(&pHw->htim);
}

static void
s_quadSetCount
(
    void    *pCtx,
    uint16_t count
)
{
    stm32QuadTimer_t *pHw = (stm32QuadTimer_t *)pCtx;
    if (pHw == NULL || pHw->htim.Instance == NULL)
    {
        return;
    }
    __HAL_TIM_SET_COUNTER(&pHw->htim, count);
}
