/**
 * @file mutex.h
 * @brief Locks: a mutex between tasks, and a spin lock for data that interrupts use too.
 * @addtogroup embr_os
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/os/status.h>

/* ==== Standard Library Includes =========================================== */
#include <stdint.h>

#if !defined(EMBR_OS_TASK_STORAGE_SIZE) || !defined(EMBR_OS_MUTEX_STORAGE_SIZE)
#error "link embr::os: it knows how big the kernel's objects are"
#endif

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/** @brief Whether the task that holds a mutex may lock it again. @since os 2.0.0 */
typedef enum embrOsMutexKind
{
    EMBR_OS_MUTEX_PLAIN = 1,
    EMBR_OS_MUTEX_RECURSIVE, /**< And unlocks it as often. */
} embrOsMutexKind_t;

/** @brief A mutex. Zeroed or static memory is one that isn't set up. @since os 2.0.0 */
typedef struct embrOsMutexObj
{
    uint64_t storage[EMBR_OS_MUTEX_STORAGE_SIZE / 8U];
} embrOsMutexObj_t;

/** @brief A spin lock. @since os 2.0.0 */
typedef struct embrOsSpinLock
{
    uint32_t storage[2];
} embrOsSpinLock_t;

/** @brief What embrOsSpinLockTake() found, for embrOsSpinLockGive(). @since os 2.0.0 */
typedef uint32_t embrOsSpinState_t;

/* ==== Public Function Declarations: Mutex ================================= */

/** @brief Sets a mutex up, unlocked. From a task, or before the kernel runs. @since os 2.0.0 */
embrOsStatus_t
embrOsMutexInit(embrOsMutexObj_t *pMutex, embrOsMutexKind_t kind);

/** @brief Takes it down. Nobody may hold it or wait for it. @since os 2.0.0 */
embrOsStatus_t embrOsMutexDeinit(embrOsMutexObj_t *pMutex);

/**
 * @brief Locks it. The waiting task of the highest priority gets it first, and lends its
 *        priority to the one that holds it. From a task.
 *
 * Before the kernel runs there is nobody to lock out, and it is #EMBR_OS_OK.
 *
 * @return #EMBR_OS_TIMEOUT if it wasn't free in time; #EMBR_OS_INVALID if it was never set
 *         up, or this task holds it and it isn't recursive.
 * @since os 2.0.0
 */
EMBR_OS_MUST_CHECK embrOsStatus_t
embrOsMutexLock(embrOsMutexObj_t *pMutex, uint32_t timeoutMs);

/** @brief Unlocks it; #EMBR_OS_INVALID if another task holds it, or none. @since os 2.0.0 */
embrOsStatus_t embrOsMutexUnlock(embrOsMutexObj_t *pMutex);

/* ==== Public Function Declarations: Spin Lock ============================= */

/** @brief Sets a spin lock up, before anybody uses it. @since os 2.0.0 */
void embrOsSpinLockInit(embrOsSpinLock_t *pLock);

/**
 * @brief Keeps everybody else out, on each core, tasks and interrupts. For some
 *        microseconds: interrupts that call the kernel are off. From anywhere. A holder may
 *        take another lock, but never the same one.
 * @since os 2.0.0
 */
EMBR_OS_MUST_CHECK embrOsSpinState_t
embrOsSpinLockTake(embrOsSpinLock_t *pLock);

/** @brief Lets the others in. In the opposite order, if there are several. @since os 2.0.0 */
void embrOsSpinLockGive(embrOsSpinLock_t *pLock, embrOsSpinState_t state);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_os */
