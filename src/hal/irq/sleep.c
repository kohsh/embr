/**
 * @file sleep.c
 * @brief embrHalSleepUntil() on every chip.
 */

/* ==== Application Includes ================================================ */
#include "sleep.h"

/* ==== Library Includes ==================================================== */
#include <embr/hal/lock.h>
#include <embr/hal/system.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Internal Types ====================================================== */

typedef struct sleepWait
{
    embrHalSleepIsOverFn_t isOver;
    void                  *pCtx;
    uint32_t               startMs;
    uint32_t               timeoutMs;
    embrHalStatus_t        status; /**< Once there is no reason to sleep. */
} sleepWait_t;

/* ==== Forward Declarations ================================================ */

static bool s_isAwake(void *pCtx);

/* ==== Function Implementations ============================================ */

embrHalStatus_t
embrHalSleepUntil
(
    embrHalSleepIsOverFn_t isOver,
    void                  *pCtx,
    uint32_t               timeoutMs
)
{
    if (isOver == NULL)
    {
        return EMBR_HAL_INVALID;
    }
    sleepWait_t wait = {
        .isOver    = isOver,
        .pCtx      = pCtx,
        .startMs   = embrHalSystemGetTickMs(),
        .timeoutMs = timeoutMs,
        .status    = EMBR_HAL_BUSY,
    };
    while (!embrHalChipSleepUnless(s_isAwake, &wait))
    {
    }
    return wait.status;
}

/* ==== Static Function Implementations ===================================== */

/** @brief The time is looked at with interrupts off too: the last tick can't slip by. */
static bool
s_isAwake
(
    void *pCtx
)
{
    sleepWait_t *pWait = (sleepWait_t *)pCtx;
    if (pWait->isOver(pWait->pCtx))
    {
        pWait->status = EMBR_HAL_OK;
        return true;
    }
    if (pWait->timeoutMs != EMBR_HAL_WAIT_FOREVER &&
        (embrHalSystemGetTickMs() - pWait->startMs) >= pWait->timeoutMs)
    {
        pWait->status = EMBR_HAL_TIMEOUT;
        return true;
    }
    return false;
}
