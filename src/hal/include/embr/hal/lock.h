/**
 * @file lock.h
 * @brief The lock inside each HAL object, when the build asks for one.
 *
 * `EMBR_HAL_THREAD_SAFE` (CMake, off by default) decides for the whole build:
 *
 * - Off: one task uses an object at a time. The lock isn't there, and costs
 *   nothing.
 * - On: tasks on any core may share an object. Each object holds its lock in its
 *   own memory, and the interface's functions take it around every operation.
 *   `embr::os_hal` implements it: with FreeRTOS a mutex with priority
 *   inheritance, without an OS a flag that waiting code polls.
 *
 * Interrupts never take a lock. A function that may be called from one says so.
 *
 * @addtogroup embr_hal
 * @{
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

#ifndef EMBR_HAL_THREAD_SAFE
/** @brief 1 if HAL objects may be shared between tasks. Set by CMake. @since hal 3.0.0 */
#define EMBR_HAL_THREAD_SAFE 0
#endif

/** @brief Bytes for one lock: enough for FreeRTOS's mutex, or a PC's in tests. @since hal 3.0.0 */
#define EMBR_HAL_LOCK_STORAGE_SIZE (sizeof(void *) * 28U)

/** @brief Waits for a lock without a limit. @since hal 3.0.0 */
#define EMBR_HAL_WAIT_FOREVER (0xFFFFFFFFU)

/* ==== Types =============================================================== */

/** @brief A lock, in place. @since hal 3.0.0 */
typedef struct embrHalLock
{
    alignas(8) uint8_t storage[EMBR_HAL_LOCK_STORAGE_SIZE];
} embrHalLock_t;

/* ==== Public Function Declarations ======================================== */

/** @brief Makes @p pLock usable, and free. @since hal 3.0.0 */
void embrHalLockInit(embrHalLock_t *pLock);

/**
 * @brief Waits up to @p timeoutMs for the lock. Not from an interrupt, and not
 *        twice in the same task.
 * @return False if someone else still has it.
 * @since hal 3.0.0
 */
bool embrHalLockTake(embrHalLock_t *pLock, uint32_t timeoutMs);

/** @brief Gives the lock back. Only the task that took it may. @since hal 3.0.0 */
void embrHalLockGive(embrHalLock_t *pLock);

/* ==== For the HAL's Headers and Backends ================================== */

#if EMBR_HAL_THREAD_SAFE
/** @brief The interface's way to its object's lock. @since hal 3.0.0 */
#define EMBR_HAL_LOCK_MEMBER embrHalLock_t *pLock;
/** @brief The object's lock. @since hal 3.0.0 */
#define EMBR_HAL_LOCK_STORAGE embrHalLock_t lock;
/** @brief For a backend's `Create()`: readies the lock of the object @p pObj. @since hal 3.0.0 */
#define EMBR_HAL_LOCK_BIND(pObj)                                               \
    do                                                                         \
    {                                                                          \
        embrHalLockInit(&(pObj)->lock);                                        \
        (pObj)->iface.pLock = &(pObj)->lock;                                   \
    } while (0)
/** @brief Takes the lock behind the interface @p pIface; true if there is none. @since hal 3.0.0 */
#define EMBR_HAL_LOCK_TAKE(pIface, timeoutMs)                                  \
    ((pIface)->pLock == NULL || embrHalLockTake((pIface)->pLock, (timeoutMs)))
/** @brief Gives it back. @since hal 3.0.0 */
#define EMBR_HAL_LOCK_GIVE(pIface)                                             \
    do                                                                         \
    {                                                                          \
        if ((pIface)->pLock != NULL)                                           \
        {                                                                      \
            embrHalLockGive((pIface)->pLock);                                  \
        }                                                                      \
    } while (0)
#else
#define EMBR_HAL_LOCK_MEMBER
#define EMBR_HAL_LOCK_STORAGE
#define EMBR_HAL_LOCK_BIND(pObj)              ((void)(pObj))
#define EMBR_HAL_LOCK_TAKE(pIface, timeoutMs) (true)
#define EMBR_HAL_LOCK_GIVE(pIface)            ((void)(pIface))
#endif

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_hal */
