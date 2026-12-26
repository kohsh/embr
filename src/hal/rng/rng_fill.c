/**
 * @file rng_fill.c
 * @brief embrHalRngFill(): one task at a time, from the chip's generator. It has no
 *        object that could hold a lock, so the lock is here.
 */

/* ==== Application Includes ================================================ */
#include "../irq/chip.h"
#include "rng_source.h"

/* ==== Library Includes ==================================================== */
#include <embr/hal/lock.h>

/* ==== Static Variables ==================================================== */

static embrHalRngSource_t s_source = {.pPort = &embrHalChipRngPort};
#if EMBR_HAL_THREAD_SAFE
static embrHalLock_t s_lock;
static bool          s_bLockReady = false;
#else
static bool s_bTaken = false;
#endif

/* ==== Forward Declarations ================================================ */

static bool s_take(uint32_t timeoutMs);
static void s_give(void);

/* ==== Function Implementations ============================================ */

embrHalStatus_t
embrHalRngFill
(
    void    *pOut,
    size_t   len,
    uint32_t timeoutMs
)
{
    if (pOut == NULL)
    {
        return EMBR_HAL_INVALID;
    }
    if (len == 0U)
    {
        return EMBR_HAL_OK;
    }
    if (!s_take(timeoutMs))
    {
        return EMBR_HAL_BUSY;
    }
    const embrHalStatus_t status =
        embrHalRngSourceFill(&s_source, (uint8_t *)pOut, len, timeoutMs);
    s_give();
    return status;
}

/* ==== Static Function Implementations ===================================== */

#if EMBR_HAL_THREAD_SAFE

static bool
s_take
(
    uint32_t timeoutMs
)
{
    const uint32_t state = embrHalChipLock();
    if (!s_bLockReady)
    {
        embrHalLockInit(&s_lock);
        s_bLockReady = true;
    }
    embrHalChipUnlock(state);
    return embrHalLockTake(&s_lock, timeoutMs);
}

static void
s_give
(
    void
)
{
    embrHalLockGive(&s_lock);
}

#else

/** @brief Without locks nobody waits: polling could keep the task it waits for from running. */
static bool
s_take
(
    uint32_t timeoutMs
)
{
    (void)timeoutMs;
    const uint32_t state = embrHalChipLock();
    const bool     bFree = !s_bTaken;
    s_bTaken             = true;
    embrHalChipUnlock(state);
    return bFree;
}

static void
s_give
(
    void
)
{
    const uint32_t state = embrHalChipLock();
    s_bTaken             = false;
    embrHalChipUnlock(state);
}

#endif
