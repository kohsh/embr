/**
 * @file spi.h
 * @brief Portable SPI master TX (polling + optional DMA) HAL interface and
 *        factory.
 *
 * @addtogroup embr_hal
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/lock.h>
#include <embr/hal/pin.h>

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
 * @brief Opaque byte storage size for one concrete platform SPI + TX DMA
 *        instance.
 * @since hal 2.0.0
 */
#define EMBR_HAL_SPI_STORAGE_SIZE (384U)

/* ==== Types =============================================================== */

/**
 * @brief Callback invoked in ISR context when an SPI DMA TX transfer completes.
 * @since hal 1.0.0
 */
typedef void (*embrHalSpiTxCpltFn_t)(void *pCtx);

/**
 * @brief Operations table for an 8-bit SPI master transmitter.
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
    /** Use DMA, which embrHalSpiTransmitDma() needs. */
    bool bDma;
    /** Its interrupt's priority, 0 (most urgent) to 15. */
    uint32_t irqPrio;
    /** What else the backend needs, e.g. `embrHalStm32SpiDma_t` on STM32. */
    const void          *pBackend;
    embrHalSpiTxCpltFn_t txCpltCb;
    void                *pTxCpltCtx;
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

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_hal */
