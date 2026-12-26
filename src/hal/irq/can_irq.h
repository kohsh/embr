/**
 * @file can_irq.h
 * @brief What a CAN backend's interrupt shares with tasks: the queue of received frames,
 *        and the gate that lets a stop wait for the interrupt.
 */

#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/atomic.h>
#include <embr/hal/can.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ==== Type Definitions ==================================================== */

/**
 * @brief Lock-free SPSC RX ring shared between the CAN ISR (producer) and task
 *        (consumer), with monotonic lost-frame accounting.
 */
typedef struct embrHalCanRxRing
{
    embrHalCanFrame_t slots[EMBR_HAL_CAN_RX_RING_CAPACITY];
    volatile uint32_t head;
    volatile uint32_t tail;
    volatile uint32_t lostTotal;
    volatile uint32_t lostAcked;
} embrHalCanRxRing_t;

/**
 * @brief Cross-core quiesce gate guaranteeing no CAN ISR callback runs after
 *        embrHalCanStop() returns.
 */
typedef struct embrHalCanIrqGate
{
    /** Bit 0 = IN_ISR, Bit 1 = STOPPED. */
    volatile uint32_t state;
} embrHalCanIrqGate_t;

/* ==== Inline Functions: The Queue ========================================= */

/** @brief Resets @p pRing to empty with zero lost frames. */
static inline void
embrHalCanRxRingInit(
    embrHalCanRxRing_t *pRing
)
{
    if (pRing != NULL)
    {
        pRing->head      = 0U;
        pRing->tail      = 0U;
        pRing->lostTotal = 0U;
        pRing->lostAcked = 0U;
    }
}

/**
 * @brief Records one dropped frame from the ISR (e.g. hardware FIFO overrun).
 *        From the CAN interrupt only.
 */
static inline void
embrHalCanRxRingNoteLostIsr(
    embrHalCanRxRing_t *pRing
)
{
    const uint32_t lost = pRing->lostTotal;
    embrHalAtomicStoreU32Rel(&pRing->lostTotal, lost + 1U);
}

/**
 * @brief Pushes one received frame into @p pRing from the CAN interrupt.
 * @return True if stored, false if the ring was full (increments lost counter).
 */
static inline bool
embrHalCanRxRingPushIsr(
    embrHalCanRxRing_t      *pRing,
    const embrHalCanFrame_t *pFrame
)
{
    const uint32_t head = pRing->head;
    const uint32_t tail = embrHalAtomicLoadU32Acq(&pRing->tail);
    if ((head - tail) >= EMBR_HAL_CAN_RX_RING_CAPACITY)
    {
        embrHalCanRxRingNoteLostIsr(pRing);
        return false;
    }
    pRing->slots[head & (EMBR_HAL_CAN_RX_RING_CAPACITY - 1U)] = *pFrame;
    embrHalAtomicStoreU32Rel(&pRing->head, head + 1U);
    return true;
}

/**
 * @brief Step 1 of task-side pop: checks whether a frame is ready and returns
 *        its tail index. Exposed so host tests can inject interrupts between steps.
 */
static inline bool
embrHalCanRxRingPopBegin(
    const embrHalCanRxRing_t *pRing,
    uint32_t                 *pTail
)
{
    const uint32_t tail = pRing->tail;
    const uint32_t head = embrHalAtomicLoadU32Acq(&pRing->head);
    if (head == tail)
    {
        return false;
    }
    *pTail = tail;
    return true;
}

/** @brief Step 2 of task-side pop: copies the frame at @p tail. */
static inline void
embrHalCanRxRingPopCopy(
    const embrHalCanRxRing_t *pRing,
    uint32_t                  tail,
    embrHalCanFrame_t        *pFrame
)
{
    *pFrame = pRing->slots[tail & (EMBR_HAL_CAN_RX_RING_CAPACITY - 1U)];
}

/** @brief Step 3 of task-side pop: releases the slot to the ISR. */
static inline void
embrHalCanRxRingPopCommit(
    embrHalCanRxRing_t *pRing,
    uint32_t            tail
)
{
    embrHalAtomicStoreU32Rel(&pRing->tail, tail + 1U);
}

/** @brief Pops one frame from @p pRing (task side). */
static inline bool
embrHalCanRxRingPop(
    embrHalCanRxRing_t *pRing,
    embrHalCanFrame_t  *pFrame
)
{
    uint32_t tail = 0U;
    if (!embrHalCanRxRingPopBegin(pRing, &tail))
    {
        return false;
    }
    embrHalCanRxRingPopCopy(pRing, tail, pFrame);
    embrHalCanRxRingPopCommit(pRing, tail);
    return true;
}

/**
 * @brief Step 1 of task-side lost-frame take: snapshots total and acknowledged
 *        counts. Exposed for exhaustive ISR interleaving tests.
 */
static inline uint32_t
embrHalCanRxRingTakeLostRead(
    const embrHalCanRxRing_t *pRing,
    uint32_t                 *pTotal
)
{
    const uint32_t total = embrHalAtomicLoadU32Acq(&pRing->lostTotal);
    const uint32_t acked = pRing->lostAcked;
    *pTotal              = total;
    return total - acked;
}

/** @brief Step 2 of task-side lost-frame take: advances acknowledged count. */
static inline void
embrHalCanRxRingTakeLostCommit(
    embrHalCanRxRing_t *pRing,
    uint32_t            total
)
{
    embrHalAtomicStoreU32Rel(&pRing->lostAcked, total);
}

/** @brief Atomically takes and clears the number of frames lost since last call. */
static inline uint32_t
embrHalCanRxRingTakeLost(
    embrHalCanRxRing_t *pRing
)
{
    uint32_t       total = 0U;
    const uint32_t delta = embrHalCanRxRingTakeLostRead(pRing, &total);
    if (delta != 0U)
    {
        embrHalCanRxRingTakeLostCommit(pRing, total);
    }
    return delta;
}

/* ==== Inline Functions: The Gate ========================================== */

/** @brief Initializes @p pGate to active (not stopped, not in ISR). */
static inline void
embrHalCanIrqGateInit(
    embrHalCanIrqGate_t *pGate
)
{
    if (pGate != NULL)
    {
        embrHalAtomicStoreU32Rel(&pGate->state, 0U);
    }
}

/**
 * @brief Enters the ISR callback section.
 * @return True if callbacks may run (caller MUST call embrHalCanIrqGateExit());
 *         false if stop was already requested (do not invoke callbacks or Exit).
 */
static inline bool
embrHalCanIrqGateEnter(
    embrHalCanIrqGate_t *pGate
)
{
    const uint32_t prev = embrHalAtomicFetchOrU32(&pGate->state, 1U);
    if ((prev & 2U) != 0U)
    {
        // Stop was already requested: clear IN_ISR while keeping STOPPED set.
        embrHalAtomicStoreU32Rel(&pGate->state, 2U);
        return false;
    }
    return true;
}

/** @brief Leaves the ISR callback section started by embrHalCanIrqGateEnter(). */
static inline void
embrHalCanIrqGateExit(
    embrHalCanIrqGate_t *pGate
)
{
    const uint32_t prev = embrHalAtomicExchangeU32(&pGate->state, 0U);
    if ((prev & 2U) != 0U)
    {
        // Stop arrived while we were inside the ISR: publish final STOPPED state.
        embrHalAtomicStoreU32Rel(&pGate->state, 2U);
    }
}

/**
 * @brief Step 1 of task-side stop: marks the gate stopped so no future ISR
 *        enters callbacks. Call after disabling the hardware IRQ.
 * @return True if an ISR was active and embrHalCanIrqGateStopWait() must wait.
 */
static inline bool
embrHalCanIrqGateStopBegin(
    embrHalCanIrqGate_t *pGate
)
{
    const uint32_t prev = embrHalAtomicFetchOrU32(&pGate->state, 2U);
    return (prev & 1U) != 0U;
}

/** @brief Step 2 of task-side stop: spins until the active ISR reaches Exit(). */
static inline void
embrHalCanIrqGateStopWait(
    const embrHalCanIrqGate_t *pGate
)
{
    while (embrHalAtomicLoadU32Acq(&pGate->state) != 2U)
    {
    }
}

/** @brief Marks @p pGate stopped and waits for any in-flight ISR to finish. */
static inline void
embrHalCanIrqGateStop(
    embrHalCanIrqGate_t *pGate
)
{
    if (embrHalCanIrqGateStopBegin(pGate))
    {
        embrHalCanIrqGateStopWait(pGate);
    }
}
