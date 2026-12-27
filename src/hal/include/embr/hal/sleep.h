/**
 * @file sleep.h
 * @brief Stops the core until there is something to do.
 * @addtogroup embr_hal
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/status.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/**
 * @brief Whether what embrHalSleepUntil() waits for has happened. Called with this
 *        core's interrupts off: only looks at what an interrupt has left.
 * @since hal 3.0.0
 */
typedef bool (*embrHalSleepIsOverFn_t)(void *pCtx);

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Stops this core until @p isOver says true. From the program without an OS, with
 *        interrupts on.
 *
 * Every interrupt of this core wakes it, runs, and has @p isOver asked again: a timer, a
 * pin, the end of a transfer, and the tick, so at least once a millisecond. An interrupt
 * between the question and the stop isn't missed. Clocks and peripherals go on, and
 * nothing has to be set up again.
 *
 * Under an OS a task waits for a semaphore instead, so that others can run.
 *
 * @param isOver    What to wait for.
 * @param pCtx      Handed to @p isOver.
 * @param timeoutMs Gives up after that long; EMBR_HAL_WAIT_FOREVER never does.
 * @return #EMBR_HAL_OK once @p isOver said true, #EMBR_HAL_TIMEOUT, or
 *         #EMBR_HAL_INVALID without @p isOver.
 * @since hal 3.0.0
 */
embrHalStatus_t embrHalSleepUntil(
    embrHalSleepIsOverFn_t isOver,
    void                  *pCtx,
    uint32_t               timeoutMs
);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_hal */
