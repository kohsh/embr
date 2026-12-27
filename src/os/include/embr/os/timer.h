/**
 * @file timer.h
 * @brief Functions that run at a time, once or again and again, in a work queue's task.
 *
 * They are for milliseconds and may wait. For microseconds, in an interrupt, there is
 * embrHalTimer_t.
 * @addtogroup embr_os
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/os/status.h>
#include <embr/os/work.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/** @brief A timer. Set it up with embrOsTimerInit(). @since os 2.0.0 */
typedef struct embrOsTimer
{
    embrOsWork_t       work;
    embrOsWorkQueue_t *pQueue;
    embrOsWorkFn_t     fn;
    void              *pCtx;
    uint64_t           dueMs;
    uint32_t           periodMs;
    uint32_t           generation; /**< One more with each start and stop. */
} embrOsTimer_t;

/* ==== Public Function Declarations ======================================== */

/** @brief Sets a timer up, stopped. @p fn will run in @p pQueue's task. @since os 2.0.0 */
embrOsStatus_t embrOsTimerInit(
    embrOsTimer_t     *pTimer,
    embrOsWorkQueue_t *pQueue,
    embrOsWorkFn_t     fn,
    void              *pCtx
);

/**
 * @brief Starts a timer, or starts it over. From anywhere, also from its own function.
 * @param pTimer   The timer.
 * @param delayMs  The first time, from now.
 * @param periodMs Then every so often, without drift; 0 is once.
 * @since os 2.0.0
 */
embrOsStatus_t
embrOsTimerStart(embrOsTimer_t *pTimer, uint32_t delayMs, uint32_t periodMs);

/** @brief Stops a timer. When this returns, its function doesn't run and won't, unless it is
 *  the function that asks. From a task. @since os 2.0.0 */
embrOsStatus_t embrOsTimerStop(embrOsTimer_t *pTimer);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_os */
