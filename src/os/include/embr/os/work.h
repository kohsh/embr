/**
 * @file work.h
 * @brief Functions that a task runs later: the way out of an interrupt, or of a lock.
 * @addtogroup embr_os
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/os/status.h>
#include <embr/os/task.h>
#include <embr/os/wait.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

struct embrOsWorkQueue;

/** @brief What a piece of work runs, in its queue's task. It may wait, and so hold up what
 *  is behind it. @since os 2.0.0 */
typedef void (*embrOsWorkFn_t)(void *pCtx);

/** @brief A piece of work. Set it up with embrOsWorkInit(). @since os 2.0.0 */
typedef struct embrOsWork
{
    struct embrOsWork      *pNext;
    struct embrOsWorkQueue *pQueue;
    embrOsWorkFn_t          fn; /**< NULL when it isn't set up. */
    void                   *pCtx;
    uint64_t                atMs;
    uint32_t                state;
    uint32_t cancelling; /**< How many do; it isn't taken meanwhile. */
} embrOsWork_t;

/** @brief A task and what it is to run. Zero it, or make it static. @since os 2.0.0 */
typedef struct embrOsWorkQueue
{
    embrOsTaskObj_t      task;
    embrOsSpinLock_t     lock;
    embrOsWork_t        *pReady;
    embrOsWork_t        *pDelayed; /**< The next one first. */
    embrOsWork_t        *pRunning;
    embrOsWaitListHead_t cancellers;
    uint32_t             runs; /**< 0 when it isn't started. */
} embrOsWorkQueue_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Starts a queue's task.
 * @param pQueue     Its memory, until embrOsWorkQueueStop().
 * @param pCfg       The task's name, priority and core; the rest is ignored.
 * @param pStack     From EMBR_OS_STACK(), for the biggest piece of work.
 * @param stackBytes Its size.
 * @return embrOsTaskStart()'s.
 * @since os 2.0.0
 */
EMBR_OS_MUST_CHECK embrOsStatus_t embrOsWorkQueueStart(
    embrOsWorkQueue_t        *pQueue,
    const embrOsTaskConfig_t *pCfg,
    void                     *pStack,
    size_t                    stackBytes
);

/** @brief Ends the queue's task after what it runs now, and drops the rest. From another
 *  task, and when nobody submits to it any more. @since os 2.0.0 */
EMBR_OS_MUST_CHECK embrOsStatus_t
embrOsWorkQueueStop(embrOsWorkQueue_t *pQueue, uint32_t timeoutMs);

/** @brief Sets a piece of work up, for @p pQueue's task to run. Before it is submitted; the
 *  queue needn't be started yet. @since os 2.0.0 */
embrOsStatus_t embrOsWorkInit(
    embrOsWork_t      *pWork,
    embrOsWorkQueue_t *pQueue,
    embrOsWorkFn_t     fn,
    void              *pCtx
);

/**
 * @brief Runs @p pWork after what is there already. If it waits already, that is enough, and
 *        it runs once; if it runs now, it runs again. From anywhere.
 * @return #EMBR_OS_DELETED while somebody cancels it.
 * @since os 2.0.0
 */
embrOsStatus_t embrOsWorkSubmit(embrOsWork_t *pWork);

/** @brief Runs @p pWork in @p delayMs, in place of when it was to run before. From anywhere.
 *  @since os 2.0.0 */
embrOsStatus_t embrOsWorkSubmitIn(embrOsWork_t *pWork, uint32_t delayMs);

/**
 * @brief Makes sure that @p pWork doesn't run, and won't: its memory is the caller's again.
 *        Waits for it if it runs now, unless it is the one that asks. From a task.
 * @return #EMBR_OS_DELETED if the task that asks is asked to stop while it waits: then it may
 *         still run.
 * @since os 2.0.0
 */
embrOsStatus_t embrOsWorkCancel(embrOsWork_t *pWork);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_os */
