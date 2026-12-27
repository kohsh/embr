/**
 * @file pool.h
 * @brief Blocks of one size, taken and given back in constant time, without a heap.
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

/* ==== Defines ============================================================= */

/** @brief @p bytes as a pool counts them: enough for its own use, and aligned. @since os 2.0.0 */
#define EMBR_OS_POOL_BLOCK(bytes)                                              \
    ((((bytes) < 16U ? 16U : (bytes)) + 15U) & ~15U)

/** @brief Defines memory for @p count blocks of @p bytes. @since os 2.0.0 */
#define EMBR_OS_POOL_MEMORY(name, bytes, count)                                \
    static EMBR_OS_ALIGNED uint8_t name[EMBR_OS_POOL_BLOCK(bytes) * (count)]

/* ==== Types =============================================================== */

/** @brief A pool. Zeroed or static memory is one that isn't set up. @since os 2.0.0 */
typedef struct embrOsPool
{
    embrOsSpinLock_t     lock;
    embrOsWaitListHead_t takers;
    void                *pFree;
    uint8_t             *pMemory; /**< NULL when it isn't set up. */
    uint32_t             blockSize;
    uint32_t             blocks;
    uint32_t             freeBlocks;
    uint32_t             leastFree;
} embrOsPool_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Sets a pool up, all blocks free. Before anybody uses it.
 * @param pPool   Its memory.
 * @param pMemory From EMBR_OS_POOL_MEMORY(), as long as @p pPool.
 * @param bytes   Bytes in a block, as given to the macro.
 * @param count   How many blocks.
 * @since os 2.0.0
 */
embrOsStatus_t embrOsPoolInit(
    embrOsPool_t *pPool,
    void         *pMemory,
    uint32_t      bytes,
    uint32_t      count
);

/**
 * @brief Takes a block. From a task; with #EMBR_OS_NO_WAIT from anywhere.
 * @param pPool     The pool.
 * @param ppBlock   The block, aligned to 16 bytes, with whatever was in it; NULL unless
 *                  #EMBR_OS_OK. It is a `void **`.
 * @param timeoutMs The longest wait.
 * @return #EMBR_OS_EMPTY if there was none and it wasn't to wait; #EMBR_OS_TIMEOUT;
 *         #EMBR_OS_DELETED if the task is asked to stop meanwhile; #EMBR_OS_INVALID if
 *         somebody has written to a block after giving it back, and the pool is no more to be
 *         trusted.
 * @since os 2.0.0
 */
EMBR_OS_MUST_CHECK embrOsStatus_t
embrOsPoolTake(embrOsPool_t *pPool, void **ppBlock, uint32_t timeoutMs);

/** @brief Gives a block back. From anywhere.
 *  @return #EMBR_OS_INVALID if it isn't this pool's, or is free already. @since os 2.0.0 */
embrOsStatus_t embrOsPoolGive(embrOsPool_t *pPool, void *pBlock);

/** @brief How many blocks are free, and in @p pLeast how few there have been. From anywhere.
 *  @since os 2.0.0 */
uint32_t embrOsPoolFree(embrOsPool_t *pPool, uint32_t *pLeast);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_os */
