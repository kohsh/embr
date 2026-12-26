/**
 * @file waiter.c
 * @ingroup embr_os_hal
 * @brief OS-aware sleeping wait for async HAL transfers.
 */

/* ==== Application Includes ================================================ */
#include <embr/os_hal/waiter.h>

/* ==== Library Includes ==================================================== */
#include <embr/hal/atomic.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Public Function Implementations ===================================== */

bool
embrOsHalWaiterInit
(
    embrOsHalWaiter_t *pWaiter,
    embrOs_t           os
)
{
    if (pWaiter == NULL)
    {
        return false;
    }
    pWaiter->os     = os;
    pWaiter->pSem   = embrOsSemCreateBinary(&os);
    pWaiter->status = (uint32_t)EMBR_HAL_OK;
    if (pWaiter->pSem == NULL)
    {
        return false;
    }
    // Ensure the semaphore starts empty if an OS backend creates it given.
    (void)embrOsSemTake(&pWaiter->os, pWaiter->pSem, 0U);
    return true;
}

void
embrOsHalWaiterDone
(
    void           *pCtx,
    embrHalStatus_t status
)
{
    embrOsHalWaiter_t *pWaiter = (embrOsHalWaiter_t *)pCtx;
    if (pWaiter == NULL || pWaiter->pSem == NULL)
    {
        return;
    }
    embrHalAtomicStoreU32Rel(&pWaiter->status, (uint32_t)status);
    embrOsSemGiveFromIsr(&pWaiter->os, pWaiter->pSem);
}

embrHalStatus_t
embrOsHalWaiterWait
(
    embrOsHalWaiter_t *pWaiter,
    uint32_t           timeoutMs
)
{
    if (pWaiter == NULL || pWaiter->pSem == NULL)
    {
        return EMBR_HAL_INVALID;
    }
    if (!embrOsSemTake(&pWaiter->os, pWaiter->pSem, timeoutMs))
    {
        return EMBR_HAL_TIMEOUT;
    }
    return (embrHalStatus_t)embrHalAtomicLoadU32Acq(&pWaiter->status);
}

embrHalStatus_t
embrOsHalSpiTransfer
(
    embrOsHalWaiter_t  *pWaiter,
    const embrHalSpi_t *pSpi,
    const uint8_t      *pTx,
    uint8_t            *pRx,
    uint32_t            len,
    uint32_t            timeoutMs
)
{
    if (pWaiter == NULL || pWaiter->pSem == NULL || pSpi == NULL ||
        pSpi->pOps == NULL || pSpi->pOps->start == NULL)
    {
        return EMBR_HAL_INVALID;
    }
    if (len == 0U)
    {
        return EMBR_HAL_OK;
    }

    const embrHalStatus_t startSt = embrHalSpiStart(pSpi, pTx, pRx, len);
    if (startSt != EMBR_HAL_OK)
    {
        return startSt;
    }

    const embrHalStatus_t waitSt = embrOsHalWaiterWait(pWaiter, timeoutMs);
    if (waitSt == EMBR_HAL_TIMEOUT)
    {
        // Cancel guarantees embrOsHalWaiterDone() has exited and will not run
        // again for this transfer. Drain any signal that raced with timeout
        // before cancel stopped the ISR so it cannot wake the next wait.
        embrHalSpiCancel(pSpi);
        (void)embrOsSemTake(&pWaiter->os, pWaiter->pSem, 0U);
        return EMBR_HAL_TIMEOUT;
    }
    return waitSt;
}
