/**
 * @file async_gate.h
 * @brief Who may use a peripheral: a blocking call, a transfer that ends in an
 *        interrupt, or a cancel that waits for that interrupt.
 *
 * Every function here runs with embrHalChipLock() held, and so does whatever
 * starts and stops the hardware: then no cancel comes between the decision to start
 * and the start. The callback runs without the lock:
 *
 *   interrupt: lock, ask what is done, embrHalAsyncFinish(), unlock,
 *              call back, lock, embrHalAsyncCalledBack(), unlock
 *   cancel:    lock, embrHalAsyncCancelBegin(), stop the hardware,
 *              unlock and lock while embrHalAsyncIsCallingBack(),
 *              embrHalAsyncCancelEnd(), unlock
 */

#pragma once

/* ==== Application Includes ================================================ */
#include "sleep_hold.h"

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

/* ==== Type Definitions ==================================================== */

/** @brief What a peripheral is doing. */
typedef enum embrHalAsyncMode
{
    EMBR_HAL_ASYNC_IDLE = 0U,
    EMBR_HAL_ASYNC_BLOCKING,   /**< A task polls it. */
    EMBR_HAL_ASYNC_RUNNING,    /**< An interrupt will end it. */
    EMBR_HAL_ASYNC_CANCELLING, /**< Stopped; the last callback may still run. */
} embrHalAsyncMode_t;

/**
 * @brief One peripheral's state. It holds the chip's clocks (`sleep_hold.h`) while it is
 *        taken, and once more for each callback that runs.
 */
typedef struct embrHalAsyncGate
{
    embrHalAsyncMode_t mode;
    /** Callbacks that run now: one, or two if one started a transfer that is over. */
    uint32_t callbacks;
} embrHalAsyncGate_t;

/* ==== Inline Functions ==================================================== */

/** @brief Takes the peripheral for a blocking call or a transfer. False if it is taken. */
static inline bool
embrHalAsyncBegin(
    embrHalAsyncGate_t *pGate,
    embrHalAsyncMode_t  mode
)
{
    if (pGate->mode != EMBR_HAL_ASYNC_IDLE)
    {
        return false;
    }
    pGate->mode = mode;
    embrHalSleepHoldClocks();
    return true;
}

/** @brief Gives it back after a blocking call, or when a transfer couldn't start. */
static inline void
embrHalAsyncEnd(
    embrHalAsyncGate_t *pGate
)
{
    pGate->mode = EMBR_HAL_ASYNC_IDLE;
    embrHalSleepReleaseClocks();
}

/**
 * @brief For the interrupt: the transfer is over. The peripheral is free before the
 *        callback runs, so that the callback can start the next one.
 * @return False if it was cancelled or never ran: then nothing is called.
 */
static inline bool
embrHalAsyncFinish(
    embrHalAsyncGate_t *pGate
)
{
    if (pGate->mode != EMBR_HAL_ASYNC_RUNNING)
    {
        return false;
    }
    pGate->mode = EMBR_HAL_ASYNC_IDLE;
    pGate->callbacks++; // The hold passes from the transfer to its callback
    return true;
}

/** @brief embrHalAsyncFinish() for a transfer that goes on after the callback. */
static inline bool
embrHalAsyncPass(
    embrHalAsyncGate_t *pGate
)
{
    if (pGate->mode != EMBR_HAL_ASYNC_RUNNING)
    {
        return false;
    }
    pGate->callbacks++;
    embrHalSleepHoldClocks();
    return true;
}

/** @brief For the interrupt: the callback has returned. */
static inline void
embrHalAsyncCalledBack(
    embrHalAsyncGate_t *pGate
)
{
    pGate->callbacks--;
    embrHalSleepReleaseClocks();
}

/**
 * @brief Keeps everyone out, also a callback on the other core that wants to start
 *        the next transfer. The caller then stops the hardware.
 * @return False if there is nothing to cancel: a task polls the peripheral, or
 *         another one is cancelling.
 */
static inline bool
embrHalAsyncCancelBegin(
    embrHalAsyncGate_t *pGate
)
{
    if (pGate->mode == EMBR_HAL_ASYNC_BLOCKING ||
        pGate->mode == EMBR_HAL_ASYNC_CANCELLING)
    {
        return false;
    }
    if (pGate->mode == EMBR_HAL_ASYNC_IDLE)
    {
        embrHalSleepHoldClocks(); // A running transfer has one already
    }
    pGate->mode = EMBR_HAL_ASYNC_CANCELLING;
    return true;
}

/** @brief True while a callback runs, on another core. */
static inline bool
embrHalAsyncIsCallingBack(
    const embrHalAsyncGate_t *pGate
)
{
    return pGate->callbacks != 0U;
}

/** @brief Frees the peripheral: no callback of the cancelled transfer will run. */
static inline void
embrHalAsyncCancelEnd(
    embrHalAsyncGate_t *pGate
)
{
    pGate->mode = EMBR_HAL_ASYNC_IDLE;
    embrHalSleepReleaseClocks();
}
