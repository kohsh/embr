/**
 * @file quad_timer.c
 * @brief RP2350 PIO quadrature encoder timer HAL implementation (opaque handle).
 */

/* ==== Application Includes ================================================ */
#include <embr/hal/quad_timer.h>

/* ==== Generated PIO Header ================================================ */
#include "quadrature_encoder.pio.h"

/* ==== System Includes ===================================================== */
#include <hardware/gpio.h>
#include <hardware/pio.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Internal Types ====================================================== */

typedef struct rp2350QuadTimer
{
    PIO      pio;
    uint32_t sm;
    uint32_t rawCount;
    int32_t  countOffset;
    bool     bStarted;
} rp2350QuadTimer_t;

_Static_assert(
    sizeof(rp2350QuadTimer_t) <= EMBR_HAL_QUAD_TIMER_STORAGE_SIZE,
    "EMBR_HAL_QUAD_TIMER_STORAGE_SIZE is too small"
);
_Static_assert(
    _Alignof(rp2350QuadTimer_t) <= 8U,
    "rp2350QuadTimer_t alignment exceeds storage alignment"
);
_Static_assert(
    (offsetof(embrHalQuadTimerObj_t, storage) % 8U) == 0U,
    "embrHalQuadTimerObj_t.storage must be 8-byte aligned"
);

/* ==== Private Variables =================================================== */

static bool     s_pioLoaded[2] = {false, false};
static uint32_t s_pioOffset[2] = {0U, 0U};

/* ==== Forward Declarations ================================================ */

static bool     s_quadStart(void *pCtx);
static uint16_t s_quadGetCount(void *pCtx);
static void     s_quadSetCount(void *pCtx, uint16_t count);

/* ==== Static Constants ==================================================== */

static const embrHalQuadTimerOps_t rp2350QuadTimerOps = {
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
    if (pObj == NULL || pCfg == NULL ||
        pCfg->pinA.port != EMBR_HAL_GPIO_PORT_FLAT ||
        pCfg->pinB.port != EMBR_HAL_GPIO_PORT_FLAT ||
        pCfg->pinB.pin != (uint8_t)(pCfg->pinA.pin + 1U))
    {
        return false;
    }

    const uint32_t pioIdx = (pCfg->timerId >= 4U) ? 1U : 0U;
    const uint32_t sm     = (uint32_t)(pCfg->timerId % 4U);
    PIO            pio    = (pioIdx == 0U) ? pio0 : pio1;

    embrHalGpioAfPin_t afA = pCfg->pinA;
    embrHalGpioAfPin_t afB = pCfg->pinB;
    if (afA.alternate == 0U)
    {
        afA.alternate =
            (uint8_t)((pioIdx == 0U) ? GPIO_FUNC_PIO0 : GPIO_FUNC_PIO1);
    }
    if (afB.alternate == 0U)
    {
        afB.alternate = afA.alternate;
    }
    if (!embrHalGpioConfigureAf(&afA) || !embrHalGpioConfigureAf(&afB))
    {
        return false;
    }

    if (!s_pioLoaded[pioIdx])
    {
        if (!pio_can_add_program(pio, &quadrature_encoder_program))
        {
            return false;
        }
        const int off = pio_add_program(pio, &quadrature_encoder_program);
        if (off < 0)
        {
            return false;
        }
        s_pioOffset[pioIdx] = (uint32_t)off;
        s_pioLoaded[pioIdx] = true;
    }

    pio_sm_claim(pio, sm);
    quadrature_encoder_program_init(
        pio, sm, s_pioOffset[pioIdx], pCfg->pinA.pin, 1.0f
    );

    rp2350QuadTimer_t *pHw = (rp2350QuadTimer_t *)(void *)pObj->storage;
    memset(pHw, 0, sizeof(*pHw));
    pHw->pio = pio;
    pHw->sm  = sm;

    pObj->iface.pOps = &rp2350QuadTimerOps;
    pObj->iface.pCtx = pHw;
    return true;
}

/* ==== Static Function Implementations ===================================== */

static void
s_drainRxFifo
(
    rp2350QuadTimer_t *pHw
)
{
    while (!pio_sm_is_rx_fifo_empty(pHw->pio, pHw->sm))
    {
        pHw->rawCount = pio_sm_get(pHw->pio, pHw->sm);
    }
}

static bool
s_quadStart
(
    void *pCtx
)
{
    rp2350QuadTimer_t *pHw = (rp2350QuadTimer_t *)pCtx;
    if (pHw == NULL || pHw->pio == NULL)
    {
        return false;
    }
    pio_sm_set_enabled(pHw->pio, pHw->sm, true);
    pHw->bStarted = true;
    return true;
}

static uint16_t
s_quadGetCount
(
    void *pCtx
)
{
    rp2350QuadTimer_t *pHw = (rp2350QuadTimer_t *)pCtx;
    if (pHw == NULL || pHw->pio == NULL)
    {
        return 0U;
    }
    s_drainRxFifo(pHw);
    return (uint16_t)((int32_t)pHw->rawCount + pHw->countOffset);
}

static void
s_quadSetCount
(
    void    *pCtx,
    uint16_t count
)
{
    rp2350QuadTimer_t *pHw = (rp2350QuadTimer_t *)pCtx;
    if (pHw == NULL || pHw->pio == NULL)
    {
        return;
    }
    s_drainRxFifo(pHw);
    pHw->countOffset = (int32_t)count - (int32_t)pHw->rawCount;
}
