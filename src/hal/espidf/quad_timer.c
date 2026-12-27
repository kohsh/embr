/**
 * @file quad_timer.c
 * @brief ESP-IDF PCNT quadrature encoder timer HAL implementation (opaque
 *        handle).
 *
 * One PCNT unit with two channels decodes A/B in 4x mode (every edge of
 * either input). The unit accumulates past its +/-32767 hardware limits, so
 * the 16-bit count wraps like a 16-bit timer counter. `unit` is ignored:
 * the PCNT driver allocates a free unit. `icFilter` (0..15) sets the glitch
 * filter in 625 ns steps (0 = off, 15 = 9.375 us).
 */

/* ==== Application Includes ================================================ */
#include "../irq/chip.h"
#include "../irq/sleep_hold.h"
#include "pin_route.h"

#include <embr/hal/quad_timer.h>

/* ==== System Includes ===================================================== */
#include <driver/pulse_cnt.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Internal Macros ===================================================== */

#define ESPIDF_QUAD_LIMIT (32767)
/** @brief The longest pulse the filter can swallow: 1023 ticks of 80 MHz. */
#define ESPIDF_QUAD_FILTER_MAX_NS (12787U)

/* ==== Internal Types ====================================================== */

typedef struct espIdfQuadTimer
{
    pcnt_unit_handle_t    unit;
    pcnt_channel_handle_t chanA;
    pcnt_channel_handle_t chanB;
    int32_t               countOffset;
    bool                  bStarted;
    bool bHoldsClocks; /**< It misses what turns while they stop. */
} espIdfQuadTimer_t;

_Static_assert(
    sizeof(espIdfQuadTimer_t) <= EMBR_HAL_QUAD_TIMER_STORAGE_SIZE,
    "EMBR_HAL_QUAD_TIMER_STORAGE_SIZE is too small"
);
_Static_assert(
    _Alignof(espIdfQuadTimer_t) <= 8U,
    "espIdfQuadTimer_t alignment exceeds storage alignment"
);
_Static_assert(
    (offsetof(embrHalQuadTimerObj_t, storage) % 8U) == 0U,
    "embrHalQuadTimerObj_t.storage must be 8-byte aligned"
);

/* ==== Forward Declarations ================================================ */

static bool s_newChannel(
    pcnt_unit_handle_t     unit,
    int                    edgePin,
    int                    levelPin,
    pcnt_channel_handle_t *pOut
);
static int32_t  s_rawCount(const espIdfQuadTimer_t *pHw);
static bool     s_quadStart(void *pCtx);
static uint16_t s_quadGetCount(void *pCtx);
static void     s_quadSetCount(void *pCtx, uint16_t count);

/* ==== Static Constants ==================================================== */

static const embrHalQuadTimerOps_t espIdfQuadTimerOps = {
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
    if (pObj == NULL || pCfg == NULL || !embrHalEspIdfPinIsValid(pCfg->pinA) ||
        !embrHalEspIdfPinIsValid(pCfg->pinB) || pCfg->pinA == pCfg->pinB)
    {
        return false;
    }

    espIdfQuadTimer_t *pHw = (espIdfQuadTimer_t *)(void *)pObj->storage;
    memset(pHw, 0, sizeof(*pHw));

    const pcnt_unit_config_t unitCfg = {
        .low_limit     = -ESPIDF_QUAD_LIMIT,
        .high_limit    = ESPIDF_QUAD_LIMIT,
        .intr_priority = 0,
        .flags         = {.accum_count = 1U},
    };
    if (pcnt_new_unit(&unitCfg, &pHw->unit) != ESP_OK)
    {
        return false;
    }

    if (pCfg->glitchNs > 0U)
    {
        const pcnt_glitch_filter_config_t filterCfg = {
            .max_glitch_ns = (pCfg->glitchNs < ESPIDF_QUAD_FILTER_MAX_NS)
                                 ? pCfg->glitchNs
                                 : ESPIDF_QUAD_FILTER_MAX_NS,
        };
        (void)pcnt_unit_set_glitch_filter(pHw->unit, &filterCfg);
    }

    const int pinA = (int)embrHalPinNumber(pCfg->pinA);
    const int pinB = (int)embrHalPinNumber(pCfg->pinB);
    if (!s_newChannel(pHw->unit, pinA, pinB, &pHw->chanA) ||
        !s_newChannel(pHw->unit, pinB, pinA, &pHw->chanB))
    {
        return false;
    }
    /* Channel B decodes the opposite phase relationship. */
    (void)pcnt_channel_set_edge_action(
        pHw->chanB, PCNT_CHANNEL_EDGE_ACTION_INCREASE,
        PCNT_CHANNEL_EDGE_ACTION_DECREASE
    );

    /* The overflow watch points make the driver accumulate past the limits. */
    (void)pcnt_unit_add_watch_point(pHw->unit, ESPIDF_QUAD_LIMIT);
    (void)pcnt_unit_add_watch_point(pHw->unit, -ESPIDF_QUAD_LIMIT);

    /* PCNT enables the pads' pull-ups; the configured pulls replace them. */
    if (!embrHalEspIdfPinTune(
            pCfg->pinA, EMBR_HAL_GPIO_PULL_UP, EMBR_HAL_GPIO_SPEED_LOW
        ) ||
        !embrHalEspIdfPinTune(
            pCfg->pinB, EMBR_HAL_GPIO_PULL_UP, EMBR_HAL_GPIO_SPEED_LOW
        ))
    {
        return false;
    }

    if (pcnt_unit_enable(pHw->unit) != ESP_OK ||
        pcnt_unit_clear_count(pHw->unit) != ESP_OK)
    {
        return false;
    }

    pObj->iface.pOps = &espIdfQuadTimerOps;
    pObj->iface.pCtx = pHw;
    return true;
}

/* ==== Static Function Implementations ===================================== */

static bool
s_newChannel
(
    pcnt_unit_handle_t     unit,
    int                    edgePin,
    int                    levelPin,
    pcnt_channel_handle_t *pOut
)
{
    const pcnt_chan_config_t chanCfg = {
        .edge_gpio_num  = edgePin,
        .level_gpio_num = levelPin,
    };
    if (pcnt_new_channel(unit, &chanCfg, pOut) != ESP_OK)
    {
        return false;
    }
    (void)pcnt_channel_set_edge_action(
        *pOut, PCNT_CHANNEL_EDGE_ACTION_DECREASE,
        PCNT_CHANNEL_EDGE_ACTION_INCREASE
    );
    (void)pcnt_channel_set_level_action(
        *pOut, PCNT_CHANNEL_LEVEL_ACTION_KEEP, PCNT_CHANNEL_LEVEL_ACTION_INVERSE
    );
    return true;
}

static int32_t
s_rawCount
(
    const espIdfQuadTimer_t *pHw
)
{
    int value = 0;
    if (pcnt_unit_get_count(pHw->unit, &value) != ESP_OK)
    {
        return 0;
    }
    return (int32_t)value;
}

static bool
s_quadStart
(
    void *pCtx
)
{
    espIdfQuadTimer_t *pHw = (espIdfQuadTimer_t *)pCtx;
    if (pHw == NULL || pHw->unit == NULL)
    {
        return false;
    }
    if (!pHw->bStarted)
    {
        if (pcnt_unit_start(pHw->unit) != ESP_OK)
        {
            return false;
        }
        pHw->bStarted        = true;
        const uint32_t state = embrHalChipLock();
        embrHalSleepSetHold(&pHw->bHoldsClocks, true);
        embrHalChipUnlock(state);
    }
    return true;
}

static uint16_t
s_quadGetCount
(
    void *pCtx
)
{
    const espIdfQuadTimer_t *pHw = (const espIdfQuadTimer_t *)pCtx;
    if (pHw == NULL || pHw->unit == NULL)
    {
        return 0U;
    }
    return (uint16_t)(uint32_t)(s_rawCount(pHw) + pHw->countOffset);
}

static void
s_quadSetCount
(
    void    *pCtx,
    uint16_t count
)
{
    espIdfQuadTimer_t *pHw = (espIdfQuadTimer_t *)pCtx;
    if (pHw == NULL || pHw->unit == NULL)
    {
        return;
    }
    pHw->countOffset = (int32_t)count - s_rawCount(pHw);
}
