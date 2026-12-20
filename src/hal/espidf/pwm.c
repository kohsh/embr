/**
 * @file pwm.c
 * @brief ESP-IDF LEDC PWM channel HAL implementation (opaque handle).
 *
 * The interface's timer semantics map onto LEDC as follows:
 * - `timerId` selects the LEDC timer (`timerId % SOC_LEDC_TIMER_NUM`); the
 *   LEDC channel is `(timerId * 4 + channel) % SOC_LEDC_CHANNEL_NUM`.
 * - The counter clock is a nominal 80 MHz divided by `prescaler + 1`, one
 *   period is `period + 1` counts: the output frequency is
 *   `80 MHz / ((prescaler + 1) * (period + 1))`.
 * - LEDC counts in powers of two, so the duty resolution is the largest
 *   `2^bits <= period + 1` and the raw compare value is scaled to it
 *   (`compare >= period + 1` is fully on).
 */

/* ==== Application Includes ================================================ */
#include <embr/hal/pwm.h>

/* ==== System Includes ===================================================== */
#include <driver/ledc.h>
#include <soc/soc_caps.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Internal Macros ===================================================== */

/** @brief The nominal counter clock the prescaler divides. */
#define ESPIDF_PWM_NOMINAL_CLK_HZ (80000000ULL)

/* ==== Internal Types ====================================================== */

typedef struct espIdfPwm
{
    ledc_timer_t   timer;
    ledc_channel_t channel;
    uint32_t       period;
    uint32_t       resolutionBits;
    bool           bConfigured;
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

static uint32_t s_resolutionBits(uint32_t counts);
static uint32_t s_scaleDuty(const espIdfPwm_t *pHw, uint32_t cmp);
static bool     s_pwmStart(void *pCtx);
static void     s_pwmSetCompare(void *pCtx, uint32_t cmp);

/* ==== Static Constants ==================================================== */

static const embrHalPwmOps_t espIdfPwmOps = {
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
        pCfg->channel > EMBR_HAL_PWM_CH_4)
    {
        return false;
    }

    const uint64_t counts = (uint64_t)pCfg->period + 1ULL;
    const uint64_t div    = (uint64_t)pCfg->prescaler + 1ULL;
    const uint64_t freqHz = ESPIDF_PWM_NOMINAL_CLK_HZ / (div * counts);
    if (counts < 2ULL || counts > 0xFFFFFFFFULL || freqHz == 0ULL ||
        freqHz > 0xFFFFFFFFULL)
    {
        return false;
    }

    espIdfPwm_t *pHw = (espIdfPwm_t *)(void *)pObj->storage;
    memset(pHw, 0, sizeof(*pHw));
    pHw->timer   = (ledc_timer_t)(pCfg->timerId % (uint32_t)SOC_LEDC_TIMER_NUM);
    pHw->channel = (ledc_channel_t)(((uint32_t)pCfg->timerId * 4U +
                                     (uint32_t)pCfg->channel) %
                                    (uint32_t)SOC_LEDC_CHANNEL_NUM);
    pHw->period  = pCfg->period;
    pHw->resolutionBits = s_resolutionBits((uint32_t)counts);

    const ledc_timer_config_t timerCfg = {
        .speed_mode      = LEDC_LOW_SPEED_MODE,
        .duty_resolution = (ledc_timer_bit_t)pHw->resolutionBits,
        .timer_num       = pHw->timer,
        .freq_hz         = (uint32_t)freqHz,
        .clk_cfg         = LEDC_AUTO_CLK,
    };
    if (ledc_timer_config(&timerCfg) != ESP_OK)
    {
        return false;
    }
    /* Generation begins at start(). */
    (void)ledc_timer_pause(LEDC_LOW_SPEED_MODE, pHw->timer);

    const ledc_channel_config_t chanCfg = {
        .gpio_num   = (int)pCfg->pin.pin,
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

    embrHalGpioAfPin_t afPin = pCfg->pin;
    afPin.alternate          = 0U; /* LEDC owns the GPIO matrix route. */
    if (!embrHalGpioConfigureAf(&afPin))
    {
        return false;
    }

    pHw->bConfigured = true;
    pObj->iface.pOps = &espIdfPwmOps;
    pObj->iface.pCtx = pHw;
    return true;
}

/* ==== Static Function Implementations ===================================== */

static uint32_t
s_resolutionBits
(
    uint32_t counts
)
{
    uint32_t bits = 1U;
    while ((bits < (uint32_t)SOC_LEDC_TIMER_BIT_WIDTH) &&
           ((2ULL << bits) <= (uint64_t)counts))
    {
        ++bits;
    }
    return bits;
}

static uint32_t
s_scaleDuty
(
    const espIdfPwm_t *pHw,
    uint32_t           cmp
)
{
    const uint64_t counts = (uint64_t)pHw->period + 1ULL;
    const uint64_t full   = 1ULL << pHw->resolutionBits;
    if ((uint64_t)cmp >= counts)
    {
        return (uint32_t)full;
    }
    return (uint32_t)(((uint64_t)cmp * full) / counts);
}

static bool
s_pwmStart
(
    void *pCtx
)
{
    const espIdfPwm_t *pHw = (const espIdfPwm_t *)pCtx;
    if (pHw == NULL || !pHw->bConfigured)
    {
        return false;
    }
    return ledc_timer_resume(LEDC_LOW_SPEED_MODE, pHw->timer) == ESP_OK;
}

static void
s_pwmSetCompare
(
    void    *pCtx,
    uint32_t cmp
)
{
    const espIdfPwm_t *pHw = (const espIdfPwm_t *)pCtx;
    if (pHw == NULL || !pHw->bConfigured)
    {
        return;
    }
    if (ledc_set_duty(
            LEDC_LOW_SPEED_MODE, pHw->channel, s_scaleDuty(pHw, cmp)
        ) == ESP_OK)
    {
        (void)ledc_update_duty(LEDC_LOW_SPEED_MODE, pHw->channel);
    }
}
