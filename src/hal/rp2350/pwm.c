/**
 * @file pwm.c
 * @brief RP2350 PWM channel HAL implementation (opaque handle, zero globals).
 */

/* ==== Application Includes ================================================ */
#include <embr/hal/pwm.h>

/* ==== System Includes ===================================================== */
#include <hardware/gpio.h>
#include <hardware/pwm.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Internal Types ====================================================== */

typedef struct rp2350Pwm
{
    uint32_t slice;
    uint32_t channel;
    bool     bConfigured;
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

static uint32_t s_mapChannel(embrHalPwmChannel_t ch);
static bool     s_pwmStart(void *pCtx);
static void     s_pwmSetCompare(void *pCtx, uint32_t cmp);

/* ==== Static Constants ==================================================== */

static const embrHalPwmOps_t rp2350PwmOps = {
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
    if (pObj == NULL || pCfg == NULL ||
        pCfg->pin.port != EMBR_HAL_GPIO_PORT_FLAT ||
        pCfg->pin.pin >= NUM_BANK0_GPIOS)
    {
        return false;
    }

    embrHalGpioAfPin_t afPin = pCfg->pin;
    if (afPin.alternate == 0U)
    {
        afPin.alternate = (uint8_t)GPIO_FUNC_PWM;
    }
    if (!embrHalGpioConfigureAf(&afPin))
    {
        return false;
    }

    const uint32_t slice = (pCfg->timerId < NUM_PWM_SLICES)
                               ? (uint32_t)pCfg->timerId
                               : pwm_gpio_to_slice_num(pCfg->pin.pin);
    const uint32_t chan  = (pCfg->channel <= EMBR_HAL_PWM_CH_2)
                               ? s_mapChannel(pCfg->channel)
                               : pwm_gpio_to_channel(pCfg->pin.pin);

    rp2350Pwm_t *pHw = (rp2350Pwm_t *)(void *)pObj->storage;
    memset(pHw, 0, sizeof(*pHw));
    pHw->slice       = slice;
    pHw->channel     = chan;
    pHw->bConfigured = true;

    pwm_config cfg = pwm_get_default_config();
    uint32_t   div = pCfg->prescaler + 1U;
    if (div == 0U)
    {
        div = 1U;
    }
    if (div > 255U)
    {
        div = 255U;
    }
    pwm_config_set_clkdiv_int(&cfg, (uint8_t)div);
    const uint16_t wrap =
        (pCfg->period > 0xFFFFU) ? 0xFFFFU : (uint16_t)pCfg->period;
    pwm_config_set_wrap(&cfg, wrap);
    pwm_init(slice, &cfg, false);
    pwm_set_chan_level(slice, chan, 0U);

    pObj->iface.pOps = &rp2350PwmOps;
    pObj->iface.pCtx = pHw;
    return true;
}

/* ==== Static Function Implementations ===================================== */

static uint32_t
s_mapChannel
(
    embrHalPwmChannel_t ch
)
{
    return (ch == EMBR_HAL_PWM_CH_2) ? PWM_CHAN_B : PWM_CHAN_A;
}

static bool
s_pwmStart
(
    void *pCtx
)
{
    const rp2350Pwm_t *pHw = (const rp2350Pwm_t *)pCtx;
    if (pHw == NULL || !pHw->bConfigured)
    {
        return false;
    }
    pwm_set_enabled(pHw->slice, true);
    return true;
}

static void
s_pwmSetCompare
(
    void    *pCtx,
    uint32_t cmp
)
{
    const rp2350Pwm_t *pHw = (const rp2350Pwm_t *)pCtx;
    if (pHw == NULL || !pHw->bConfigured)
    {
        return;
    }
    const uint16_t level = (cmp > 0xFFFFU) ? 0xFFFFU : (uint16_t)cmp;
    pwm_set_chan_level(pHw->slice, pHw->channel, level);
}
