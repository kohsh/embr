/**
 * @file pool.c
 * @brief `pool.h`, on every kernel. The free blocks are a list, kept in the blocks.
 */

/* ==== Application Includes ================================================ */
#include "wait_list.h"

/* ==== Library Includes ==================================================== */
#include <embr/os/kernel.h>
#include <embr/os/pool.h>
#include <embr/os/time.h>

/* ==== Internal Types ====================================================== */

/** @brief What is in a free block. */
typedef struct freeBlock
{
    struct freeBlock *pNext;
    uintptr_t
        mark; /**< s_markOf(), which hardly anybody writes there by chance. */
} freeBlock_t;

_Static_assert(
    sizeof(freeBlock_t) <= EMBR_OS_POOL_BLOCK(1U),
    "A block is too small for the list"
);

/* ==== Forward Declarations ================================================ */

static uintptr_t s_markOf(const freeBlock_t *pBlock);
static bool      s_isOurs(const embrOsPool_t *pPool, const void *pBlock);
static bool      s_isFree(const embrOsPool_t *pPool, const freeBlock_t *pBlock);
static embrOsWaitList_t *s_takers(embrOsPool_t *pPool);

/* ==== Function Implementations ============================================ */

embrOsStatus_t
embrOsPoolInit
(
    embrOsPool_t *pPool,
    void         *pMemory,
    uint32_t      bytes,
    uint32_t      count
)
{
    if (pPool == NULL || pMemory == NULL || bytes == 0U || count == 0U ||
        ((uintptr_t)pMemory % 16U) != 0U)
    {
        return EMBR_OS_INVALID;
    }
    embrOsSpinLockInit(&pPool->lock);
    pPool->takers.pFirst = NULL;
    pPool->pMemory       = (uint8_t *)pMemory;
    pPool->blockSize     = EMBR_OS_POOL_BLOCK(bytes);
    pPool->blocks        = count;
    pPool->freeBlocks    = count;
    pPool->leastFree     = count;
    pPool->pFree         = NULL;
    for (uint32_t i = count; i > 0U; --i)
    {
        freeBlock_t *pBlock =
            (freeBlock_t *)(void *)&pPool
                ->pMemory[(size_t)(i - 1U) * pPool->blockSize];
        pBlock->pNext = (freeBlock_t *)pPool->pFree;
        pBlock->mark  = s_markOf(pBlock);
        pPool->pFree  = pBlock;
    }
    return EMBR_OS_OK;
}

embrOsStatus_t
embrOsPoolTake
(
    embrOsPool_t *pPool,
    void        **ppBlock,
    uint32_t      timeoutMs
)
{
    if (ppBlock == NULL)
    {
        return EMBR_OS_INVALID;
    }
    *ppBlock = NULL;
    if (pPool == NULL || pPool->pMemory == NULL)
    {
        return EMBR_OS_INVALID;
    }
    if (timeoutMs != EMBR_OS_NO_WAIT && !embrOsCanWait())
    {
        return EMBR_OS_CONTEXT;
    }
    const embrOsTaskRef_t   self   = embrOsTaskSelf();
    embrOsWaiter_t          waiter = {.task     = self,
                                      .priority = embrOsTaskPriority(self),
                                      .pData    = (void *)ppBlock};
    const embrOsSpinState_t state  = embrOsSpinLockTake(&pPool->lock);
    freeBlock_t            *pBlock = (freeBlock_t *)pPool->pFree;
    if (pBlock != NULL)
    {
        const bool bSound =
            pBlock->mark == s_markOf(pBlock) &&
            (pBlock->pNext == NULL || s_isOurs(pPool, pBlock->pNext));
        if (bSound)
        {
            pPool->pFree       = pBlock->pNext;
            pPool->freeBlocks -= 1U;
            pPool->leastFree   = pPool->freeBlocks < pPool->leastFree
                                     ? pPool->freeBlocks
                                     : pPool->leastFree;
            pBlock->mark       = 0U;
            *ppBlock           = pBlock;
        }
        embrOsSpinLockGive(&pPool->lock, state);
        return bSound ? EMBR_OS_OK : EMBR_OS_INVALID;
    }
    if (timeoutMs == EMBR_OS_NO_WAIT)
    {
        embrOsSpinLockGive(&pPool->lock, state);
        return EMBR_OS_EMPTY;
    }
    embrOsWaitListAdd(s_takers(pPool), &waiter);
    return embrOsWaitListAwait(
        s_takers(pPool), &waiter, &pPool->lock, state, timeoutMs
    );
}

embrOsStatus_t
embrOsPoolGive
(
    embrOsPool_t *pPool,
    void         *pBlock
)
{
    if (pPool == NULL || pPool->pMemory == NULL || !s_isOurs(pPool, pBlock))
    {
        return EMBR_OS_INVALID;
    }
    freeBlock_t            *pFree   = (freeBlock_t *)pBlock;
    embrOsWaitList_t       *pTakers = s_takers(pPool);
    bool                    bWoken  = false;
    const embrOsSpinState_t state   = embrOsSpinLockTake(&pPool->lock);
    // The walk through the list is only for a block that looks free.
    if (pFree->mark == s_markOf(pFree) && s_isFree(pPool, pFree))
    {
        embrOsSpinLockGive(&pPool->lock, state);
        return EMBR_OS_INVALID;
    }
    if (pTakers->pFirst != NULL)
    {
        *(void **)pTakers->pFirst->pData = pBlock;
        bWoken = embrOsWaitListServe(pTakers, pTakers->pFirst);
    }
    else
    {
        pFree->pNext       = (freeBlock_t *)pPool->pFree;
        pFree->mark        = s_markOf(pFree);
        pPool->pFree       = pFree;
        pPool->freeBlocks += 1U;
    }
    embrOsSpinLockGive(&pPool->lock, state);
    embrOsPortYield(bWoken);
    return EMBR_OS_OK;
}

uint32_t
embrOsPoolFree
(
    embrOsPool_t *pPool,
    uint32_t     *pLeast
)
{
    uint32_t count = 0U;
    uint32_t least = 0U;
    if (pPool != NULL && pPool->pMemory != NULL)
    {
        const embrOsSpinState_t state = embrOsSpinLockTake(&pPool->lock);
        count                         = pPool->freeBlocks;
        least                         = pPool->leastFree;
        embrOsSpinLockGive(&pPool->lock, state);
    }
    if (pLeast != NULL)
    {
        *pLeast = least;
    }
    return count;
}

/* ==== Static Function Implementations ===================================== */

static uintptr_t
s_markOf
(
    const freeBlock_t *pBlock
)
{
    return (uintptr_t)pBlock ^ (uintptr_t)0x5AFEB10CU;
}

static bool
s_isOurs
(
    const embrOsPool_t *pPool,
    const void         *pBlock
)
{
    const uintptr_t first = (uintptr_t)pPool->pMemory;
    const uintptr_t at    = (uintptr_t)pBlock;
    return at >= first && (at - first) / pPool->blockSize < pPool->blocks &&
           (at - first) % pPool->blockSize == 0U;
}

static bool
s_isFree
(
    const embrOsPool_t *pPool,
    const freeBlock_t  *pBlock
)
{
    const freeBlock_t *p = (const freeBlock_t *)pPool->pFree;
    for (uint32_t i = 0U; p != NULL && i < pPool->blocks; ++i)
    {
        if (p == pBlock)
        {
            return true;
        }
        p = p->pNext;
    }
    return false;
}

static embrOsWaitList_t *
s_takers
(
    embrOsPool_t *pPool
)
{
    return (embrOsWaitList_t *)(void *)&pPool->takers;
}
