/**
 * @file irq_slot.c
 * @brief A callback shared between an interrupt and tasks, on one core or two.
 */

/* ==== Application Includes ================================================ */
#include "irq_slot.h"

/* ==== Library Includes ==================================================== */
#include <embr/hal/atomic.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Function Implementations ============================================ */

bool
embrHalIrqSlotSet
(
    embrHalIrqSlot_t       *pSlot,
    const embrHalIrqPort_t *pPort,
    void (*callback)(void *pCtx),
    void *pCtx
)
{
    const uint32_t state = pPort->lock();
    const bool     bFree = pSlot->callback == NULL;
    if (bFree)
    {
        pSlot->pCtx     = pCtx;
        pSlot->callback = callback;
    }
    pPort->unlock(state);
    return bFree;
}

void
embrHalIrqSlotRun
(
    embrHalIrqSlot_t       *pSlot,
    const embrHalIrqPort_t *pPort
)
{
    uint32_t state           = pPort->lock();
    void (*callback)(void *) = pSlot->callback;
    void *pCtx               = pSlot->pCtx;
    if (callback != NULL)
    {
        embrHalAtomicStoreU32Rel(&pSlot->running, pPort->core() + 1U);
    }
    pPort->unlock(state);
    if (callback == NULL)
    {
        return;
    }

    callback(
        pCtx
    ); // Without the lock: it may take its time, and clear the slot

    state = pPort->lock();
    embrHalAtomicStoreU32Rel(&pSlot->running, 0U);
    pPort->unlock(state);
}

void
embrHalIrqSlotClear
(
    embrHalIrqSlot_t       *pSlot,
    const embrHalIrqPort_t *pPort
)
{
    const uint32_t state = pPort->lock();
    pSlot->callback      = NULL;
    pPort->unlock(state);
    embrHalIrqAwaitOtherCore(&pSlot->running, pPort);
}

void
embrHalIrqAwaitOtherCore
(
    const volatile uint32_t *pRunning,
    const embrHalIrqPort_t  *pPort
)
{
    // On this core it can only be the caller's own callback, or one that the
    // caller, an interrupt itself, has interrupted. Waiting would never end.
    const uint32_t running = embrHalAtomicLoadU32Acq(pRunning);
    if (running == 0U || running == (pPort->core() + 1U))
    {
        return;
    }
    while (embrHalAtomicLoadU32Acq(pRunning) == running)
    {
    }
}
