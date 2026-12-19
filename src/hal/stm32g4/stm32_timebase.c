/**
 * @file stm32_timebase.c
 * @brief STM32G4 dedicated timer HAL timebase implementation (caller-owned
 *        opaque storage).
 */

/* ==== Application Includes ================================================ */
#include <embr/hal/timebase.h>

/* ==== System Includes ===================================================== */
#include <stm32g4xx_hal.h>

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

static TIM_TypeDef     *s_mapTimebaseTimer(uint8_t timerId);
static void             s_enableTimebaseTimerClk(uint8_t timerId);
static IRQn_Type        s_mapTimebaseTimerIrqn(uint8_t timerId);
static bool             s_isApb2Timer(uint8_t timerId);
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

    TIM_TypeDef *pTimInst = s_mapTimebaseTimer(s_timebaseCfg.timerId);
    if (pTimInst == NULL)
    {
        return HAL_ERROR;
    }

    stm32Timebase_t   *pTb          = s_fromObj(s_pTimebaseObj);
    RCC_ClkInitTypeDef clkConfig    = {0};
    uint32_t           flashLatency = 0U;

    s_enableTimebaseTimerClk(s_timebaseCfg.timerId);

    HAL_RCC_GetClockConfig(&clkConfig, &flashLatency);
    uint32_t timClock;
    if (s_isApb2Timer(s_timebaseCfg.timerId))
    {
        timClock = HAL_RCC_GetPCLK2Freq();
        if (clkConfig.APB2CLKDivider != RCC_HCLK_DIV1)
        {
            timClock *= 2U;
        }
    }
    else
    {
        timClock = HAL_RCC_GetPCLK1Freq();
        if (clkConfig.APB1CLKDivider != RCC_HCLK_DIV1)
        {
            timClock *= 2U;
        }
    }

    const uint32_t prescaler = (timClock / 1000000U) - 1U;

    pTb->irqn                = s_mapTimebaseTimerIrqn(s_timebaseCfg.timerId);
    pTb->htim.Instance       = pTimInst;
    pTb->htim.Init.Period    = (1000000U / s_timebaseCfg.tickHz) - 1U;
    pTb->htim.Init.Prescaler = prescaler;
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

static bool
s_isApb2Timer
(
    uint8_t timerId
)
{
    return (timerId == 15U) || (timerId == 16U) || (timerId == 17U);
}

static TIM_TypeDef *
s_mapTimebaseTimer
(
    uint8_t timerId
)
{
    switch (timerId)
    {
        case 2U: return TIM2;
        case 3U: return TIM3;
        case 4U: return TIM4;
        case 5U: return TIM5;
        case 6U: return TIM6;
        case 7U: return TIM7;
        case 15U: return TIM15;
        case 16U: return TIM16;
        case 17U: return TIM17;
        default: return NULL;
    }
}

static void
s_enableTimebaseTimerClk
(
    uint8_t timerId
)
{
    switch (timerId)
    {
        case 2U: __HAL_RCC_TIM2_CLK_ENABLE(); break;
        case 3U: __HAL_RCC_TIM3_CLK_ENABLE(); break;
        case 4U: __HAL_RCC_TIM4_CLK_ENABLE(); break;
        case 5U: __HAL_RCC_TIM5_CLK_ENABLE(); break;
        case 6U: __HAL_RCC_TIM6_CLK_ENABLE(); break;
        case 7U: __HAL_RCC_TIM7_CLK_ENABLE(); break;
        case 15U: __HAL_RCC_TIM15_CLK_ENABLE(); break;
        case 16U: __HAL_RCC_TIM16_CLK_ENABLE(); break;
        case 17U: __HAL_RCC_TIM17_CLK_ENABLE(); break;
        default: break;
    }
}

static IRQn_Type
s_mapTimebaseTimerIrqn
(
    uint8_t timerId
)
{
    switch (timerId)
    {
        case 2U: return TIM2_IRQn;
        case 3U: return TIM3_IRQn;
        case 4U: return TIM4_IRQn;
        case 5U: return TIM5_IRQn;
        case 6U: return TIM6_DAC_IRQn;
        case 7U: return TIM7_DAC_IRQn;
        case 15U: return TIM1_BRK_TIM15_IRQn;
        case 16U: return TIM1_UP_TIM16_IRQn;
        case 17U: return TIM1_TRG_COM_TIM17_IRQn;
        default: return TIM1_TRG_COM_TIM17_IRQn;
    }
}

static stm32Timebase_t *
s_fromObj
(
    embrHalTimebaseObj_t *pObj
)
{
    return (stm32Timebase_t *)(void *)pObj->storage;
}
