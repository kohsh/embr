/**
 * @file irq_slot.h
 * @brief A callback that an interrupt calls and a task may take away at any moment.
 */

#pragma once

/* ==== Application Includes ================================================ */
#include "irq_port.h"

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>

/* ==== Type Definitions ==================================================== */

/** @brief The callback, and on which core it runs right now. */
typedef struct embrHalIrqSlot
{
    void (*callback)(void *pCtx);
    void             *pCtx;
    volatile uint32_t running; /**< The core, counted from 1; 0 if it isn't. */
} embrHalIrqSlot_t;

/* ==== Function Prototypes ================================================= */

/** @brief Puts a callback in. False if there is one. */
bool embrHalIrqSlotSet(
    embrHalIrqSlot_t       *pSlot,
    const embrHalIrqPort_t *pPort,
    void (*callback)(void *pCtx),
    void *pCtx
);

/** @brief For the interrupt: calls the callback, if there is one. */
void embrHalIrqSlotRun(embrHalIrqSlot_t *pSlot, const embrHalIrqPort_t *pPort);

/**
 * @brief Takes the callback out. When this returns it isn't running on another core,
 *        and won't start again.
 */
void
embrHalIrqSlotClear(embrHalIrqSlot_t *pSlot, const embrHalIrqPort_t *pPort);

/** @brief Waits until whatever @p pRunning says runs on another core has ended. */
void embrHalIrqAwaitOtherCore(
    const volatile uint32_t *pRunning,
    const embrHalIrqPort_t  *pPort
);
