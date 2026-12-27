/**
 * @file legacy.h
 * @brief Standalone portable OS abstraction interface with opaque handles and
 *        backend factory.
 *
 * Completely separate from hardware abstraction (`embr::hal`).
 * Isolates both portable peripheral drivers and application tasks from any
 * concrete RTOS headers (FreeRTOS, Zephyr, CMSIS-RTOS2, etc.), handle types, or
 * kernel syscalls. Concrete OS backends implement the `embrOsCreate()` factory
 * behind `embr::os_freertos` based on `EMBR_OS_BACKEND`.
 *
 * @addtogroup embr_os
 * @brief Target-swappable C11 OS interface (`embr::os`) and
 *        backend implementations (`embr::os_freertos`, currently FreeRTOS via
 *        `EMBR_OS_BACKEND=freertos`).
 * @{
 */
#pragma once

#ifdef EMBR_OS_OS_H
#error "embr/os/os.h and embr/os/legacy.h don't mix in one file"
#endif
/** @brief This file is included, and `os.h` can't be. @since os 2.0.0 */
#define EMBR_OS_LEGACY_H

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/**
 * @brief Sentinel timeout indicating an indefinite blocking wait.
 * @since os 1.0.0
 */
#ifndef EMBR_OS_WAIT_FOREVER
#define EMBR_OS_WAIT_FOREVER (0xFFFFFFFFU)
#endif

/* ==== Macros ============================================================== */

/**
 * @brief Evaluates to true when @p pOs is bound and its vtable implements
 *        operation @p op.
 *
 * Shared null-check used by every `embrOs*()` dispatch wrapper below so an
 * unbound handle or a backend lacking an operation degrades to the wrapper's
 * documented default instead of faulting.
 *
 * @param pOs Pointer to a `embrOs_t` (may be NULL).
 * @param op  Name of the `embrOsOps_t` member to check.
 * @since os 1.0.0
 */
#define EMBR_OS_HAS_OP(pOs, op)                                                \
    (((pOs) != NULL) && ((pOs)->pOps != NULL) && ((pOs)->pOps->op != NULL))

/* ==== Types =============================================================== */

/** @name Strongly-Typed Opaque OS Handle Types
 * Incomplete struct declarations hiding concrete OS handle implementations.
 * @{ */
/** Opaque mutual-exclusion lock handle. @since os 1.0.0 */
typedef struct embrOsMutex embrOsMutex_t;
/** Opaque binary semaphore handle. @since os 1.0.0 */
typedef struct embrOsSem embrOsSem_t;
/** Opaque FIFO message queue handle. @since os 1.0.0 */
typedef struct embrOsQueue embrOsQueue_t;
/** Opaque OS task/thread handle. @since os 1.0.0 */
typedef struct embrOsTask embrOsTask_t;
/** @} */

/** @brief Portable task entry point signature. @since os 1.0.0 */
typedef void (*embrOsTaskFn_t)(void *pArg);

/** @brief Portable OS heap telemetry snapshot. @since os 1.0.0 */
typedef struct embrOsHeapStats
{
    /** Current free OS heap in bytes. */
    uint32_t freeBytes;
    /** Minimum free OS heap recorded since boot. */
    uint32_t minEverFreeBytes;
} embrOsHeapStats_t;

/**
 * @brief Operations table for OS scheduling, timing, synchronization, and
 *        telemetry.
 * @since os 1.0.0
 */
typedef struct embrOsOps
{
    /* Timing & Scheduler */
    bool (*isSchedulerRunning)(void *pCtx);
    void (*startScheduler)(void *pCtx);
    uint32_t (*nowMs)(void *pCtx);
    void (*delayMs)(void *pCtx, uint32_t ms);
    void (*delayUntilMs)(void *pCtx, uint32_t *pLastWakeMs, uint32_t periodMs);
    void (*enterCritical)(void *pCtx);
    void (*exitCritical)(void *pCtx);

    /* Binary Semaphores */
    embrOsSem_t *(*semCreateBinary)(void *pCtx);
    bool (*semTake)(void *pCtx, embrOsSem_t *pSem, uint32_t timeoutMs);
    void (*semGive)(void *pCtx, embrOsSem_t *pSem);
    void (*semGiveFromIsr)(void *pCtx, embrOsSem_t *pSem);

    /* Mutexes */
    embrOsMutex_t *(*mutexCreate)(void *pCtx);
    bool (*mutexLock)(void *pCtx, embrOsMutex_t *pMutex, uint32_t timeoutMs);
    void (*mutexUnlock)(void *pCtx, embrOsMutex_t *pMutex);

    /* Queues */
    embrOsQueue_t *(*queueCreate)(void *pCtx, size_t capacity, size_t itemSize);
    bool (*queueSend)(
        void          *pCtx,
        embrOsQueue_t *pQueue,
        const void    *pItem,
        uint32_t       timeoutMs
    );
    bool (*queueReceive)(
        void          *pCtx,
        embrOsQueue_t *pQueue,
        void          *pItemOut,
        uint32_t       timeoutMs
    );

    /* Tasks & Direct Notifications */
    embrOsTask_t *(*taskCreate)(
        void          *pCtx,
        embrOsTaskFn_t entry,
        const char    *pName,
        uint32_t       stackWords,
        void          *pArg,
        uint32_t       priority
    );
    embrOsTask_t *(*taskCurrent)(void *pCtx);
    uint32_t (*taskNotifyTake)(void *pCtx, uint32_t timeoutMs);
    void (*taskNotifyGive)(void *pCtx, embrOsTask_t *pTask);
    void (*taskNotifyGiveFromIsr)(void *pCtx, embrOsTask_t *pTask);

    /* Telemetry */
    void (*getHeapStats)(void *pCtx, embrOsHeapStats_t *pOutStats);
    uint16_t (*getTaskStackHwm)(void *pCtx, embrOsTask_t *pTask);
} embrOsOps_t;

/**
 * @brief Bound OS interface handle (vtable + optional backend context).
 * @since os 1.0.0
 */
typedef struct embrOs
{
    /** Operations vtable. */
    const embrOsOps_t *pOps;
    /** Optional OS backend context pointer. */
    void *pCtx;
} embrOs_t;

/**
 * @brief Optional runtime callbacks injected into `embrOsCreate()`.
 *
 * Keeps `embr::os_freertos` completely decoupled from `embr::hal_backend` and board
 * fatal-halt routines while allowing `embrOsNowMs()` / `embrOsDelayMs()` before
 * the scheduler starts and forwarding fatal OS errors to the application.
 * @since os 1.0.0
 */
typedef struct embrOsConfig
{
    /** @brief Optional pre-scheduler millisecond clock reader (may be NULL). */
    uint32_t (*preSchedNowMs)(void);
    /** @brief Optional pre-scheduler busy-wait millisecond delay (may be NULL). */
    void (*preSchedDelayMs)(uint32_t ms);
    /**
     * @brief Optional handler of what can't go on: a stack overflow, and on FreeRTOS a
     *        failed allocation. The chip stops or restarts when it returns.
     *
     * It may run in the middle of a task switch, with interrupts off: no kernel calls, and
     * nothing that waits for an interrupt. With `EMBR_HAL_THREAD_SAFE`, HAL calls that
     * take a lock would hang; an object's operations (`iface.pOps`) don't take one.
     */
    void (*onFatal)(void *pCtx, const char *pReason);
    /** @brief Opaque caller context passed back to @ref onFatal. */
    void *pFatalCtx;
} embrOsConfig_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Platform OS factory returning the active `embrOs_t` backend selected
 *        by CMake (`EMBR_OS_BACKEND`).
 *
 * Implemented by the linked `embr::os_freertos` backend library
 * (e.g. `src/os/freertos/os_freertos.c`).
 *
 * @param pCfg Optional configuration supplying pre-scheduler timing and
 *             fatal-handling callbacks (copied internally; may be NULL).
 * @since os 1.0.0
 */
embrOs_t embrOsCreate(const embrOsConfig_t *pCfg);

/** @since os 1.0.0 */
static inline bool
embrOsIsSchedulerRunning(
    const embrOs_t *pOs
)
{
    if (EMBR_OS_HAS_OP(pOs, isSchedulerRunning))
    {
        return pOs->pOps->isSchedulerRunning(pOs->pCtx);
    }
    return false;
}

/** @since os 1.0.0 */
static inline void
embrOsStartScheduler(
    const embrOs_t *pOs
)
{
    if (EMBR_OS_HAS_OP(pOs, startScheduler))
    {
        pOs->pOps->startScheduler(pOs->pCtx);
    }
}

/** @since os 1.0.0 */
static inline uint32_t
embrOsNowMs(
    const embrOs_t *pOs
)
{
    if (EMBR_OS_HAS_OP(pOs, nowMs))
    {
        return pOs->pOps->nowMs(pOs->pCtx);
    }
    return 0U;
}

/** @since os 1.0.0 */
static inline void
embrOsDelayMs(
    const embrOs_t *pOs,
    uint32_t        ms
)
{
    if (EMBR_OS_HAS_OP(pOs, delayMs))
    {
        pOs->pOps->delayMs(pOs->pCtx, ms);
    }
}

/** @since os 1.0.0 */
static inline void
embrOsDelayUntilMs(
    const embrOs_t *pOs,
    uint32_t       *pLastWakeMs,
    uint32_t        periodMs
)
{
    if (EMBR_OS_HAS_OP(pOs, delayUntilMs) && pLastWakeMs != NULL)
    {
        pOs->pOps->delayUntilMs(pOs->pCtx, pLastWakeMs, periodMs);
    }
}

/** @since os 1.0.0 */
static inline void
embrOsEnterCritical(
    const embrOs_t *pOs
)
{
    if (EMBR_OS_HAS_OP(pOs, enterCritical))
    {
        pOs->pOps->enterCritical(pOs->pCtx);
    }
}

/** @since os 1.0.0 */
static inline void
embrOsExitCritical(
    const embrOs_t *pOs
)
{
    if (EMBR_OS_HAS_OP(pOs, exitCritical))
    {
        pOs->pOps->exitCritical(pOs->pCtx);
    }
}

/** @since os 1.0.0 */
static inline embrOsSem_t *
embrOsSemCreateBinary(
    const embrOs_t *pOs
)
{
    if (EMBR_OS_HAS_OP(pOs, semCreateBinary))
    {
        return pOs->pOps->semCreateBinary(pOs->pCtx);
    }
    return NULL;
}

/** @since os 1.0.0 */
static inline bool
embrOsSemTake(
    const embrOs_t *pOs,
    embrOsSem_t    *pSem,
    uint32_t        timeoutMs
)
{
    if (EMBR_OS_HAS_OP(pOs, semTake) && pSem != NULL)
    {
        return pOs->pOps->semTake(pOs->pCtx, pSem, timeoutMs);
    }
    return false;
}

/** @since os 1.0.0 */
static inline void
embrOsSemGive(
    const embrOs_t *pOs,
    embrOsSem_t    *pSem
)
{
    if (EMBR_OS_HAS_OP(pOs, semGive) && pSem != NULL)
    {
        pOs->pOps->semGive(pOs->pCtx, pSem);
    }
}

/** @since os 1.0.0 */
static inline void
embrOsSemGiveFromIsr(
    const embrOs_t *pOs,
    embrOsSem_t    *pSem
)
{
    if (EMBR_OS_HAS_OP(pOs, semGiveFromIsr) && pSem != NULL)
    {
        pOs->pOps->semGiveFromIsr(pOs->pCtx, pSem);
    }
}

/** @since os 1.0.0 */
static inline embrOsMutex_t *
embrOsMutexCreate(
    const embrOs_t *pOs
)
{
    if (EMBR_OS_HAS_OP(pOs, mutexCreate))
    {
        return pOs->pOps->mutexCreate(pOs->pCtx);
    }
    return NULL;
}

/**
 * @brief Takes @p pMutex, waiting at most @p timeoutMs.
 * @return False if it wasn't free in time, or was never created. Without an OS there is
 *         nobody to lock out, and this is true.
 * @since os 1.0.0
 */
static inline bool
embrOsMutexLock(
    const embrOs_t *pOs,
    embrOsMutex_t  *pMutex,
    uint32_t        timeoutMs
)
{
    if (!EMBR_OS_HAS_OP(pOs, mutexLock))
    {
        return true;
    }
    return pMutex != NULL && pOs->pOps->mutexLock(pOs->pCtx, pMutex, timeoutMs);
}

/** @since os 1.0.0 */
static inline void
embrOsMutexUnlock(
    const embrOs_t *pOs,
    embrOsMutex_t  *pMutex
)
{
    if (EMBR_OS_HAS_OP(pOs, mutexUnlock) && pMutex != NULL)
    {
        pOs->pOps->mutexUnlock(pOs->pCtx, pMutex);
    }
}

/** @since os 1.0.0 */
static inline embrOsQueue_t *
embrOsQueueCreate(
    const embrOs_t *pOs,
    size_t          capacity,
    size_t          itemSize
)
{
    if (EMBR_OS_HAS_OP(pOs, queueCreate))
    {
        return pOs->pOps->queueCreate(pOs->pCtx, capacity, itemSize);
    }
    return NULL;
}

/** @since os 1.0.0 */
static inline bool
embrOsQueueSend(
    const embrOs_t *pOs,
    embrOsQueue_t  *pQueue,
    const void     *pItem,
    uint32_t        timeoutMs
)
{
    if (EMBR_OS_HAS_OP(pOs, queueSend) && pQueue != NULL)
    {
        return pOs->pOps->queueSend(pOs->pCtx, pQueue, pItem, timeoutMs);
    }
    return false;
}

/** @since os 1.0.0 */
static inline bool
embrOsQueueReceive(
    const embrOs_t *pOs,
    embrOsQueue_t  *pQueue,
    void           *pItemOut,
    uint32_t        timeoutMs
)
{
    if (EMBR_OS_HAS_OP(pOs, queueReceive) && pQueue != NULL)
    {
        return pOs->pOps->queueReceive(pOs->pCtx, pQueue, pItemOut, timeoutMs);
    }
    return false;
}

/**
 * @brief Starts a task. Its stack is @p stackWords words of 32 bits, on every
 *        backend. When @p entry returns, the task ends.
 * @since os 1.0.0
 */
static inline embrOsTask_t *
embrOsTaskCreate(
    const embrOs_t *pOs,
    embrOsTaskFn_t  entry,
    const char     *pName,
    uint32_t        stackWords,
    void           *pArg,
    uint32_t        priority
)
{
    if (EMBR_OS_HAS_OP(pOs, taskCreate))
    {
        return pOs->pOps->taskCreate(
            pOs->pCtx, entry, pName, stackWords, pArg, priority
        );
    }
    return NULL;
}

/** @since os 1.0.0 */
static inline embrOsTask_t *
embrOsTaskCurrent(
    const embrOs_t *pOs
)
{
    if (EMBR_OS_HAS_OP(pOs, taskCurrent))
    {
        return pOs->pOps->taskCurrent(pOs->pCtx);
    }
    return NULL;
}

/** @since os 1.0.0 */
static inline uint32_t
embrOsTaskNotifyTake(
    const embrOs_t *pOs,
    uint32_t        timeoutMs
)
{
    if (EMBR_OS_HAS_OP(pOs, taskNotifyTake))
    {
        return pOs->pOps->taskNotifyTake(pOs->pCtx, timeoutMs);
    }
    return 0U;
}

/** @since os 1.0.0 */
static inline void
embrOsTaskNotifyGive(
    const embrOs_t *pOs,
    embrOsTask_t   *pTask
)
{
    if (EMBR_OS_HAS_OP(pOs, taskNotifyGive) && pTask != NULL)
    {
        pOs->pOps->taskNotifyGive(pOs->pCtx, pTask);
    }
}

/** @since os 1.0.0 */
static inline void
embrOsTaskNotifyGiveFromIsr(
    const embrOs_t *pOs,
    embrOsTask_t   *pTask
)
{
    if (EMBR_OS_HAS_OP(pOs, taskNotifyGiveFromIsr) && pTask != NULL)
    {
        pOs->pOps->taskNotifyGiveFromIsr(pOs->pCtx, pTask);
    }
}

/** @since os 1.0.0 */
static inline void
embrOsGetHeapStats(
    const embrOs_t    *pOs,
    embrOsHeapStats_t *pOutStats
)
{
    if (pOutStats != NULL)
    {
        pOutStats->freeBytes        = 0U;
        pOutStats->minEverFreeBytes = 0U;
    }
    if (EMBR_OS_HAS_OP(pOs, getHeapStats) && pOutStats != NULL)
    {
        pOs->pOps->getHeapStats(pOs->pCtx, pOutStats);
    }
}

/** @since os 1.0.0 */
static inline uint16_t
embrOsGetTaskStackHwm(
    const embrOs_t *pOs,
    embrOsTask_t   *pTask
)
{
    if (EMBR_OS_HAS_OP(pOs, getTaskStackHwm))
    {
        return pOs->pOps->getTaskStackHwm(pOs->pCtx, pTask);
    }
    return 0U;
}

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_os */
