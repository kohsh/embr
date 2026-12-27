/**
 * @file pwm.c
 * @brief PWM on the ESP32s' LEDC, low-speed mode.
 *
 * `unit` selects the LEDC timer (`unit % SOC_LEDC_TIMER_NUM`), whose channels
 * share a frequency; the channel is `(unit * 4 + channel) %
 * SOC_LEDC_CHANNEL_NUM`. LEDC counts in powers of two, so the duty has as many
 * bits as the frequency leaves of its nominal 80 MHz clock.
 */

/* ==== Application Includes ================================================ */
#include "../irq/chip.h"
#include "../irq/sleep_hold.h"
#include "pin_route.h"

#include <embr/hal/pwm.h>
#include <embr/hal/timing.h>

/* ==== System Includes ===================================================== */
#include <driver/ledc.h>
#include <soc/soc_caps.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Internal Macros ===================================================== */

/** @brief The nominal counter clock the prescaler divides. */
#define ESPIDF_PWM_NOMINAL_CLK_HZ (80000000UL)

/* ==== Internal Types ====================================================== */

typedef struct espIdfPwm
{
    ledc_timer_t   timer;
    ledc_channel_t channel;
    uint32_t       resolutionBits;
    bool           bConfigured;
    bool           bStarted;
    bool           bHoldsClocks; /**< Unless its output stands still anyway. */
} espIdfPwm_t;

_Static_assert(
    sizeof(espIdfPwm_t) <= EMBR_HAL_PWM_STORAGE_SIZE,
    "EMBR_HAL_PWM_STORAGE_SIZE is too small"
);
_Static_assert(
    _Alignof(espIdfPwm_t) <= 8U,
    "espIdfPwm_t alignment exceeds storage alignment"
);
_Static_assert(
    (offsetof(embrHalPwmObj_t, storage) % 8U) == 0U,
    "embrHalPwmObj_t.storage must be 8-byte aligned"
);

/* ==== Forward Declarations ================================================ */

static uint32_t s_resolutionBits(uint32_t clockHz, uint32_t frequencyHz);
static bool     s_pwmStart(void *pCtx);
static void     s_pwmSetDuty(void *pCtx, uint16_t duty);
static uint32_t s_pwmGetFrequencyHz(void *pCtx);
static void     s_updateHold(espIdfPwm_t *pHw, bool bPulses);

/* ==== Static Constants ==================================================== */

static const embrHalPwmOps_t espIdfPwmOps = {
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
    if (pObj == NULL || pCfg == NULL || !embrHalEspIdfPinIsValid(pCfg->pin) ||
        pCfg->channel > EMBR_HAL_PWM_CH_4)
    {
        return false;
    }

    // LEDC counts in powers of two: the finest steps that this frequency leaves.
    const uint32_t resolutionBits =
        s_resolutionBits(ESPIDF_PWM_NOMINAL_CLK_HZ, pCfg->frequencyHz);
    if (resolutionBits == 0U)
    {
        return false;
    }

    espIdfPwm_t *pHw = (espIdfPwm_t *)(void *)pObj->storage;
    memset(pHw, 0, sizeof(*pHw));
    pHw->timer = (ledc_timer_t)(pCfg->unit % (uint32_t)SOC_LEDC_TIMER_NUM);
    pHw->channel =
        (ledc_channel_t)(((uint32_t)pCfg->unit * 4U + (uint32_t)pCfg->channel) %
                         (uint32_t)SOC_LEDC_CHANNEL_NUM);
    pHw->resolutionBits = resolutionBits;

    const ledc_timer_config_t timerCfg = {
        .speed_mode      = LEDC_LOW_SPEED_MODE,
        .duty_resolution = (ledc_timer_bit_t)pHw->resolutionBits,
        .timer_num       = pHw->timer,
        .freq_hz         = pCfg->frequencyHz,
        .clk_cfg         = LEDC_AUTO_CLK,
    };
    if (ledc_timer_config(&timerCfg) != ESP_OK)
    {
        return false;
    }
    /* Generation begins at start(). */
    (void)ledc_timer_pause(LEDC_LOW_SPEED_MODE, pHw->timer);

    const ledc_channel_config_t chanCfg = {
        .gpio_num   = (int)embrHalPinNumber(pCfg->pin),
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel    = pHw->channel,
        .intr_type  = LEDC_INTR_DISABLE,
        .timer_sel  = pHw->timer,
        .duty       = 0U,
        .hpoint     = 0,
    };
    if (ledc_channel_config(&chanCfg) != ESP_OK)
    {
        return false;
    }

    if (!embrHalEspIdfPinTune(
            pCfg->pin, EMBR_HAL_GPIO_PULL_NONE, EMBR_HAL_GPIO_SPEED_LOW
        ))
    {
        return false;
    }

    pHw->bConfigured = true;
    pObj->iface.pOps = &espIdfPwmOps;
    pObj->iface.pCtx = pHw;
    return true;
}

/* ==== Static Function Implementations ===================================== */

/** @brief The most bits that leave 2^bits counts per period, or 0 if none do. */
static uint32_t
s_resolutionBits
(
    uint32_t clockHz,
    uint32_t frequencyHz
)
{
    if (frequencyHz == 0U)
    {
        return 0U;
    }
    const uint32_t counts = clockHz / frequencyHz;
    uint32_t       bits   = 0U;
    while (bits < (uint32_t)SOC_LEDC_TIMER_BIT_WIDTH &&
           (2ULL << bits) <= counts)
    {
        ++bits;
    }
    return bits;
}

static bool
s_pwmStart
(
    void *pCtx
)
{
    espIdfPwm_t *pHw = (espIdfPwm_t *)pCtx;
    if (pHw == NULL || !pHw->bConfigured)
    {
        return false;
    }
    pHw->bStarted =
        ledc_timer_resume(LEDC_LOW_SPEED_MODE, pHw->timer) == ESP_OK;
    s_updateHold(pHw, ledc_get_duty(LEDC_LOW_SPEED_MODE, pHw->channel) != 0U);
    return pHw->bStarted;
}

static void
s_pwmSetDuty
(
    void    *pCtx,
    uint16_t duty
)
{
    espIdfPwm_t *pHw = (espIdfPwm_t *)pCtx;
    if (pHw == NULL || !pHw->bConfigured)
    {
        return;
    }
    // A duty of 2^bits is fully on.
    const uint32_t level =
        embrHalDutyToCounts(duty, 1UL << pHw->resolutionBits);
    if (ledc_set_duty(LEDC_LOW_SPEED_MODE, pHw->channel, level) == ESP_OK)
    {
        (void)ledc_update_duty(LEDC_LOW_SPEED_MODE, pHw->channel);
    }
    s_updateHold(pHw, level != 0U);
}

static uint32_t
s_pwmGetFrequencyHz
(
    void *pCtx
)
{
    const espIdfPwm_t *pHw = (const espIdfPwm_t *)pCtx;
    return (pHw != NULL && pHw->bConfigured)
               ? ledc_get_freq(LEDC_LOW_SPEED_MODE, pHw->timer)
               : 0U;
}

/** @brief Without a pulse, the pin keeps its level when the clocks stop. */
static void
s_updateHold
(
    espIdfPwm_t *pHw,
    bool         bPulses
)
{
    const uint32_t state = embrHalChipLock();
    embrHalSleepSetHold(&pHw->bHoldsClocks, pHw->bStarted && bPulses);
    embrHalChipUnlock(state);
}
