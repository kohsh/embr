/**
 * @file task.h
 * @brief Tasks in memory of the caller's, that end when they return, and signals to them.
 * @addtogroup embr_os
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/os/status.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#if !defined(EMBR_OS_TASK_STORAGE_SIZE) || !defined(EMBR_OS_MUTEX_STORAGE_SIZE)
#error "link embr::os: it knows how big the kernel's objects are"
#endif

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/** @name Priorities. A higher one runs first; the kernel's own idle task has 0.
 * @{ */
#define EMBR_OS_PRIORITY_LOW      (1U) /**< @since os 2.0.0 */
#define EMBR_OS_PRIORITY_NORMAL   (2U) /**< @since os 2.0.0 */
#define EMBR_OS_PRIORITY_HIGH     (3U) /**< @since os 2.0.0 */
#define EMBR_OS_PRIORITY_REALTIME (5U) /**< @since os 2.0.0 */
/** @} */

/** @brief On whichever core is free; what a config has that says nothing. @since os 2.0.0 */
#define EMBR_OS_ANY_CORE (0U)
/** @brief On core @p n only, counted from 0. @since os 2.0.0 */
#define EMBR_OS_CORE(n) ((uint8_t)((n) + 1U))

/** @brief The signals a program may use: bit 31 is Embr's. @since os 2.0.0 */
#define EMBR_OS_SIGNALS_ALL (0x7FFFFFFFU)

/** @brief Before a type: aligned as every kernel needs it. @since os 2.0.0 */
#ifdef __cplusplus
#define EMBR_OS_ALIGNED alignas(16)
#else
#define EMBR_OS_ALIGNED _Alignas(16)
#endif

/** @brief Defines a stack of @p bytes, aligned as every kernel needs it. @since os 2.0.0 */
#define EMBR_OS_STACK(name, bytes) static EMBR_OS_ALIGNED uint8_t name[bytes]

/* ==== Types =============================================================== */

/** @brief What a task runs. When it returns, the task ends. @since os 2.0.0 */
typedef void (*embrOsTaskEntry_t)(void *pArg);

/** @brief A task. Zero it, or make it static, before embrOsTaskStart(). @since os 2.0.0 */
typedef struct embrOsTaskObj
{
    EMBR_OS_ALIGNED uint8_t storage[EMBR_OS_TASK_STORAGE_SIZE];
} embrOsTaskObj_t;

/**
 * @brief Any task, also one that the kernel or a library has started. NULL is none.
 * @since os 2.0.0
 */
typedef struct embrOsTaskRef *embrOsTaskRef_t;

/** @brief How a task runs. @since os 2.0.0 */
typedef struct embrOsTaskConfig
{
    const char       *pName; /**< Kept by the kernel in part: 15 characters. */
    embrOsTaskEntry_t entry;
    void             *pArg;
    uint8_t           priority; /**< `EMBR_OS_PRIORITY_*`, or a step between. */
    uint8_t           core;     /**< #EMBR_OS_ANY_CORE or EMBR_OS_CORE(). */
} embrOsTaskConfig_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Starts a task. From a task, or before the kernel runs.
 *
 * @param pTask      Its memory, until embrOsTaskJoin() has returned #EMBR_OS_OK.
 * @param pCfg       Copied.
 * @param pStack     Its stack, from EMBR_OS_STACK(); as long as @p pTask.
 * @param stackBytes Its size.
 * @return #EMBR_OS_INVALID for a priority the kernel hasn't got, or a task that hasn't been
 *         joined; #EMBR_OS_NO_MEMORY for too small a stack; #EMBR_OS_UNSUPPORTED for a core
 *         that isn't there.
 * @since os 2.0.0
 */
EMBR_OS_MUST_CHECK embrOsStatus_t embrOsTaskStart(
    embrOsTaskObj_t          *pTask,
    const embrOsTaskConfig_t *pCfg,
    void const               *pStack,
    size_t                    stackBytes
);

/**
 * @brief Waits until @p pTask has ended. After that its memory is the caller's again, and it
 *        may be started anew. From another task, and only from one.
 * @since os 2.0.0
 */
EMBR_OS_MUST_CHECK embrOsStatus_t
embrOsTaskJoin(embrOsTaskObj_t *pTask, uint32_t timeoutMs);

/**
 * @brief Asks a task to end. It isn't stopped by force, as it may hold a lock.
 *
 * embrOsSleepMs(), embrOsSleepUntilNext() and embrOsTaskWaitSignal() return
 * #EMBR_OS_DELETED in it from now on, also when they were waiting already. From anywhere.
 * @since os 2.0.0
 */
embrOsStatus_t embrOsTaskRequestStop(embrOsTaskRef_t task);

/** @brief Whether the task that asks has been asked to end. From a task. @since os 2.0.0 */
bool embrOsTaskShouldStop(void);

/** @brief The task that asks; NULL if none does. From anywhere. @since os 2.0.0 */
embrOsTaskRef_t embrOsTaskSelf(void);

/** @brief What to signal @p pTask by; NULL if it isn't started. From anywhere. @since os 2.0.0 */
embrOsTaskRef_t embrOsTaskRef(embrOsTaskObj_t *pTask);

/**
 * @brief Sets signals in a task, and wakes it if it waits for one of them. They stay set
 *        until it has taken them. From anywhere; the cheapest way out of an interrupt.
 * @param task Whom.
 * @param bits One or more of #EMBR_OS_SIGNALS_ALL.
 * @since os 2.0.0
 */
embrOsStatus_t embrOsTaskSignal(embrOsTaskRef_t task, uint32_t bits);

/**
 * @brief Waits until one of @p mask is set in this task, and takes those that are. From a
 *        task.
 * @param mask      One or more of #EMBR_OS_SIGNALS_ALL. Others stay set.
 * @param pBits     Which ones it took; 0 unless #EMBR_OS_OK. May be NULL.
 * @param timeoutMs The longest wait.
 * @since os 2.0.0
 */
EMBR_OS_MUST_CHECK embrOsStatus_t
embrOsTaskWaitSignal(uint32_t mask, uint32_t *pBits, uint32_t timeoutMs);

/** @brief Lets another task of the same priority run. From a task. @since os 2.0.0 */
void embrOsTaskYield(void);

/** @brief Changes a task's priority. From a task. @since os 2.0.0 */
embrOsStatus_t embrOsTaskSetPriority(embrOsTaskRef_t task, uint8_t priority);

/** @brief The priority it runs at now, which a mutex may have lifted. From a task. @since os 2.0.0 */
uint8_t embrOsTaskPriority(embrOsTaskRef_t task);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_os */
