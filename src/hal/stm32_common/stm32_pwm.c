/**
 * @file stm32_pwm.c
 * @brief STM32 Timer PWM channel HAL implementation (opaque handle, zero
 *        globals).
 */

/* ==== Application Includes ================================================ */
#include "../irq/chip.h"
#include "../irq/sleep_hold.h"
#include "stm32_pin.h"
#include "stm32_timer.h"

#include <embr/hal/pwm.h>
#include <embr/hal/timing.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Internal Types ====================================================== */

typedef struct stm32Pwm
{
    TIM_HandleTypeDef htim;
    uint32_t          channel;
    uint32_t          counts;      /**< Timer ticks per period. */
    uint32_t          frequencyHz; /**< What the timer really makes. */
    bool              bStarted;
    bool bHoldsClocks; /**< Unless its output stands still anyway. */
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
static void     s_pwmSetDuty(void *pCtx, uint16_t duty);
static uint32_t s_pwmGetFrequencyHz(void *pCtx);
static void     s_updateHold(stm32Pwm_t *pHw);

/* ==== Static Constants ==================================================== */

static const embrHalPwmOps_t stm32PwmOps = {
    .start          = s_pwmStart,
    .setDuty        = s_pwmSetDuty,
    .getFrequencyHz = s_pwmGetFrequencyHz,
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

    const stm32Timer_t *pTimer = embrHalStm32TimerFind(pCfg->unit);
    if (pTimer == NULL || !pTimer->bPwm)
    {
        return false;
    }

    stm32Pwm_t *pHw = (stm32Pwm_t *)(void *)pObj->storage;
    memset(pHw, 0, sizeof(*pHw));
    pHw->channel = s_mapPwmChannel(pCfg->channel);

    embrHalStm32TimerEnableClock(pTimer);
    const uint32_t      clockHz = embrHalStm32TimerClockHz(pTimer);
    embrHalTimerSplit_t split;
    if (!embrHalTimerSplitFor(
            clockHz, pCfg->frequencyHz, 0x10000U, 0xFFFFU, &split
        ))
    {
        return false;
    }
    pHw->counts      = split.counts;
    pHw->frequencyHz = clockHz / (split.prescaler * split.counts);

    if (!embrHalStm32PinRoute(
            pCfg->pin, EMBR_HAL_GPIO_PULL_NONE, EMBR_HAL_GPIO_SPEED_LOW
        ))
    {
        return false;
    }

    pHw->htim.Instance               = pTimer->pInstance;
    pHw->htim.Init.Prescaler         = split.prescaler - 1U;
    pHw->htim.Init.CounterMode       = TIM_COUNTERMODE_UP;
    pHw->htim.Init.Period            = split.counts - 1U;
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
    if (HAL_TIM_PWM_Start(&pHw->htim, pHw->channel) != HAL_OK)
    {
        return false;
    }
    pHw->bStarted = true;
    s_updateHold(pHw);
    return true;
}

static void
s_pwmSetDuty
(
    void    *pCtx,
    uint16_t duty
)
{
    stm32Pwm_t *pHw = (stm32Pwm_t *)pCtx;
    if (pHw == NULL || pHw->htim.Instance == NULL)
    {
        return;
    }
    __HAL_TIM_SET_COMPARE(
        &pHw->htim, pHw->channel, embrHalDutyToCounts(duty, pHw->counts)
    );
    s_updateHold(pHw);
}

static uint32_t
s_pwmGetFrequencyHz
(
    void *pCtx
)
{
    const stm32Pwm_t *pHw = (const stm32Pwm_t *)pCtx;
    return (pHw != NULL) ? pHw->frequencyHz : 0U;
}

/** @brief Without a pulse, the pin keeps its level when the clocks stop. */
static void
s_updateHold
(
    stm32Pwm_t *pHw
)
{
    const uint32_t state = embrHalChipLock();
    embrHalSleepSetHold(
        &pHw->bHoldsClocks,
        pHw->bStarted && __HAL_TIM_GET_COMPARE(&pHw->htim, pHw->channel) != 0U
    );
    embrHalChipUnlock(state);
}
