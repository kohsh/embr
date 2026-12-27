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

/* ==== Forward Declarations ================================================ */

static void s_drain(embrOsHalWaiter_t *pWaiter);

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

    const embrHalStatus_t status = embrOsHalWaiterWait(pWaiter, timeoutMs);
    if (status == EMBR_HAL_TIMEOUT)
    {
        embrHalSpiCancel(pSpi);
        s_drain(pWaiter);
    }
    return status;
}

embrHalStatus_t
embrOsHalI2cTransfer
(
    embrOsHalWaiter_t  *pWaiter,
    const embrHalI2c_t *pI2c,
    uint8_t             address7,
    const uint8_t      *pTx,
    uint16_t            txLen,
    uint8_t            *pRx,
    uint16_t            rxLen,
    uint32_t            timeoutMs
)
{
    if (pWaiter == NULL || pWaiter->pSem == NULL)
    {
        return EMBR_HAL_INVALID;
    }
    const embrHalStatus_t startSt =
        embrHalI2cStart(pI2c, address7, pTx, txLen, pRx, rxLen);
    if (startSt != EMBR_HAL_OK)
    {
        return startSt;
    }
    const embrHalStatus_t status = embrOsHalWaiterWait(pWaiter, timeoutMs);
    if (status == EMBR_HAL_TIMEOUT)
    {
        embrHalI2cCancel(pI2c);
        s_drain(pWaiter);
    }
    return status;
}

embrHalStatus_t
embrOsHalAdcScans
(
    embrOsHalWaiter_t  *pWaiter,
    const embrHalAdc_t *pAdc,
    uint16_t           *pValues,
    uint32_t            scans,
    uint32_t            timeoutMs
)
{
    if (pWaiter == NULL || pWaiter->pSem == NULL)
    {
        return EMBR_HAL_INVALID;
    }
    const embrHalStatus_t startSt = embrHalAdcStart(pAdc, pValues, scans);
    if (startSt != EMBR_HAL_OK)
    {
        return startSt;
    }
    const embrHalStatus_t status = embrOsHalWaiterWait(pWaiter, timeoutMs);
    if (status == EMBR_HAL_TIMEOUT)
    {
        embrHalAdcCancel(pAdc);
        s_drain(pWaiter);
    }
    return status;
}

bool
embrOsHalUartWaiterInit
(
    embrOsHalUartWaiter_t *pWaiter,
    embrOs_t               os
)
{
    return pWaiter != NULL && embrOsHalWaiterInit(&pWaiter->tx, os) &&
           embrOsHalWaiterInit(&pWaiter->rx, os);
}

void
embrOsHalUartSent
(
    void           *pCtx,
    embrHalStatus_t status
)
{
    embrOsHalWaiterDone(&((embrOsHalUartWaiter_t *)pCtx)->tx, status);
}

void
embrOsHalUartReady
(
    void *pCtx
)
{
    embrOsHalWaiterDone(&((embrOsHalUartWaiter_t *)pCtx)->rx, EMBR_HAL_OK);
}

embrHalStatus_t
embrOsHalUartTransmit
(
    embrOsHalUartWaiter_t *pWaiter,
    const embrHalUart_t   *pUart,
    const uint8_t         *pData,
    uint16_t               len,
    uint32_t               timeoutMs
)
{
    if (pWaiter == NULL || pWaiter->tx.pSem == NULL)
    {
        return EMBR_HAL_INVALID;
    }
    const embrHalStatus_t startSt = embrHalUartStartTransmit(pUart, pData, len);
    if (startSt != EMBR_HAL_OK)
    {
        return startSt;
    }
    const embrHalStatus_t status = embrOsHalWaiterWait(&pWaiter->tx, timeoutMs);
    if (status == EMBR_HAL_TIMEOUT)
    {
        embrHalUartCancelTransmit(pUart);
        s_drain(&pWaiter->tx);
    }
    return status;
}

uint16_t
embrOsHalUartReceive
(
    embrOsHalUartWaiter_t *pWaiter,
    const embrHalUart_t   *pUart,
    uint8_t               *pOut,
    uint16_t               max,
    uint32_t               timeoutMs
)
{
    if (pWaiter == NULL || pWaiter->rx.pSem == NULL || max == 0U)
    {
        return 0U;
    }
    const uint32_t startMs = embrOsNowMs(&pWaiter->rx.os);
    for (;;)
    {
        const uint16_t len = embrHalUartReceive(pUart, pOut, max);
        if (len != 0U)
        {
            return len;
        }
        // The signal may be an old one, for bytes that were taken before it came.
        uint32_t leftMs = timeoutMs;
        if (timeoutMs != EMBR_HAL_WAIT_FOREVER)
        {
            const uint32_t goneMs = embrOsNowMs(&pWaiter->rx.os) - startMs;
            leftMs = goneMs < timeoutMs ? timeoutMs - goneMs : 0U;
        }
        if (embrOsHalWaiterWait(&pWaiter->rx, leftMs) != EMBR_HAL_OK)
        {
            return embrHalUartReceive(pUart, pOut, max);
        }
    }
}

/* ==== Static Function Implementations ===================================== */

/**
 * @brief After a cancel: takes the signal of a transfer that ended between the timeout
 *        and the cancel, so that it doesn't wake the next wait. No other can come.
 */
static void
s_drain
(
    embrOsHalWaiter_t *pWaiter
)
{
    (void)embrOsSemTake(&pWaiter->os, pWaiter->pSem, 0U);
}
