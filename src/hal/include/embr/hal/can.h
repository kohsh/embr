/**
 * @file can.h
 * @brief Portable CAN 2.0 and CAN FD HAL interface, bit-timing arithmetic, and
 *        ISR-shared RX ring / stop gate.
 *
 * Supported on STM32G474 (FDCAN: classic CAN and CAN FD) and ESP32-P4 /
 * ESP32-S3 (TWAI: classic CAN only). Chips without CAN return
 * #EMBR_HAL_UNSUPPORTED (and embrHalCanCreate() returns false).
 *
 * @addtogroup embr_hal
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/atomic.h>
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
#include <string.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/** @brief Opaque byte storage size for one concrete CAN backend instance. @since hal 3.0.0 */
#define EMBR_HAL_CAN_STORAGE_SIZE (3200U)

/** @brief Number of frame slots in the ISR-to-task RX ring (power of two). @since hal 3.0.0 */
#define EMBR_HAL_CAN_RX_RING_CAPACITY (32U)

/** @brief Maximum 11-bit standard CAN identifier. @since hal 3.0.0 */
#define EMBR_HAL_CAN_STD_ID_MAX (0x7FFU)

/** @brief Maximum 29-bit extended CAN identifier. @since hal 3.0.0 */
#define EMBR_HAL_CAN_EXT_ID_MAX (0x1FFFFFFFU)

/** @brief Maximum payload length of a classic CAN frame in bytes. @since hal 3.0.0 */
#define EMBR_HAL_CAN_CLASSIC_MAX_LEN (8U)

/** @brief Maximum payload length of a CAN FD frame in bytes. @since hal 3.0.0 */
#define EMBR_HAL_CAN_FD_MAX_LEN (64U)

/* ==== Types =============================================================== */

/** @brief CAN controller operating mode. @since hal 3.0.0 */
typedef enum embrHalCanMode
{
    EMBR_HAL_CAN_MODE_NORMAL = 0U,
    EMBR_HAL_CAN_MODE_LOOPBACK,
    EMBR_HAL_CAN_MODE_LISTEN_ONLY,
} embrHalCanMode_t;

/** @brief CAN controller error state (ISO 11898-1). @since hal 3.0.0 */
typedef enum embrHalCanState
{
    EMBR_HAL_CAN_STATE_ACTIVE = 0U,
    EMBR_HAL_CAN_STATE_WARNING,
    EMBR_HAL_CAN_STATE_PASSIVE,
    EMBR_HAL_CAN_STATE_BUS_OFF,
} embrHalCanState_t;

/**
 * @brief Acceptance filter: matches frames whose format equals @c bExtended and
 *        whose identifier satisfies `(rxId & mask) == (id & mask)`.
 * @since hal 3.0.0
 */
typedef struct embrHalCanFilter
{
    uint32_t id;
    uint32_t mask;
    bool     bExtended;
} embrHalCanFilter_t;

/** @brief One classic CAN or CAN FD frame. @since hal 3.0.0 */
typedef struct embrHalCanFrame
{
    uint32_t id;
    bool     bExtended;
    bool     bRemote;
    bool     bFd;
    bool     bBitRateSwitch;
    /** Payload length in bytes: 0..8 for classic CAN, or 0..8/12/16/20/24/32/48/64 for CAN FD. */
    uint8_t len;
    uint8_t data[EMBR_HAL_CAN_FD_MAX_LEN];
} embrHalCanFrame_t;

/**
 * @brief Called in the CAN interrupt after a received frame is placed into the
 *        RX ring.
 *
 * May call embrHalCanGetState() or OS FromISR wake-up primitives. Must not
 * block or call embrHalCanSend(), embrHalCanReceive(), embrHalCanRecover(), or
 * embrHalCanStop().
 *
 * @since hal 3.0.0
 */
typedef void (*embrHalCanRxFn_t)(void *pCtx);

/**
 * @brief Called in the CAN interrupt when the controller error state changes.
 *
 * May call embrHalCanGetState() or OS FromISR wake-up primitives. Must not
 * block or call embrHalCanSend(), embrHalCanReceive(), embrHalCanRecover(), or
 * embrHalCanStop().
 *
 * @since hal 3.0.0
 */
typedef void (*embrHalCanStateFn_t)(void *pCtx, embrHalCanState_t state);

/** @brief Platform-neutral configuration for a CAN controller. @since hal 3.0.0 */
typedef struct embrHalCanConfig
{
    /** Controller index (0 = FDCAN1 / TWAI0, 1 = FDCAN2 / TWAI1, ...). */
    uint8_t unit;
    /** Nominal (arbitration-phase) bitrate in bits per second. */
    uint32_t bitrate;
    /** Data-phase bitrate for CAN FD in bits per second, or 0 for classic only. */
    uint32_t            dataBitrate;
    embrHalPin_t        pinTx;
    embrHalPin_t        pinRx;
    embrHalCanMode_t    mode;
    embrHalCanFilter_t  filter;
    /** Interrupt priority, 0 (most urgent) to 15. */
    uint32_t            irqPrio;
    embrHalCanRxFn_t    rxCb;
    embrHalCanStateFn_t stateCb;
    void               *pCbCtx;
} embrHalCanConfig_t;

/** @brief Operations table for a CAN controller backend. @since hal 3.0.0 */
typedef struct embrHalCanOps
{
    embrHalStatus_t (*send)(
        void                    *pCtx,
        const embrHalCanFrame_t *pFrame,
        uint32_t                 timeoutMs
    );
    embrHalStatus_t (*receive)(
        void              *pCtx,
        embrHalCanFrame_t *pFrame,
        uint32_t           timeoutMs
    );
    uint32_t (*takeLost)(void *pCtx);
    embrHalCanState_t (*getState)(void *pCtx);
    embrHalStatus_t (*recover)(void *pCtx);
    void (*stop)(void *pCtx);
} embrHalCanOps_t;

/** @brief Bound CAN controller interface (vtable + backend context). @since hal 3.0.0 */
typedef struct embrHalCan
{
    const embrHalCanOps_t *pOps;
    void                  *pCtx;
    /** True if the backend hardware supports CAN FD. */
    bool bSupportsFd;
    /** True if this instance was configured with a non-zero dataBitrate. */
    bool bFdEnabled;
    EMBR_HAL_LOCK_MEMBER
} embrHalCan_t;

/** @brief Caller-owned concrete CAN HAL object (interface + fixed storage). @since hal 3.0.0 */
typedef struct embrHalCanObj
{
    embrHalCan_t iface;
    alignas(8) uint8_t storage[EMBR_HAL_CAN_STORAGE_SIZE];
    EMBR_HAL_LOCK_STORAGE
} embrHalCanObj_t;

/** @brief Register limits for portable CAN bit-timing calculation. @since hal 3.0.0 */
typedef struct embrHalCanTimingLimits
{
    uint32_t brpMin;
    uint32_t brpMax;
    /** Allowed prescaler increment (1 for STM32 FDCAN, 2 for ESP32 TWAI). */
    uint32_t brpStep;
    uint32_t tseg1Min;
    uint32_t tseg1Max;
    uint32_t tseg2Min;
    uint32_t tseg2Max;
    uint32_t sjwMax;
} embrHalCanTimingLimits_t;

/** @brief Computed CAN bit timing (`clockHz == bitrate * brp * (1 + tseg1 + tseg2)`). @since hal 3.0.0 */
typedef struct embrHalCanBitTiming
{
    uint32_t brp;
    uint32_t tseg1;
    uint32_t tseg2;
    uint32_t sjw;
} embrHalCanBitTiming_t;

/**
 * @brief Lock-free SPSC RX ring shared between the CAN ISR (producer) and task
 *        (consumer), with monotonic lost-frame accounting.
 * @since hal 3.0.0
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
 * @since hal 3.0.0
 */
typedef struct embrHalCanIrqGate
{
    /** Bit 0 = IN_ISR, Bit 1 = STOPPED. */
    volatile uint32_t state;
} embrHalCanIrqGate_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Initializes @p pObj in place via the active `EMBR_HAL_BACKEND`.
 *        From a task only.
 * @return False on invalid configuration, unsupported FD on classic-only chips,
 *         unachievable bitrate, or chips without CAN.
 * @since hal 3.0.0
 */
bool embrHalCanCreate(embrHalCanObj_t *pObj, const embrHalCanConfig_t *pCfg);

/**
 * @brief Dispatches the CAN peripheral interrupt for @p pObj (used on targets
 *        whose vector table calls the handler directly, such as STM32).
 *        From an interrupt only.
 * @since hal 3.0.0
 */
void embrHalCanIrqHandler(embrHalCanObj_t *pObj);

/* ==== Portable Helpers: DLC, Validation, Filter & Timing ================== */

/**
 * @brief Maps a payload length in bytes to its 4-bit CAN/CAN-FD DLC.
 * @return False if @p len is not a legal length for @p bFd.
 * @since hal 3.0.0
 */
static inline bool
embrHalCanLenToDlc(
    uint8_t  len,
    bool     bFd,
    uint8_t *pDlc
)
{
    if (pDlc == NULL)
    {
        return false;
    }
    if (len <= 8U)
    {
        *pDlc = len;
        return true;
    }
    if (!bFd)
    {
        return false;
    }
    switch (len)
    {
        case 12U: *pDlc = 9U; return true;
        case 16U: *pDlc = 10U; return true;
        case 20U: *pDlc = 11U; return true;
        case 24U: *pDlc = 12U; return true;
        case 32U: *pDlc = 13U; return true;
        case 48U: *pDlc = 14U; return true;
        case 64U: *pDlc = 15U; return true;
        default: return false;
    }
}

/** @brief Maps a 4-bit CAN/CAN-FD DLC to its payload length in bytes. @since hal 3.0.0 */
static inline uint8_t
embrHalCanDlcToLen(
    uint8_t dlc,
    bool    bFd
)
{
    static const uint8_t kFdLens[16] = {
        0U, 1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U, 12U, 16U, 20U, 24U, 32U, 48U, 64U,
    };
    if (dlc <= 8U)
    {
        return dlc;
    }
    return bFd ? kFdLens[dlc & 0x0FU] : 8U;
}

/**
 * @brief Validates a CAN frame against protocol rules and controller FD capability.
 * @since hal 3.0.0
 */
static inline embrHalStatus_t
embrHalCanValidateFrame(
    const embrHalCanFrame_t *pFrame,
    bool                     bSupportsFd,
    bool                     bFdEnabled
)
{
    if (pFrame == NULL)
    {
        return EMBR_HAL_INVALID;
    }
    const uint32_t maxId =
        pFrame->bExtended ? EMBR_HAL_CAN_EXT_ID_MAX : EMBR_HAL_CAN_STD_ID_MAX;
    if (pFrame->id > maxId)
    {
        return EMBR_HAL_INVALID;
    }
    if (pFrame->bFd)
    {
        if (!bSupportsFd)
        {
            return EMBR_HAL_UNSUPPORTED;
        }
        if (!bFdEnabled || pFrame->bRemote)
        {
            return EMBR_HAL_INVALID;
        }
    }
    else if (pFrame->bBitRateSwitch)
    {
        return EMBR_HAL_INVALID;
    }
    uint8_t dlc = 0U;
    if (!embrHalCanLenToDlc(pFrame->len, pFrame->bFd, &dlc))
    {
        return EMBR_HAL_INVALID;
    }
    return EMBR_HAL_OK;
}

/** @brief Returns true if (@p id, @p bExtended) matches @p pFilter. @since hal 3.0.0 */
static inline bool
embrHalCanFilterMatches(
    const embrHalCanFilter_t *pFilter,
    uint32_t                  id,
    bool                      bExtended
)
{
    if (pFilter == NULL || pFilter->bExtended != bExtended)
    {
        return false;
    }
    return (id & pFilter->mask) == (pFilter->id & pFilter->mask);
}

/**
 * @brief Computes exact CAN bit timing with sample point near 87.5 %.
 *
 * Refuses any bitrate that cannot be produced exactly (`clockHz % bitrate != 0`
 * or no valid `(brp, tseg1, tseg2)` inside @p pLimits).
 *
 * @since hal 3.0.0
 */
static inline bool
embrHalCanCalcTiming(
    uint32_t                        clockHz,
    uint32_t                        bitrate,
    const embrHalCanTimingLimits_t *pLimits,
    embrHalCanBitTiming_t          *pOut
)
{
    if (pLimits == NULL || pOut == NULL || clockHz == 0U || bitrate == 0U ||
        pLimits->brpMin == 0U || pLimits->brpMax < pLimits->brpMin ||
        pLimits->brpStep == 0U || pLimits->tseg1Min == 0U ||
        pLimits->tseg1Max < pLimits->tseg1Min || pLimits->tseg2Min == 0U ||
        pLimits->tseg2Max < pLimits->tseg2Min || pLimits->sjwMax == 0U)
    {
        return false;
    }
    if ((clockHz % bitrate) != 0U)
    {
        return false;
    }

    const uint32_t totalTicks = clockHz / bitrate;
    const uint32_t minTq      = 1U + pLimits->tseg1Min + pLimits->tseg2Min;
    const uint32_t maxTqLimit = 1U + pLimits->tseg1Max + pLimits->tseg2Max;
    const uint32_t maxTq =
        (totalTicks < maxTqLimit) ? totalTicks : maxTqLimit;

    bool                  bFound    = false;
    uint32_t              bestErr   = UINT32_MAX;
    bool                  bBestT2Ge = false;
    uint32_t              bestTq    = 0U;
    embrHalCanBitTiming_t best      = {0U, 0U, 0U, 0U};

    for (uint32_t tq = minTq; tq <= maxTq; ++tq)
    {
        if ((totalTicks % tq) != 0U)
        {
            continue;
        }
        const uint32_t brp = totalTicks / tq;
        if (brp < pLimits->brpMin || brp > pLimits->brpMax ||
            ((brp - pLimits->brpMin) % pLimits->brpStep) != 0U)
        {
            continue;
        }

        // Target sample point = 7/8 = 87.5 %: (1 + tseg1) / tq ~= 7 / 8.
        uint32_t spTq = ((tq * 7U) + 4U) / 8U;
        if (spTq <= pLimits->tseg1Min)
        {
            spTq = 1U + pLimits->tseg1Min;
        }
        uint32_t tseg1 = spTq - 1U;
        if (tseg1 > pLimits->tseg1Max)
        {
            tseg1 = pLimits->tseg1Max;
        }
        if (tq <= (1U + tseg1))
        {
            tseg1 = tq - 1U - pLimits->tseg2Min;
        }
        uint32_t tseg2 = tq - 1U - tseg1;
        if (tseg2 < pLimits->tseg2Min)
        {
            tseg2 = pLimits->tseg2Min;
            tseg1 = tq - 1U - tseg2;
        }
        else if (tseg2 > pLimits->tseg2Max)
        {
            tseg2 = pLimits->tseg2Max;
            tseg1 = tq - 1U - tseg2;
        }
        if (tseg1 < pLimits->tseg1Min || tseg1 > pLimits->tseg1Max ||
            tseg2 < pLimits->tseg2Min || tseg2 > pLimits->tseg2Max)
        {
            continue;
        }

        // Sample point error in 1/10000 units against 8750 (87.50 %).
        const uint32_t spPermyriad = ((1U + tseg1) * 10000U) / tq;
        const uint32_t err = (spPermyriad >= 8750U) ? (spPermyriad - 8750U)
                                                    : (8750U - spPermyriad);
        const bool     bT2Ge = (tseg2 >= 2U);

        const bool bBetter =
            !bFound || (err < bestErr) ||
            (err == bestErr && bT2Ge && !bBestT2Ge) ||
            (err == bestErr && bT2Ge == bBestT2Ge && tq > bestTq);
        if (bBetter)
        {
            uint32_t sjw = (tseg2 < tseg1) ? tseg2 : tseg1;
            if (sjw > pLimits->sjwMax)
            {
                sjw = pLimits->sjwMax;
            }
            if (sjw == 0U)
            {
                sjw = 1U;
            }
            best.brp    = brp;
            best.tseg1  = tseg1;
            best.tseg2  = tseg2;
            best.sjw    = sjw;
            bestErr     = err;
            bBestT2Ge   = bT2Ge;
            bestTq      = tq;
            bFound      = true;
        }
    }

    if (!bFound)
    {
        return false;
    }
    *pOut = best;
    return true;
}

/* ==== Portable Helpers: ISR-Shared RX Ring ================================ */

/** @brief Resets @p pRing to empty with zero lost frames. @since hal 3.0.0 */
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
 * @since hal 3.0.0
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
 * @since hal 3.0.0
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
 * @since hal 3.0.0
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

/** @brief Step 2 of task-side pop: copies the frame at @p tail. @since hal 3.0.0 */
static inline void
embrHalCanRxRingPopCopy(
    const embrHalCanRxRing_t *pRing,
    uint32_t                  tail,
    embrHalCanFrame_t        *pFrame
)
{
    *pFrame = pRing->slots[tail & (EMBR_HAL_CAN_RX_RING_CAPACITY - 1U)];
}

/** @brief Step 3 of task-side pop: releases the slot to the ISR. @since hal 3.0.0 */
static inline void
embrHalCanRxRingPopCommit(
    embrHalCanRxRing_t *pRing,
    uint32_t            tail
)
{
    embrHalAtomicStoreU32Rel(&pRing->tail, tail + 1U);
}

/** @brief Pops one frame from @p pRing (task side). @since hal 3.0.0 */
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
 * @since hal 3.0.0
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

/** @brief Step 2 of task-side lost-frame take: advances acknowledged count. @since hal 3.0.0 */
static inline void
embrHalCanRxRingTakeLostCommit(
    embrHalCanRxRing_t *pRing,
    uint32_t            total
)
{
    embrHalAtomicStoreU32Rel(&pRing->lostAcked, total);
}

/** @brief Atomically takes and clears the number of frames lost since last call. @since hal 3.0.0 */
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

/* ==== Portable Helpers: Cross-Core Stop Quiesce Gate ====================== */

/** @brief Initializes @p pGate to active (not stopped, not in ISR). @since hal 3.0.0 */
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
 * @since hal 3.0.0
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

/** @brief Leaves the ISR callback section started by embrHalCanIrqGateEnter(). @since hal 3.0.0 */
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
 * @since hal 3.0.0
 */
static inline bool
embrHalCanIrqGateStopBegin(
    embrHalCanIrqGate_t *pGate
)
{
    const uint32_t prev = embrHalAtomicFetchOrU32(&pGate->state, 2U);
    return (prev & 1U) != 0U;
}

/** @brief Step 2 of task-side stop: spins until the active ISR reaches Exit(). @since hal 3.0.0 */
static inline void
embrHalCanIrqGateStopWait(
    const embrHalCanIrqGate_t *pGate
)
{
    while (embrHalAtomicLoadU32Acq(&pGate->state) != 2U)
    {
    }
}

/** @brief Marks @p pGate stopped and waits for any in-flight ISR to finish. @since hal 3.0.0 */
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

/* ==== Public Inline Interface Wrappers ==================================== */

/**
 * @brief Queues @p pFrame for transmission, waiting up to @p timeoutMs for a
 *        free transmit slot. From a task only.
 * @since hal 3.0.0
 */
static inline embrHalStatus_t
embrHalCanSend(
    const embrHalCan_t      *pCan,
    const embrHalCanFrame_t *pFrame,
    uint32_t                 timeoutMs
)
{
    if (pCan == NULL || pCan->pOps == NULL || pCan->pOps->send == NULL)
    {
        return EMBR_HAL_INVALID;
    }
    const embrHalStatus_t valid = embrHalCanValidateFrame(
        pFrame, pCan->bSupportsFd, pCan->bFdEnabled
    );
    if (valid != EMBR_HAL_OK)
    {
        return valid;
    }
    if (!EMBR_HAL_LOCK_TAKE(pCan, timeoutMs))
    {
        return EMBR_HAL_BUSY;
    }
    const embrHalStatus_t status =
        pCan->pOps->send(pCan->pCtx, pFrame, timeoutMs);
    EMBR_HAL_LOCK_GIVE(pCan);
    return status;
}

/**
 * @brief Receives the next frame from the interrupt-filled RX ring, waiting up
 *        to @p timeoutMs (0 polls without waiting). From a task only.
 * @since hal 3.0.0
 */
static inline embrHalStatus_t
embrHalCanReceive(
    const embrHalCan_t *pCan,
    embrHalCanFrame_t  *pFrame,
    uint32_t            timeoutMs
)
{
    if (pCan == NULL || pCan->pOps == NULL || pCan->pOps->receive == NULL ||
        pFrame == NULL)
    {
        return EMBR_HAL_INVALID;
    }
    if (!EMBR_HAL_LOCK_TAKE(pCan, timeoutMs))
    {
        return EMBR_HAL_BUSY;
    }
    const embrHalStatus_t status =
        pCan->pOps->receive(pCan->pCtx, pFrame, timeoutMs);
    EMBR_HAL_LOCK_GIVE(pCan);
    return status;
}

/**
 * @brief Returns and clears the count of frames lost since the previous call
 *        (RX ring full or hardware FIFO overrun). From a task only.
 * @since hal 3.0.0
 */
static inline uint32_t
embrHalCanTakeLost(
    const embrHalCan_t *pCan
)
{
    if (pCan == NULL || pCan->pOps == NULL || pCan->pOps->takeLost == NULL)
    {
        return 0U;
    }
    if (!EMBR_HAL_LOCK_TAKE(pCan, EMBR_HAL_WAIT_FOREVER))
    {
        return 0U;
    }
    const uint32_t lost = pCan->pOps->takeLost(pCan->pCtx);
    EMBR_HAL_LOCK_GIVE(pCan);
    return lost;
}

/**
 * @brief Returns the controller's current error state. Safe from a task or an
 *        interrupt (never takes a lock).
 * @since hal 3.0.0
 */
static inline embrHalCanState_t
embrHalCanGetState(
    const embrHalCan_t *pCan
)
{
    if (pCan == NULL || pCan->pOps == NULL || pCan->pOps->getState == NULL)
    {
        return EMBR_HAL_CAN_STATE_BUS_OFF;
    }
    return pCan->pOps->getState(pCan->pCtx);
}

/**
 * @brief Initiates bus-off recovery so the controller can return to
 *        #EMBR_HAL_CAN_STATE_ACTIVE. From a task only.
 * @since hal 3.0.0
 */
static inline embrHalStatus_t
embrHalCanRecover(
    const embrHalCan_t *pCan
)
{
    if (pCan == NULL || pCan->pOps == NULL || pCan->pOps->recover == NULL)
    {
        return EMBR_HAL_INVALID;
    }
    if (!EMBR_HAL_LOCK_TAKE(pCan, EMBR_HAL_WAIT_FOREVER))
    {
        return EMBR_HAL_BUSY;
    }
    const embrHalStatus_t status = pCan->pOps->recover(pCan->pCtx);
    EMBR_HAL_LOCK_GIVE(pCan);
    return status;
}

/**
 * @brief Stops the controller and waits for any active interrupt on any core
 *        to finish so callbacks will not run after this returns. From a task
 *        only.
 * @since hal 3.0.0
 */
static inline void
embrHalCanStop(
    const embrHalCan_t *pCan
)
{
    if (pCan == NULL || pCan->pOps == NULL || pCan->pOps->stop == NULL)
    {
        return;
    }
    if (!EMBR_HAL_LOCK_TAKE(pCan, EMBR_HAL_WAIT_FOREVER))
    {
        return;
    }
    pCan->pOps->stop(pCan->pCtx);
    EMBR_HAL_LOCK_GIVE(pCan);
}

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_hal */
