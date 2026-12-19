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
#include <embr/hal/gpio.h>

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

/** @brief Portable SPI clock divider prescaler options. @since hal 1.0.0 */
typedef enum embrHalSpiPrescaler
{
    EMBR_HAL_SPI_PRESCALER_2 = 0U,
    EMBR_HAL_SPI_PRESCALER_4,
    EMBR_HAL_SPI_PRESCALER_8,
    EMBR_HAL_SPI_PRESCALER_16,
    EMBR_HAL_SPI_PRESCALER_32,
    EMBR_HAL_SPI_PRESCALER_64,
    EMBR_HAL_SPI_PRESCALER_128,
    EMBR_HAL_SPI_PRESCALER_256,
} embrHalSpiPrescaler_t;

/**
 * @brief Portable SPI DMA stream binding descriptor
 *        (`bEnabled == false` disables DMA).
 * @since hal 1.0.0
 */
typedef struct embrHalSpiDmaConfig
{
    bool bEnabled;
    /** DMA controller number (e.g. 1 or 2). */
    uint8_t controller;
    /** Stream index (0..7). */
    uint8_t stream;
    /** Channel selection (0..7). */
    uint8_t channel;
    /** Interrupt preemption priority. */
    uint32_t irqPrio;
} embrHalSpiDmaConfig_t;

/**
 * @brief Platform-neutral configuration for an SPI master + optional TX DMA
 *        stream.
 * @since hal 1.0.0
 */
typedef struct embrHalSpiConfig
{
    embrHalSpiId_t        spi;
    embrHalSpiPrescaler_t prescaler;
    embrHalGpioAfPin_t    pinSck;
    embrHalGpioAfPin_t    pinMosi;
    embrHalSpiDmaConfig_t dmaTx;
    embrHalSpiTxCpltFn_t  txCpltCb;
    void                 *pTxCpltCtx;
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
 * @brief Performs a blocking SPI transmit on a bound SPI bus.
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
    if (pSpi != NULL && pSpi->pOps != NULL && pSpi->pOps->transmit != NULL)
    {
        return pSpi->pOps->transmit(pSpi->pCtx, pData, len, timeoutMs);
    }
    return false;
}

/**
 * @brief Starts an asynchronous DMA SPI transmit (returns false if unavailable
 *        or busy).
 * @since hal 1.0.0
 */
static inline bool
embrHalSpiTransmitDma(
    const embrHalSpi_t *pSpi,
    const uint8_t      *pData,
    uint16_t            len
)
{
    if (pSpi != NULL && pSpi->pOps != NULL && pSpi->pOps->transmitDma != NULL)
    {
        return pSpi->pOps->transmitDma(pSpi->pCtx, pData, len);
    }
    return false;
}

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_hal */
