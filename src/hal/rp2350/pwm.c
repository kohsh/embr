/**
 * @file pwm.c
 * @brief RP2350 PWM channel HAL implementation (opaque handle, zero globals).
 */

/* ==== Application Includes ================================================ */
#include "../irq/chip.h"
#include "../irq/sleep_hold.h"
#include "pin_route.h"

#include <embr/hal/pwm.h>
#include <embr/hal/timing.h>

/* ==== System Includes ===================================================== */
#include <hardware/clocks.h>
#include <hardware/pwm.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Internal Types ====================================================== */

typedef struct rp2350Pwm
{
    uint32_t slice;
    uint32_t channel;
    uint32_t counts;      /**< Clock ticks per period. */
    uint32_t frequencyHz; /**< What the slice really makes. */
    bool     bConfigured;
    bool     bStarted;
    bool     bHoldsClocks; /**< Unless its output stands still anyway. */
} rp2350Pwm_t;

_Static_assert(
    sizeof(rp2350Pwm_t) <= EMBR_HAL_PWM_STORAGE_SIZE,
    "EMBR_HAL_PWM_STORAGE_SIZE is too small"
);
_Static_assert(
    _Alignof(rp2350Pwm_t) <= 8U,
    "rp2350Pwm_t alignment exceeds storage alignment"
);
_Static_assert(
    (offsetof(embrHalPwmObj_t, storage) % 8U) == 0U,
    "embrHalPwmObj_t.storage must be 8-byte aligned"
);

/* ==== Forward Declarations ================================================ */

static bool     s_pwmStart(void *pCtx);
static void     s_pwmSetDuty(void *pCtx, uint16_t duty);
static uint32_t s_pwmGetFrequencyHz(void *pCtx);
static void     s_updateHold(rp2350Pwm_t *pHw);

/* ==== Static Constants ==================================================== */

static const embrHalPwmOps_t rp2350PwmOps = {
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
    if (pObj == NULL || pCfg == NULL || !embrHalRp2350PinIsValid(pCfg->pin))
    {
        return false;
    }
    // A level equal to the counts means always high, and must fit 16 bits too.
    const uint32_t      clockHz = clock_get_hz(clk_sys);
    embrHalTimerSplit_t split;
    if (!embrHalTimerSplitFor(
            clockHz, pCfg->frequencyHz, 255U, 0xFFFFU, &split
        ))
    {
        return false;
    }
    if (!embrHalRp2350PinRoute(
            pCfg->pin, GPIO_FUNC_PWM, EMBR_HAL_GPIO_PULL_NONE
        ))
    {
        return false;
    }

    rp2350Pwm_t *pHw = (rp2350Pwm_t *)(void *)pObj->storage;
    memset(pHw, 0, sizeof(*pHw));
    pHw->slice       = pwm_gpio_to_slice_num(embrHalPinNumber(pCfg->pin));
    pHw->channel     = pwm_gpio_to_channel(embrHalPinNumber(pCfg->pin));
    pHw->counts      = split.counts;
    pHw->frequencyHz = clockHz / (split.prescaler * split.counts);
    pHw->bConfigured = true;

    pwm_config cfg = pwm_get_default_config();
    pwm_config_set_clkdiv_int(&cfg, split.prescaler);
    pwm_config_set_wrap(&cfg, (uint16_t)(split.counts - 1U));
    pwm_init(pHw->slice, &cfg, false);
    pwm_set_chan_level(pHw->slice, pHw->channel, 0U);

    pObj->iface.pOps = &rp2350PwmOps;
    pObj->iface.pCtx = pHw;
    return true;
}

/* ==== Static Function Implementations ===================================== */

static bool
s_pwmStart
(
    void *pCtx
)
{
    rp2350Pwm_t *pHw = (rp2350Pwm_t *)pCtx;
    if (pHw == NULL || !pHw->bConfigured)
    {
        return false;
    }
    pwm_set_enabled(pHw->slice, true);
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
    rp2350Pwm_t *pHw = (rp2350Pwm_t *)pCtx;
    if (pHw == NULL || !pHw->bConfigured)
    {
        return;
    }
    pwm_set_chan_level(
        pHw->slice, pHw->channel,
        (uint16_t)embrHalDutyToCounts(duty, pHw->counts)
    );
    s_updateHold(pHw);
}

static uint32_t
s_pwmGetFrequencyHz
(
    void *pCtx
)
{
    const rp2350Pwm_t *pHw = (const rp2350Pwm_t *)pCtx;
    return (pHw != NULL) ? pHw->frequencyHz : 0U;
}

/** @brief Without a pulse, the pin keeps its level when the clocks stop. */
static void
s_updateHold
(
    rp2350Pwm_t *pHw
)
{
    const uint32_t compare = pwm_hw->slice[pHw->slice].cc;
    const uint32_t level =
        pHw->channel == PWM_CHAN_A ? compare & 0xFFFFU : compare >> 16U;
    const uint32_t state = embrHalChipLock();
    embrHalSleepSetHold(&pHw->bHoldsClocks, pHw->bStarted && level != 0U);
    embrHalChipUnlock(state);
}
