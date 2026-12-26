/**
 * @file stm32_pwm.c
 * @brief STM32 Timer PWM channel HAL implementation (opaque handle, zero
 *        globals).
 */

/* ==== Application Includes ================================================ */
#include "stm32_timer.h"

#include <embr/hal/pwm.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Internal Types ====================================================== */

typedef struct stm32Pwm
{
    TIM_HandleTypeDef htim;
    uint32_t          channel;
} stm32Pwm_t;

_Static_assert(
    sizeof(stm32Pwm_t) <= EMBR_HAL_PWM_STORAGE_SIZE,
    "EMBR_HAL_PWM_STORAGE_SIZE is too small"
);
_Static_assert(
    _Alignof(stm32Pwm_t) <= 8U,
    "stm32Pwm_t alignment exceeds storage alignment"
);
_Static_assert(
    (offsetof(embrHalPwmObj_t, storage) % 8U) == 0U,
    "embrHalPwmObj_t.storage must be 8-byte aligned"
);

/* ==== Forward Declarations ================================================ */

static uint32_t s_mapPwmChannel(embrHalPwmChannel_t ch);
static bool     s_pwmStart(void *pCtx);
static void     s_pwmSetCompare(void *pCtx, uint32_t cmp);

/* ==== Static Constants ==================================================== */

static const embrHalPwmOps_t stm32PwmOps = {
    .start      = s_pwmStart,
    .setCompare = s_pwmSetCompare,
};

/* ==== Public Function Implementations ===================================== */

bool
embrHalPwmCreate
(
    embrHalPwmObj_t          *pObj,
    const embrHalPwmConfig_t *pCfg
)
{
    if (pObj == NULL || pCfg == NULL)
    {
        return false;
    }

    const stm32Timer_t *pTimer = embrHalStm32TimerFind(pCfg->timerId);
    if (pTimer == NULL || !pTimer->bPwm)
    {
        return false;
    }

    stm32Pwm_t *pHw = (stm32Pwm_t *)(void *)pObj->storage;
    memset(pHw, 0, sizeof(*pHw));
    pHw->channel = s_mapPwmChannel(pCfg->channel);

    embrHalStm32TimerEnableClock(pTimer);
    if (!embrHalGpioConfigureAf(&pCfg->pin))
    {
        return false;
    }

    pHw->htim.Instance               = pTimer->pInstance;
    pHw->htim.Init.Prescaler         = pCfg->prescaler;
    pHw->htim.Init.CounterMode       = TIM_COUNTERMODE_UP;
    pHw->htim.Init.Period            = pCfg->period;
    pHw->htim.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;
    pHw->htim.Init.RepetitionCounter = 0U;
    pHw->htim.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;

    if (HAL_TIM_PWM_Init(&pHw->htim) != HAL_OK)
    {
        return false;
    }

    TIM_OC_InitTypeDef oc = {0};
    oc.OCMode             = TIM_OCMODE_PWM1;
    oc.Pulse              = 0U;
    oc.OCPolarity         = TIM_OCPOLARITY_HIGH;
    oc.OCNPolarity        = TIM_OCNPOLARITY_HIGH;
    oc.OCFastMode         = TIM_OCFAST_DISABLE;
    oc.OCIdleState        = TIM_OCIDLESTATE_RESET;
    oc.OCNIdleState       = TIM_OCNIDLESTATE_RESET;

    if (HAL_TIM_PWM_ConfigChannel(&pHw->htim, &oc, pHw->channel) != HAL_OK)
    {
        return false;
    }

    pObj->iface.pOps = &stm32PwmOps;
    pObj->iface.pCtx = pHw;
    return true;
}

/* ==== Static Function Implementations ===================================== */

static uint32_t
s_mapPwmChannel
(
    embrHalPwmChannel_t ch
)
{
    switch (ch)
    {
        case EMBR_HAL_PWM_CH_1: return TIM_CHANNEL_1;
        case EMBR_HAL_PWM_CH_2: return TIM_CHANNEL_2;
        case EMBR_HAL_PWM_CH_3: return TIM_CHANNEL_3;
        case EMBR_HAL_PWM_CH_4: return TIM_CHANNEL_4;
        default: return TIM_CHANNEL_1;
    }
}

static bool
s_pwmStart
(
    void *pCtx
)
{
    stm32Pwm_t *pHw = (stm32Pwm_t *)pCtx;
    if (pHw == NULL || pHw->htim.Instance == NULL)
    {
        return false;
    }
    return HAL_TIM_PWM_Start(&pHw->htim, pHw->channel) == HAL_OK;
}

static void
s_pwmSetCompare
(
    void    *pCtx,
    uint32_t cmp
)
{
    stm32Pwm_t *pHw = (stm32Pwm_t *)pCtx;
    if (pHw == NULL || pHw->htim.Instance == NULL)
    {
        return;
    }
    __HAL_TIM_SET_COMPARE(&pHw->htim, pHw->channel, cmp);
}
