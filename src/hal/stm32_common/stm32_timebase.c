/**
 * @file stm32_timebase.c
 * @brief STM32 dedicated timer HAL timebase implementation (caller-owned
 *        opaque storage).
 */

/* ==== Application Includes ================================================ */
#include "stm32_timer.h"

#include <embr/hal/timebase.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Internal Types ====================================================== */

typedef struct stm32Timebase
{
    TIM_HandleTypeDef htim;
    IRQn_Type         irqn;
} stm32Timebase_t;

_Static_assert(
    sizeof(stm32Timebase_t) <= EMBR_HAL_TIMEBASE_STORAGE_SIZE,
    "EMBR_HAL_TIMEBASE_STORAGE_SIZE is too small"
);
_Static_assert(
    _Alignof(stm32Timebase_t) <= 8U,
    "stm32Timebase_t alignment exceeds storage alignment"
);

/* ==== Private Variables =================================================== */

static embrHalTimebaseObj_t   *s_pTimebaseObj = NULL;
static embrHalTimebaseConfig_t s_timebaseCfg  = {0};

/* ==== Forward Declarations ================================================ */

static stm32Timebase_t *s_fromObj(embrHalTimebaseObj_t *pObj);
static void             s_timebasePeriodElapsedCb(TIM_HandleTypeDef *pHtim);

/* ==== Public Function Implementations ===================================== */

void
embrHalTimebaseBind
(
    embrHalTimebaseObj_t          *pObj,
    const embrHalTimebaseConfig_t *pCfg
)
{
    s_pTimebaseObj = pObj;
    if (pCfg != NULL)
    {
        s_timebaseCfg = *pCfg;
    }
    else
    {
        s_timebaseCfg = (embrHalTimebaseConfig_t){0};
    }
}

// NOLINTBEGIN(readability-identifier-naming)
HAL_StatusTypeDef
HAL_InitTick
(
    uint32_t tickPriority
)
{
    if (s_pTimebaseObj == NULL || s_timebaseCfg.tickHz == 0U)
    {
        return HAL_ERROR;
    }

    const stm32Timer_t *pTimer = embrHalStm32TimerFind(s_timebaseCfg.unit);
    if (pTimer == NULL)
    {
        return HAL_ERROR;
    }
    embrHalStm32TimerEnableClock(pTimer);

    stm32Timebase_t *pTb      = s_fromObj(s_pTimebaseObj);
    const uint32_t   timClock = embrHalStm32TimerClockHz(pTimer);

    const uint32_t prescaler = (timClock / 1000000U) - 1U;

    pTb->irqn                        = pTimer->updateIrqn;
    pTb->htim.Instance               = pTimer->pInstance;
    pTb->htim.Init.Period            = (1000000U / s_timebaseCfg.tickHz) - 1U;
    pTb->htim.Init.Prescaler         = prescaler;
    pTb->htim.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;
    pTb->htim.Init.CounterMode       = TIM_COUNTERMODE_UP;
    pTb->htim.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;

    if (HAL_TIM_Base_Init(&pTb->htim) != HAL_OK)
    {
        return HAL_ERROR;
    }

    if (HAL_TIM_RegisterCallback(
            &pTb->htim, HAL_TIM_PERIOD_ELAPSED_CB_ID, s_timebasePeriodElapsedCb
        ) != HAL_OK)
    {
        return HAL_ERROR;
    }

    __HAL_TIM_CLEAR_FLAG(&pTb->htim, TIM_FLAG_UPDATE);

    if (HAL_TIM_Base_Start_IT(&pTb->htim) != HAL_OK)
    {
        return HAL_ERROR;
    }

    if (tickPriority < (1UL << __NVIC_PRIO_BITS))
    {
        HAL_NVIC_SetPriority(pTb->irqn, tickPriority, 0U);
        HAL_NVIC_EnableIRQ(pTb->irqn);
        uwTickPrio = tickPriority;
        return HAL_OK;
    }

    return HAL_ERROR;
}

void
HAL_SuspendTick
(
    void
)
{
    if (s_pTimebaseObj != NULL)
    {
        stm32Timebase_t *pTb = s_fromObj(s_pTimebaseObj);
        if (pTb->htim.Instance != NULL)
        {
            __HAL_TIM_DISABLE_IT(&pTb->htim, TIM_IT_UPDATE);
        }
    }
}

void
HAL_ResumeTick
(
    void
)
{
    if (s_pTimebaseObj != NULL)
    {
        stm32Timebase_t *pTb = s_fromObj(s_pTimebaseObj);
        if (pTb->htim.Instance != NULL)
        {
            __HAL_TIM_ENABLE_IT(&pTb->htim, TIM_IT_UPDATE);
        }
    }
}
// NOLINTEND(readability-identifier-naming)

void
embrHalStm32TickPause
(
    void
)
{
    if (s_pTimebaseObj == NULL)
    {
        return;
    }
    stm32Timebase_t *pTb = s_fromObj(s_pTimebaseObj);
    CLEAR_BIT(pTb->htim.Instance->CR1, TIM_CR1_CEN);
    if (__HAL_TIM_GET_FLAG(&pTb->htim, TIM_FLAG_UPDATE) != 0U)
    {
        // Due since the lock was taken. Its interrupt would end the sleep at once.
        __HAL_TIM_CLEAR_FLAG(&pTb->htim, TIM_FLAG_UPDATE);
        NVIC_ClearPendingIRQ(pTb->irqn);
        uwTick += (uint32_t)uwTickFreq;
    }
}

void
embrHalStm32TickResume
(
    uint64_t us
)
{
    if (s_pTimebaseObj == NULL)
    {
        return;
    }
    // What is left of a tick stays in the counter, so that short sleeps add up.
    TIM_HandleTypeDef *pHtim  = &s_fromObj(s_pTimebaseObj)->htim;
    const uint32_t     period = pHtim->Init.Period + 1U;
    const uint64_t     count  = __HAL_TIM_GET_COUNTER(pHtim) + us;
    uwTick += (uint32_t)(count / period) * (uint32_t)uwTickFreq;
    __HAL_TIM_SET_COUNTER(pHtim, (uint32_t)(count % period));
    __HAL_TIM_ENABLE(pHtim);
}

void
embrHalTimebaseIrqHandler
(
    embrHalTimebaseObj_t *pObj
)
{
    if (pObj == NULL)
    {
        return;
    }
    stm32Timebase_t *pTb = s_fromObj(pObj);
    if (pTb->htim.Instance != NULL)
    {
        HAL_TIM_IRQHandler(&pTb->htim);
    }
}

/* ==== Static Function Implementations ===================================== */

static void
s_timebasePeriodElapsedCb
(
    TIM_HandleTypeDef *pHtim
)
{
    (void)pHtim;
    HAL_IncTick();
}

static stm32Timebase_t *
s_fromObj
(
    embrHalTimebaseObj_t *pObj
)
{
    return (stm32Timebase_t *)(void *)pObj->storage;
}
