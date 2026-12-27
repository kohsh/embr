/**
 * @file serial_uart.c
 * @brief Portable SPSC ring-buffer RX + interrupt-driven TX UART driver
 *        (zero globals).
 */

/* ==== Application Includes ================================================ */
#include <embr/drv/serial_uart/serial_uart.h>
#include <embr/hal/atomic.h>
#include <embr/os/kernel.h>

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Defines ============================================================= */

#define RX_RING_MASK      (EMBR_DRV_SERIAL_UART_RX_RING_SIZE - 1U)
#define UART_POLL_TMO_MS  (250U)
#define UART_MUTEX_TMO_MS (250U)
#define UART_TX_TMO_MS    (500U)

/* ==== Forward Declarations ================================================ */

static void s_uartRxByteCb(void *pCtx, uint8_t byte);
static void s_uartTxEmptyCb(void *pCtx);

/* ==== Public Function Implementations ===================================== */

bool
embrDrvSerialUartInit
(
    embrDrvSerialUartDev_t          *pDev,
    const embrDrvSerialUartConfig_t *pCfg
)
{
    if (pDev == NULL || pCfg == NULL)
    {
        return false;
    }

    memset(pDev, 0, sizeof(*pDev));

    if (pCfg->uart.pOps != NULL)
    {
        pDev->uart.iface = pCfg->uart;
    }
    else if (pCfg->pUartCfg != NULL)
    {
        embrHalUartConfig_t hwCfg = *pCfg->pUartCfg;
        hwCfg.rxByteCb            = s_uartRxByteCb;
        hwCfg.txEmptyCb           = s_uartTxEmptyCb;
        hwCfg.pCbCtx              = pDev;
        if (!embrHalUartCreate(&pDev->uart, &hwCfg))
        {
            return false;
        }
    }
    else
    {
        return false;
    }

    pDev->rxTask     = pCfg->rxTask;
    pDev->rxSignal   = pCfg->rxSignal;
    pDev->rxWakeByte = pCfg->rxWakeByte;
    embrOsSpinLockInit(&pDev->rxLock);
    if (embrOsSemaphoreInit(&pDev->txDone, 0U, 1U) != EMBR_OS_OK ||
        embrOsMutexInit(&pDev->txMutex, EMBR_OS_MUTEX_PLAIN) != EMBR_OS_OK)
    {
        return false;
    }

    if (pDev->uart.iface.pOps->enableRxIrq != NULL)
    {
        if (!pDev->uart.iface.pOps->enableRxIrq(pDev->uart.iface.pCtx))
        {
            return false;
        }
    }

    pDev->bInitialized = true;
    return true;
}

void
embrDrvSerialUartSetRxTask
(
    embrDrvSerialUartDev_t *pDev,
    embrOsTaskRef_t         rxTask,
    uint32_t                rxSignal
)
{
    if (pDev == NULL)
    {
        return;
    }

    const embrOsSpinState_t state = embrOsSpinLockTake(&pDev->rxLock);
    pDev->rxTask                  = rxTask;
    pDev->rxSignal                = rxSignal;
    embrOsSpinLockGive(&pDev->rxLock, state);
}

size_t
embrDrvSerialUartRead
(
    embrDrvSerialUartDev_t *pDev,
    uint8_t                *pDst,
    size_t                  maxLen
)
{
    if (pDev == NULL || !pDev->bInitialized || pDst == NULL || maxLen == 0U)
    {
        return 0U;
    }

    size_t   count = 0U;
    uint32_t tail  = pDev->rxTail;
    uint32_t head  = embrHalAtomicLoadU32Acq(&pDev->rxHead);

    while (count < maxLen && tail != head)
    {
        pDst[count++] = pDev->rxRing[tail & RX_RING_MASK];
        tail++;
    }

    embrHalAtomicStoreU32Rel(&pDev->rxTail, tail);
    return count;
}

bool
embrDrvSerialUartWrite
(
    embrDrvSerialUartDev_t *pDev,
    const uint8_t          *pData,
    size_t                  len
)
{
    if (pDev == NULL || !pDev->bInitialized || pData == NULL || len == 0U ||
        len > EMBR_DRV_SERIAL_UART_TX_BUF_SIZE)
    {
        return false;
    }

    if (!embrOsCanWait() || pDev->uart.iface.pOps->setTxIrq == NULL)
    {
        if (pDev->uart.iface.pOps->transmitBlocking == NULL)
        {
            return false;
        }
        return pDev->uart.iface.pOps->transmitBlocking(
            pDev->uart.iface.pCtx, pData, (uint16_t)len, UART_POLL_TMO_MS
        );
    }

    if (embrOsMutexLock(&pDev->txMutex, UART_MUTEX_TMO_MS) != EMBR_OS_OK)
    {
        return false;
    }

    memcpy(pDev->txBuf, pData, len);
    pDev->txPos = 0U;
    embrHalAtomicStoreU32Rel(&pDev->txLen, (uint32_t)len);

    // From a write that timed out just before it was done.
    embrOsSemaphoreReset(&pDev->txDone);
    pDev->uart.iface.pOps->setTxIrq(pDev->uart.iface.pCtx, true);

    const bool bOk =
        embrOsSemaphoreTake(&pDev->txDone, UART_TX_TMO_MS) == EMBR_OS_OK;
    if (!bOk)
    {
        pDev->uart.iface.pOps->setTxIrq(pDev->uart.iface.pCtx, false);
        embrHalAtomicStoreU32Rel(&pDev->txLen, 0U);
    }

    (void)embrOsMutexUnlock(&pDev->txMutex);
    return bOk;
}

void
embrDrvSerialUartWriteStr
(
    embrDrvSerialUartDev_t *pDev,
    const char             *pStr
)
{
    if (pDev == NULL || !pDev->bInitialized || pStr == NULL)
    {
        return;
    }

    size_t len = strlen(pStr);
    size_t off = 0U;
    while (off < len)
    {
        size_t chunk = len - off;
        if (chunk > EMBR_DRV_SERIAL_UART_TX_BUF_SIZE)
        {
            chunk = EMBR_DRV_SERIAL_UART_TX_BUF_SIZE;
        }
        (void)embrDrvSerialUartWrite(pDev, (const uint8_t *)&pStr[off], chunk);
        off += chunk;
    }
}

void
embrDrvSerialUartWritePollingStr
(
    embrDrvSerialUartDev_t *pDev,
    const char             *pStr
)
{
    if (pDev == NULL || !pDev->bInitialized || pStr == NULL ||
        pDev->uart.iface.pOps == NULL ||
        pDev->uart.iface.pOps->transmitBlocking == NULL)
    {
        return;
    }

    size_t len = strlen(pStr);
    if (len > 0U)
    {
        (void)pDev->uart.iface.pOps->transmitBlocking(
            pDev->uart.iface.pCtx, (const uint8_t *)pStr, (uint16_t)len, 100U
        );
    }
}

void
embrDrvSerialUartOnRxByteIsr
(
    embrDrvSerialUartDev_t *pDev,
    uint8_t                 byte
)
{
    if (pDev == NULL || !pDev->bInitialized)
    {
        return;
    }

    uint32_t head = pDev->rxHead;
    uint32_t tail = embrHalAtomicLoadU32Acq(&pDev->rxTail);
    if ((head - tail) < EMBR_DRV_SERIAL_UART_RX_RING_SIZE)
    {
        pDev->rxRing[head & RX_RING_MASK] = byte;
        head++;
        embrHalAtomicStoreU32Rel(&pDev->rxHead, head);
    }

    /*
     * Notify RX task on configured wake delimiter byte or every 64 bytes to
     * batch wakeups.
     */
    if (byte == pDev->rxWakeByte || ((head - tail) & 63U) == 0U)
    {
        const embrOsSpinState_t state  = embrOsSpinLockTake(&pDev->rxLock);
        const embrOsTaskRef_t   task   = pDev->rxTask;
        const uint32_t          signal = pDev->rxSignal;
        embrOsSpinLockGive(&pDev->rxLock, state);
        if (task != NULL)
        {
            (void)embrOsTaskSignal(task, signal);
        }
    }
}

void
embrDrvSerialUartOnTxEmptyIsr
(
    embrDrvSerialUartDev_t *pDev
)
{
    if (pDev == NULL || !pDev->bInitialized || pDev->uart.iface.pOps == NULL)
    {
        return;
    }

    uint32_t txLen = embrHalAtomicLoadU32Acq(&pDev->txLen);
    uint32_t txPos = pDev->txPos;
    if (txPos < txLen && pDev->uart.iface.pOps->writeByteIsr != NULL)
    {
        pDev->uart.iface.pOps->writeByteIsr(
            pDev->uart.iface.pCtx, pDev->txBuf[txPos]
        );
        txPos++;
        pDev->txPos = txPos;
    }
    if (txPos >= txLen)
    {
        if (pDev->uart.iface.pOps->setTxIrq != NULL)
        {
            pDev->uart.iface.pOps->setTxIrq(pDev->uart.iface.pCtx, false);
        }
        (void)embrOsSemaphoreGive(&pDev->txDone);
    }
}

void
embrDrvSerialUartIrqHandler
(
    embrDrvSerialUartDev_t *pDev
)
{
    if (pDev != NULL)
    {
        embrHalUartIrqHandler(&pDev->uart);
    }
}

/* ==== Static Function Implementations ===================================== */

static void
s_uartRxByteCb
(
    void   *pCtx,
    uint8_t byte
)
{
    embrDrvSerialUartOnRxByteIsr((embrDrvSerialUartDev_t *)pCtx, byte);
}

static void
s_uartTxEmptyCb
(
    void *pCtx
)
{
    embrDrvSerialUartOnTxEmptyIsr((embrDrvSerialUartDev_t *)pCtx);
}
