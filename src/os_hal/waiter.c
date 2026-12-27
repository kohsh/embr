/**
 * @file waiter.c
 * @ingroup embr_os_hal
 * @brief OS-aware sleeping wait for async HAL transfers.
 */

/* ==== Application Includes ================================================ */
#include <embr/os_hal/waiter.h>

/* ==== Library Includes ==================================================== */
#include <embr/hal/atomic.h>
#include <embr/os/time.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Forward Declarations ================================================ */

static void s_drain(embrOsHalWaiter_t *pWaiter);
static bool s_isReady(const embrOsHalWaiter_t *pWaiter);

/* ==== Public Function Implementations ===================================== */

bool
embrOsHalWaiterInit
(
    embrOsHalWaiter_t *pWaiter
)
{
    if (pWaiter == NULL)
    {
        return false;
    }
    pWaiter->status = (uint32_t)EMBR_HAL_OK;
    return embrOsSemaphoreInit(&pWaiter->done, 0U, 1U) == EMBR_OS_OK;
}

void
embrOsHalWaiterDone
(
    void           *pCtx,
    embrHalStatus_t status
)
{
    embrOsHalWaiter_t *pWaiter = (embrOsHalWaiter_t *)pCtx;
    if (!s_isReady(pWaiter))
    {
        return;
    }
    embrHalAtomicStoreU32Rel(&pWaiter->status, (uint32_t)status);
    (void)embrOsSemaphoreGive(&pWaiter->done);
}

embrHalStatus_t
embrOsHalWaiterWait
(
    embrOsHalWaiter_t *pWaiter,
    uint32_t           timeoutMs
)
{
    if (!s_isReady(pWaiter))
    {
        return EMBR_HAL_INVALID;
    }
    if (embrOsSemaphoreTake(&pWaiter->done, timeoutMs) != EMBR_OS_OK)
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
    if (!s_isReady(pWaiter) || pSpi == NULL || pSpi->pOps == NULL ||
        pSpi->pOps->start == NULL)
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
    if (!s_isReady(pWaiter))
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
    if (!s_isReady(pWaiter))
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
    embrOsHalUartWaiter_t *pWaiter
)
{
    return pWaiter != NULL && embrOsHalWaiterInit(&pWaiter->tx) &&
           embrOsHalWaiterInit(&pWaiter->rx);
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
    if (pWaiter == NULL || !s_isReady(&pWaiter->tx))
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
    if (pWaiter == NULL || !s_isReady(&pWaiter->rx) || max == 0U)
    {
        return 0U;
    }
    const embrOsDeadline_t end = embrOsDeadlineIn(timeoutMs);
    for (;;)
    {
        const uint16_t len = embrHalUartReceive(pUart, pOut, max);
        if (len != 0U)
        {
            return len;
        }
        // The signal may be an old one, for bytes that were taken before it came.
        if (embrOsHalWaiterWait(&pWaiter->rx, embrOsDeadlineLeft(end)) !=
            EMBR_HAL_OK)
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
    embrOsSemaphoreReset(&pWaiter->done);
}

static bool
s_isReady
(
    const embrOsHalWaiter_t *pWaiter
)
{
    return pWaiter != NULL && pWaiter->done.most != 0U;
}
