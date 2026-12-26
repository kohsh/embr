/**
 * @file spi.h
 * @brief Portable SPI master (full-duplex polling + optional DMA) HAL
 *        interface and factory.
 *
 * @addtogroup embr_hal
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/dma.h>
#include <embr/hal/lock.h>
#include <embr/hal/pin.h>
#include <embr/hal/status.h>

/* ==== Standard Library Includes =========================================== */
#ifndef __cplusplus
#include <stdalign.h>
#endif
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/**
 * @brief Opaque byte storage size for one concrete platform SPI + DMA
 *        instance.
 * @since hal 2.0.0
 */
#define EMBR_HAL_SPI_STORAGE_SIZE (512U)

/* ==== Types =============================================================== */

/**
 * @brief Callback invoked in ISR context when an SPI DMA TX transfer completes.
 * @since hal 1.0.0
 */
typedef void (*embrHalSpiTxCpltFn_t)(void *pCtx);

/**
 * @brief Callback invoked in ISR context when an SPI DMA transfer started by
 *        embrHalSpiStart() completes, after the last bit has left the wire.
 *
 * Runs in an interrupt. May raise chip select via embrHalGpioWrite(), start
 * the next transfer via embrHalSpiStart(), and wake a task via ISR-safe OS
 * calls (e.g. embrOsSemGiveFromIsr() / embrOsHalWaiterDone()). Must not call
 * blocking HAL functions (embrHalSpiTransfer(), embrHalSpiCancel()) or take a
 * mutex.
 *
 * @since hal 3.0.0
 */
typedef void (*embrHalSpiDoneFn_t)(void *pCtx, embrHalStatus_t status);

/**
 * @brief Operations table for an 8-bit SPI master.
 * @since hal 1.0.0
 */
typedef struct embrHalSpiOps
{
    bool (*transmit)(
        void          *pCtx,
        const uint8_t *pData,
        uint16_t       len,
        uint32_t       timeoutMs
    );
    bool (*transmitDma)(void *pCtx, const uint8_t *pData, uint16_t len);
    /** Full-duplex blocking transfer. @since hal 3.0.0 */
    embrHalStatus_t (*transfer)(
        void          *pCtx,
        const uint8_t *pTx,
        uint8_t       *pRx,
        uint32_t       len,
        uint32_t       timeoutMs
    );
    /** Full-duplex DMA transfer (task or completion callback). @since hal 3.0.0 */
    embrHalStatus_t (*start)(
        void          *pCtx,
        const uint8_t *pTx,
        uint8_t       *pRx,
        uint32_t       len
    );
    /** Cancels an in-flight async transfer. @since hal 3.0.0 */
    void (*cancel)(void *pCtx);
} embrHalSpiOps_t;

/**
 * @brief Bound SPI bus interface (vtable + backend context pointer).
 * @since hal 1.0.0
 */
typedef struct embrHalSpi
{
    /** Operations vtable. */
    const embrHalSpiOps_t *pOps;
    /** Concrete HAL instance pointer. */
    void *pCtx;
    EMBR_HAL_LOCK_MEMBER
} embrHalSpi_t;

/**
 * @brief Caller-owned concrete SPI + TX DMA HAL object
 *        (interface + opaque storage).
 * @since hal 1.0.0
 */
typedef struct embrHalSpiObj
{
    /** Bound polymorphic interface. */
    embrHalSpi_t iface;
    /** Backend-private state. */
    alignas(8) uint8_t storage[EMBR_HAL_SPI_STORAGE_SIZE];
    EMBR_HAL_LOCK_STORAGE
} embrHalSpiObj_t;

/** @brief Portable SPI bus instance identifiers. @since hal 1.0.0 */
typedef enum embrHalSpiId
{
    EMBR_HAL_SPI_1 = 0U,
    EMBR_HAL_SPI_2,
    EMBR_HAL_SPI_3,
    /** SPI0 controller (e.g. RP2350 SPI0). @since hal 2.0.0 */
    EMBR_HAL_SPI_0,
} embrHalSpiId_t;

/** @brief The clock's idle level and sampling edge, by the usual numbers. @since hal 3.0.0 */
typedef enum embrHalSpiMode
{
    EMBR_HAL_SPI_MODE_0 = 0U, /**< Idles low, samples on the rising edge. */
    EMBR_HAL_SPI_MODE_1,      /**< Idles low, samples on the falling edge. */
    EMBR_HAL_SPI_MODE_2,      /**< Idles high, samples on the falling edge. */
    EMBR_HAL_SPI_MODE_3,      /**< Idles high, samples on the rising edge. */
} embrHalSpiMode_t;

/**
 * @brief Platform-neutral configuration for an SPI master + optional TX DMA
 *        stream.
 * @since hal 1.0.0
 */
typedef struct embrHalSpiConfig
{
    embrHalSpiId_t spi;
    /** The fastest clock the device takes; the bus runs at this or just below. */
    uint32_t         maxHz;
    embrHalSpiMode_t mode;
    embrHalPin_t     pinSck;
    embrHalPin_t     pinMosi;
    /** MISO pin, or #EMBR_HAL_PIN_NONE for send-only buses. @since hal 3.0.0 */
    embrHalPin_t pinMiso;
    /** Use DMA, which embrHalSpiTransmitDma() and embrHalSpiStart() need. */
    bool bDma;
    /** Its interrupt's priority, 0 (most urgent) to 15. */
    uint32_t irqPrio;
    /** What else the backend needs, e.g. `embrHalStm32SpiDma_t` on STM32. */
    const void          *pBackend;
    embrHalSpiTxCpltFn_t txCpltCb;
    void                *pTxCpltCtx;
    /** Completion callback for embrHalSpiStart(), called in ISR context. @since hal 3.0.0 */
    embrHalSpiDoneFn_t doneCb;
    /** Context passed to #doneCb. @since hal 3.0.0 */
    void *pDoneCtx;
} embrHalSpiConfig_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Factory initializing @p pObj in-place via the active
 *        `EMBR_HAL_BACKEND`.
 * @since hal 1.0.0
 */
bool embrHalSpiCreate(embrHalSpiObj_t *pObj, const embrHalSpiConfig_t *pCfg);

/**
 * @brief Dispatches the TX DMA stream interrupt for @p pObj.
 * @since hal 1.0.0
 */
void embrHalSpiDmaTxIrqHandler(embrHalSpiObj_t *pObj);

/**
 * @brief Dispatches the RX DMA stream interrupt for @p pObj.
 * @since hal 3.0.0
 */
void embrHalSpiDmaRxIrqHandler(embrHalSpiObj_t *pObj);

/**
 * @brief Dispatches the SPI peripheral interrupt for @p pObj.
 * @since hal 1.0.0
 */
void embrHalSpiIrqHandler(embrHalSpiObj_t *pObj);

/**
 * @brief Sends @p len bytes and waits for them. From a task only.
 * @return False if the bus was still busy after @p timeoutMs, or failed.
 * @since hal 1.0.0
 */
static inline bool
embrHalSpiTransmit(
    const embrHalSpi_t *pSpi,
    const uint8_t      *pData,
    uint16_t            len,
    uint32_t            timeoutMs
)
{
    if (pSpi == NULL || pSpi->pOps == NULL || pSpi->pOps->transmit == NULL ||
        !EMBR_HAL_LOCK_TAKE(pSpi, timeoutMs))
    {
        return false;
    }
    const bool bOk = pSpi->pOps->transmit(pSpi->pCtx, pData, len, timeoutMs);
    EMBR_HAL_LOCK_GIVE(pSpi);
    return bOk;
}

/**
 * @brief Starts sending @p len bytes with DMA; the config's `txCpltCb` reports
 *        the end, from an interrupt. @p pData must stay until then. From a task
 *        only.
 * @return False if a transfer is still running, or the bus has no DMA.
 * @since hal 1.0.0
 */
static inline bool
embrHalSpiTransmitDma(
    const embrHalSpi_t *pSpi,
    const uint8_t      *pData,
    uint16_t            len
)
{
    if (pSpi == NULL || pSpi->pOps == NULL || pSpi->pOps->transmitDma == NULL ||
        !EMBR_HAL_LOCK_TAKE(pSpi, 0U))
    {
        return false;
    }
    const bool bOk = pSpi->pOps->transmitDma(pSpi->pCtx, pData, len);
    EMBR_HAL_LOCK_GIVE(pSpi);
    return bOk;
}

/**
 * @brief Full-duplex blocking transfer of @p len bytes. From a task only.
 *
 * If @p pTx is NULL, `0xFF` bytes are sent; if @p pRx is NULL, received bytes
 * are discarded. Chip select stays the caller's responsibility.
 *
 * @return #EMBR_HAL_OK, #EMBR_HAL_INVALID, #EMBR_HAL_BUSY, #EMBR_HAL_TIMEOUT,
 *         or #EMBR_HAL_ERROR.
 * @since hal 3.0.0
 */
static inline embrHalStatus_t
embrHalSpiTransfer(
    const embrHalSpi_t *pSpi,
    const uint8_t      *pTx,
    uint8_t            *pRx,
    uint32_t            len,
    uint32_t            timeoutMs
)
{
    if (pSpi == NULL || pSpi->pOps == NULL || pSpi->pOps->transfer == NULL)
    {
        return EMBR_HAL_INVALID;
    }
    if (len == 0U)
    {
        return EMBR_HAL_OK;
    }
    if (!EMBR_HAL_LOCK_TAKE(pSpi, timeoutMs))
    {
        return EMBR_HAL_BUSY;
    }
    const embrHalStatus_t status =
        pSpi->pOps->transfer(pSpi->pCtx, pTx, pRx, len, timeoutMs);
    EMBR_HAL_LOCK_GIVE(pSpi);
    return status;
}

/**
 * @brief Starts a full-duplex DMA transfer of @p len bytes. May be called from
 *        a task or from inside the completion callback (`doneCb`).
 *
 * If @p pTx is NULL, `0xFF` bytes are sent; if @p pRx is NULL, received bytes
 * are discarded. Lengths exceeding one hardware DMA transfer are split in the
 * interrupt. `doneCb` fires from the interrupt once the last bit has left the
 * wire (chip select may go high in it). Buffers must remain valid until then.
 * With @p pRx, it and @p len must be multiples of #EMBR_HAL_DMA_ALIGN on a chip whose
 * RAM has a cache in front (the ESP32-P4): see #EMBR_HAL_DMA_BUFFER.
 *
 * @return #EMBR_HAL_OK, #EMBR_HAL_INVALID, #EMBR_HAL_BUSY,
 *         #EMBR_HAL_UNSUPPORTED (without DMA), or #EMBR_HAL_ERROR.
 * @since hal 3.0.0
 */
static inline embrHalStatus_t
embrHalSpiStart(
    const embrHalSpi_t *pSpi,
    const uint8_t      *pTx,
    uint8_t            *pRx,
    uint32_t            len
)
{
    if (pSpi == NULL || pSpi->pOps == NULL || pSpi->pOps->start == NULL ||
        len == 0U)
    {
        return EMBR_HAL_INVALID;
    }
    return pSpi->pOps->start(pSpi->pCtx, pTx, pRx, len);
}

/**
 * @brief Cancels an in-flight async transfer started by embrHalSpiStart() or
 *        embrHalSpiTransmitDma(). From a task only.
 *
 * Safe when idle or when the completion interrupt runs concurrently on another
 * core. After this returns, `doneCb` / `txCpltCb` will not run again for the
 * cancelled transfer.
 *
 * @since hal 3.0.0
 */
static inline void
embrHalSpiCancel(
    const embrHalSpi_t *pSpi
)
{
    if (pSpi == NULL || pSpi->pOps == NULL || pSpi->pOps->cancel == NULL)
    {
        return;
    }
    if (!EMBR_HAL_LOCK_TAKE(pSpi, EMBR_HAL_WAIT_FOREVER))
    {
        return;
    }
    pSpi->pOps->cancel(pSpi->pCtx);
    EMBR_HAL_LOCK_GIVE(pSpi);
}

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_hal */
