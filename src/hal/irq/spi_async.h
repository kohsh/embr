/**
 * @file spi_async.h
 * @brief SPI transfers by DMA, in chunks as long as the DMA can: what is the same on
 *        every chip. A backend only starts and stops its DMA.
 */

#pragma once

/* ==== Application Includes ================================================ */
#include "async_op.h"

/* ==== Library Includes ==================================================== */
#include <embr/hal/spi.h>

/* ==== Type Definitions ==================================================== */

/** @brief What the DMA sends and receives in one go. */
typedef struct embrHalSpiChunk
{
    const uint8_t *pTx; /**< NULL: send 0xFF. */
    uint8_t       *pRx; /**< NULL: drop what comes. */
    uint32_t       len;
} embrHalSpiChunk_t;

/** @brief The chip's DMA. All of it is called with the lock held. */
typedef struct embrHalSpiAsyncPort
{
    const embrHalIrqPort_t *pIrq;
    /** Starts a chunk; false if the DMA refuses. */
    bool (*arm)(void *pHw, const embrHalSpiChunk_t *pChunk);
    /** True if the chunk armed last is over, once: clears the hardware's flag. */
    bool (*takeDone)(void *pHw, embrHalStatus_t *pStatus);
    /** Stops the DMA and clears what it left, the flag of takeDone() too. */
    void (*stop)(void *pHw);
} embrHalSpiAsyncPort_t;

/** @brief One SPI's transfer. */
typedef struct embrHalSpiAsync
{
    const embrHalSpiAsyncPort_t *pPort;
    void                        *pHw;
    embrHalAsyncPort_t           opPort;
    embrHalAsyncOp_t             op;
    embrHalSpiDoneFn_t           doneCb;
    void                        *pDoneCtx;
    embrHalSpiTxCpltFn_t         txCpltCb;
    void                        *pTxCpltCtx;
    /** What is left, the chunk that runs included. */
    embrHalSpiChunk_t left;
    uint32_t          maxChunk;
    bool              bTransmitDma; /**< From embrHalSpiTransmitDma(). */
} embrHalSpiAsync_t;

/* ==== Function Prototypes ================================================= */

/** @brief Readies @p pSpi, idle, with the callbacks of @p pCfg. */
void embrHalSpiAsyncInit(
    embrHalSpiAsync_t           *pSpi,
    const embrHalSpiAsyncPort_t *pPort,
    void                        *pHw,
    const embrHalSpiConfig_t    *pCfg
);

/** @brief Takes the SPI for a transfer that the caller polls; false if it is in use. */
bool embrHalSpiAsyncBeginBlocking(embrHalSpiAsync_t *pSpi);

/** @brief Gives it back. */
void embrHalSpiAsyncEndBlocking(embrHalSpiAsync_t *pSpi);

/**
 * @brief Starts a transfer, in chunks if it is long.
 * @param pSpi         The SPI.
 * @param pAll         All of the transfer.
 * @param maxChunk     The most bytes that the hardware moves in one go.
 * @param bTransmitDma Report the end to `txCpltCb` and not to `doneCb`.
 * @return EMBR_HAL_BUSY while another transfer runs.
 */
embrHalStatus_t embrHalSpiAsyncStart(
    embrHalSpiAsync_t       *pSpi,
    const embrHalSpiChunk_t *pAll,
    uint32_t                 maxChunk,
    bool                     bTransmitDma
);

/** @brief The interrupt: starts the next chunk, or calls back after the last. */
void embrHalSpiAsyncInterrupt(embrHalSpiAsync_t *pSpi);

/** @brief embrHalSpiCancel(). */
void embrHalSpiAsyncCancel(embrHalSpiAsync_t *pSpi);
