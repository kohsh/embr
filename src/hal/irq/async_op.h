/**
 * @file async_op.h
 * @brief Something the hardware does by itself and ends with an interrupt: starting it,
 *        its callback, and cancelling it. The same for every peripheral and chip.
 */

#pragma once

/* ==== Application Includes ================================================ */
#include "async_gate.h"
#include "irq_port.h"

/* ==== Library Includes ==================================================== */
#include <embr/hal/status.h>

/* ==== Type Definitions ==================================================== */

/** @brief Whom to call once it is over. */
typedef struct embrHalAsyncDone
{
    void (*callback)(void *pCtx, embrHalStatus_t status); /**< May be NULL. */
    void           *pCtx;
    embrHalStatus_t status;
} embrHalAsyncDone_t;

/** @brief The hardware. All of it is called with the lock held. */
typedef struct embrHalAsyncPort
{
    const embrHalIrqPort_t *pIrq;
    /** Starts what @p pWhat describes; false if the hardware refuses. */
    bool (*start)(void *pHw, const void *pWhat);
    /**
     * True once what was started last is over, or has failed: clears the hardware's
     * flag and fills in @p pDone. It may also start the next part and say false.
     */
    bool (*isOver)(void *pHw, embrHalAsyncDone_t *pDone);
    /** Stops it, and clears what it left for isOver(). */
    void (*stop)(void *pHw);
} embrHalAsyncPort_t;

/** @brief One peripheral, or one direction of it. */
typedef struct embrHalAsyncOp
{
    const embrHalAsyncPort_t *pPort;
    void                     *pHw;
    embrHalAsyncGate_t        gate;
} embrHalAsyncOp_t;

/* ==== Function Prototypes ================================================= */

/** @brief Readies @p pOp, idle. @p pHw is what the port's functions get. */
void embrHalAsyncOpInit(
    embrHalAsyncOp_t         *pOp,
    const embrHalAsyncPort_t *pPort,
    void                     *pHw
);

/** @brief Takes the peripheral for a call that polls it; false if it is in use. */
bool embrHalAsyncOpBeginBlocking(embrHalAsyncOp_t *pOp);

/** @brief Gives it back. */
void embrHalAsyncOpEndBlocking(embrHalAsyncOp_t *pOp);

/**
 * @brief Starts it. From a task, or from the callback of the one before.
 * @return #EMBR_HAL_BUSY if it is in use, #EMBR_HAL_ERROR if the hardware refuses.
 */
embrHalStatus_t embrHalAsyncOpStart(embrHalAsyncOp_t *pOp, const void *pWhat);

/** @brief For the interrupt: calls back if it is over. */
void embrHalAsyncOpInterrupt(embrHalAsyncOp_t *pOp);

/**
 * @brief Stops it. When this returns the callback isn't running on another core and
 *        won't run any more, and what the callback has started is stopped too.
 */
void embrHalAsyncOpCancel(embrHalAsyncOp_t *pOp);
