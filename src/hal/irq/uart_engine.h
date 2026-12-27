/**
 * @file uart_engine.h
 * @brief The part of `uart.h` that works without the program: sending from memory, and
 *        receiving into a ring.
 */

#pragma once

/* ==== Application Includes ================================================ */
#include "async_op.h"

/* ==== Library Includes ==================================================== */
#include <embr/hal/uart.h>

/* ==== Type Definitions ==================================================== */

/** @brief The hardware. All of it is called with the lock held. */
typedef struct embrHalUartPort
{
    const embrHalIrqPort_t *pIrq;
    /** Starts sending; false if it can't. */
    bool (*txStart)(void *pHw, const uint8_t *pData, uint16_t len);
    /** True once the last byte has left the memory; clears the hardware's flag. */
    bool (*txIsOver)(void *pHw, embrHalStatus_t *pStatus);
    void (*txStop)(void *pHw);
    /** Starts receiving into @p pRing; false if it can't. */
    bool (*rxStart)(void *pHw, uint8_t *pRing, uint16_t ringBytes);
    /**
     * What has come since it was asked last. A DMA that writes to the ring by itself:
     * how many bytes, fewer than the ring has. A FIFO: gives its bytes to
     * embrHalUartEngineStore() and says 0. Sets @p pbLost if the hardware lost some.
     * Unless @p bAll, a FIFO keeps one byte: it says that the line has gone quiet only
     * while it isn't empty.
     */
    uint32_t (*rxTake)(void *pHw, bool bAll, bool *pbLost);
    void (*rxStop)(void *pHw);
} embrHalUartPort_t;

/** @brief One UART. The first member of the backend's struct, which is the ops' context. */
typedef struct embrHalUartEngine
{
    const embrHalUartPort_t *pPort;
    embrHalAsyncPort_t       txPort;
    embrHalAsyncOp_t         tx;
    embrHalAsyncPort_t       rxPort;
    embrHalAsyncOp_t         rx;
    uint8_t                 *pRing;
    uint16_t                 ringBytes;
    uint16_t                 head;     /**< Where the next byte goes. */
    uint32_t                 used;     /**< Bytes that wait. */
    bool                     bOverrun; /**< Since embrHalUartTakeOverrun(). */
    embrHalUartDoneFn_t      txDoneCb;
    embrHalUartRxReadyFn_t   rxReadyCb;
    void                    *pCbCtx;
} embrHalUartEngine_t;

/* ==== Function Prototypes ================================================= */

/** @brief Readies @p pEngine, at the start of the struct that the port's functions get. */
void embrHalUartEngineInit(
    embrHalUartEngine_t       *pEngine,
    const embrHalUartPort_t   *pPort,
    const embrHalUartConfig_t *pCfg
);

/** @brief With the lock held, from rxTake(): the next byte from a FIFO. */
void embrHalUartEngineStore(embrHalUartEngine_t *pEngine, uint8_t byte);

/** @brief The interrupt that says something about sending. */
void embrHalUartEngineTxInterrupt(embrHalUartEngine_t *pEngine);

/**
 * @brief An interrupt that says bytes have come.
 * @param pEngine The UART.
 * @param bPause  The line has gone quiet: calls back however little there is.
 */
void embrHalUartEngineRxInterrupt(embrHalUartEngine_t *pEngine, bool bPause);

/** @brief True while embrHalUartStartReceive() is on: then no byte is for `rxByteCb`. */
bool embrHalUartEngineIsReceiving(const embrHalUartEngine_t *pEngine);

/** @brief Takes the sender for a call that polls it. */
bool embrHalUartEngineBeginTransmit(embrHalUartEngine_t *pEngine);

/** @brief Gives it back. */
void embrHalUartEngineEndTransmit(embrHalUartEngine_t *pEngine);

/** @brief embrHalUartOps_t::startTransmit. */
embrHalStatus_t
embrHalUartEngineStartTransmit(void *pCtx, const uint8_t *pData, uint16_t len);

/** @brief embrHalUartOps_t::cancelTransmit. */
void embrHalUartEngineCancelTransmit(void *pCtx);

/** @brief embrHalUartOps_t::startReceive. */
embrHalStatus_t
embrHalUartEngineStartReceive(void *pCtx, uint8_t *pRing, uint16_t ringBytes);

/** @brief embrHalUartOps_t::receive. */
uint16_t embrHalUartEngineReceive(void *pCtx, uint8_t *pOut, uint16_t max);

/** @brief embrHalUartOps_t::takeOverrun. */
bool embrHalUartEngineTakeOverrun(void *pCtx);

/** @brief embrHalUartOps_t::stopReceive. */
void embrHalUartEngineStopReceive(void *pCtx);
