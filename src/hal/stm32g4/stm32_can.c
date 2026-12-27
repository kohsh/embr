/**
 * @file stm32_can.c
 * @brief STM32G474 FDCAN HAL implementation (RM0440 §44).
 *
 * Uses STM32G4's fixed 0x350-byte per-instance Message RAM (RM0440 Table 399),
 * portable bit-timing arithmetic, and the lock-free RX ring / stop gate in
 * `embr/hal/can.h`.
 */

/* ==== Application Includes ================================================ */
#include "../irq/can_irq.h"
#include "../irq/chip.h"
#include "../irq/sleep_hold.h"
#include "stm32_can_table.h"
#include "stm32_pin.h"

/* ==== Library Includes ==================================================== */
#include <embr/hal/atomic.h>
#include <embr/hal/can.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* ==== Constants =========================================================== */

/* Fixed STM32G4 Message RAM byte offsets (RM0440 §44.3.3, Table 399). */
#define FDCAN_RAM_FLSSA  (0x000U) /**< 28 x 4 B standard filters. */
#define FDCAN_RAM_FLESA  (0x070U) /**< 8 x 8 B extended filters. */
#define FDCAN_RAM_RXF0   (0x0B0U) /**< 3 x 72 B RX FIFO 0 elements. */
#define FDCAN_RAM_TXB    (0x278U) /**< 3 x 72 B TX buffer elements. */
#define FDCAN_ELEM_BYTES (72U)

#define FDCAN_INIT_TIMEOUT_MS (50U)

#define FDCAN_IE_MASK                                                          \
    (FDCAN_IE_RF0NE | FDCAN_IE_RF0LE | FDCAN_IE_EWE | FDCAN_IE_EPE |           \
     FDCAN_IE_BOE)

/* ==== Internal Types ====================================================== */

typedef struct stm32Can
{
    FDCAN_GlobalTypeDef *pCan;
    uintptr_t            ramBase;
    IRQn_Type            it0Irqn;
    embrHalCanMode_t     mode;
    embrHalCanRxFn_t     rxCb;
    embrHalCanStateFn_t  stateCb;
    void                *pCbCtx;
    volatile uint32_t    state;
    embrHalCanIrqGate_t  gate;
    bool                 bHoldsClocks; /**< Its node is on the bus. */
    embrHalCanRxRing_t   rxRing;
} stm32Can_t;

_Static_assert(
    sizeof(stm32Can_t) <= EMBR_HAL_CAN_STORAGE_SIZE,
    "EMBR_HAL_CAN_STORAGE_SIZE is too small for stm32Can_t"
);
_Static_assert(
    _Alignof(stm32Can_t) <= 8U,
    "stm32Can_t alignment exceeds storage alignment"
);
_Static_assert(
    (offsetof(embrHalCanObj_t, storage) % 8U) == 0U,
    "embrHalCanObj_t.storage must be 8-byte aligned"
);

/* ==== Static Constants ==================================================== */

static const stm32FdcanInfo_t kFdcans[] = {EMBR_HAL_STM32G4_FDCANS};

/* RM0440 §44.4.4 (FDCAN_NBTP) register limits. */
static const embrHalCanTimingLimits_t kNominalLimits = {
    .brpMin   = 1U,
    .brpMax   = 512U,
    .brpStep  = 1U,
    .tseg1Min = 1U,
    .tseg1Max = 256U,
    .tseg2Min = 1U,
    .tseg2Max = 128U,
    .sjwMax   = 128U,
};

/* RM0440 §44.4.3 (FDCAN_DBTP) register limits. */
static const embrHalCanTimingLimits_t kDataLimits = {
    .brpMin   = 1U,
    .brpMax   = 32U,
    .brpStep  = 1U,
    .tseg1Min = 1U,
    .tseg1Max = 32U,
    .tseg2Min = 1U,
    .tseg2Max = 16U,
    .sjwMax   = 16U,
};

/* ==== Forward Declarations ================================================ */

static const stm32FdcanInfo_t *s_findFdcan(uint8_t unit);
static bool
s_waitBit(const volatile uint32_t *pReg, uint32_t mask, uint32_t expected);
static embrHalCanState_t s_decodePsr(uint32_t psr);
static void              s_writeFilter(
    uintptr_t                 ramBase,
    FDCAN_GlobalTypeDef      *pCan,
    const embrHalCanFilter_t *pFilter
);
static void s_readRxElement(uintptr_t elemAddr, embrHalCanFrame_t *pFrame);
static void
s_writeTxElement(uintptr_t elemAddr, const embrHalCanFrame_t *pFrame);
static embrHalStatus_t
s_canSend(void *pCtx, const embrHalCanFrame_t *pFrame, uint32_t timeoutMs);
static embrHalStatus_t
s_canReceive(void *pCtx, embrHalCanFrame_t *pFrame, uint32_t timeoutMs);
static uint32_t          s_canTakeLost(void *pCtx);
static embrHalCanState_t s_canGetState(void *pCtx);
static embrHalStatus_t   s_canRecover(void *pCtx);
static void              s_canStop(void *pCtx);
static void              s_setHold(stm32Can_t *pHw, bool bHold);

static const embrHalCanOps_t kStm32CanOps = {
    .send     = s_canSend,
    .receive  = s_canReceive,
    .takeLost = s_canTakeLost,
    .getState = s_canGetState,
    .recover  = s_canRecover,
    .stop     = s_canStop,
};

/* ==== Public Function Implementations ===================================== */

bool
embrHalCanCreate
(
    embrHalCanObj_t          *pObj,
    const embrHalCanConfig_t *pCfg
)
{
    if (pObj == NULL || pCfg == NULL)
    {
        return false;
    }

    const stm32FdcanInfo_t *pInfo = s_findFdcan(pCfg->unit);
    if (pInfo == NULL)
    {
        return false;
    }

    // Kernel clock = PCLK1 (RCC_CCIPR.FDCANSEL = 2).
    MODIFY_REG(RCC->CCIPR, RCC_CCIPR_FDCANSEL, RCC_CCIPR_FDCANSEL_1);
    const uint32_t clockHz = HAL_RCC_GetPCLK1Freq();

    embrHalCanBitTiming_t nomTiming  = {0};
    embrHalCanBitTiming_t dataTiming = {0};
    if (!embrHalCanCalcTiming(
            clockHz, pCfg->bitrate, &kNominalLimits, &nomTiming
        ))
    {
        return false;
    }
    if (pCfg->dataBitrate != 0U &&
        !embrHalCanCalcTiming(
            clockHz, pCfg->dataBitrate, &kDataLimits, &dataTiming
        ))
    {
        return false;
    }

    if (!embrHalStm32PinRoute(
            pCfg->pinTx, EMBR_HAL_GPIO_PULL_NONE, EMBR_HAL_GPIO_SPEED_VERY_HIGH
        ) ||
        !embrHalStm32PinRoute(
            pCfg->pinRx, EMBR_HAL_GPIO_PULL_UP, EMBR_HAL_GPIO_SPEED_VERY_HIGH
        ))
    {
        return false;
    }

    SET_BIT(RCC->APB1ENR1, RCC_APB1ENR1_FDCANEN);
    (void)READ_BIT(RCC->APB1ENR1, RCC_APB1ENR1_FDCANEN);

    FDCAN_GlobalTypeDef *pCan = pInfo->pInstance;

    // RM0440 §44.3.1: exit sleep, enter INIT, enable CCE.
    CLEAR_BIT(pCan->CCCR, FDCAN_CCCR_CSR);
    if (!s_waitBit(&pCan->CCCR, FDCAN_CCCR_CSA, 0U))
    {
        return false;
    }
    SET_BIT(pCan->CCCR, FDCAN_CCCR_INIT);
    if (!s_waitBit(&pCan->CCCR, FDCAN_CCCR_INIT, FDCAN_CCCR_INIT))
    {
        return false;
    }
    SET_BIT(pCan->CCCR, FDCAN_CCCR_CCE);

    FDCAN_CONFIG->CKDIV = 0U;

    uint32_t cccr = FDCAN_CCCR_INIT | FDCAN_CCCR_CCE;
    if (pCfg->dataBitrate != 0U)
    {
        cccr |= FDCAN_CCCR_FDOE | FDCAN_CCCR_BRSE;
    }
    if (pCfg->mode == EMBR_HAL_CAN_MODE_LOOPBACK)
    {
        cccr |= FDCAN_CCCR_TEST | FDCAN_CCCR_MON;
    }
    else if (pCfg->mode == EMBR_HAL_CAN_MODE_LISTEN_ONLY)
    {
        cccr |= FDCAN_CCCR_MON;
    }
    pCan->CCCR = cccr;
    if (pCfg->mode == EMBR_HAL_CAN_MODE_LOOPBACK)
    {
        pCan->TEST = FDCAN_TEST_LBCK;
    }

    pCan->NBTP =
        (((nomTiming.sjw - 1U) << FDCAN_NBTP_NSJW_Pos) & FDCAN_NBTP_NSJW_Msk) |
        (((nomTiming.brp - 1U) << FDCAN_NBTP_NBRP_Pos) & FDCAN_NBTP_NBRP_Msk) |
        (((nomTiming.tseg1 - 1U) << FDCAN_NBTP_NTSEG1_Pos) &
         FDCAN_NBTP_NTSEG1_Msk) |
        (((nomTiming.tseg2 - 1U) << FDCAN_NBTP_NTSEG2_Pos) &
         FDCAN_NBTP_NTSEG2_Msk);

    if (pCfg->dataBitrate != 0U)
    {
        pCan->DBTP = (((dataTiming.brp - 1U) << FDCAN_DBTP_DBRP_Pos) &
                      FDCAN_DBTP_DBRP_Msk) |
                     (((dataTiming.tseg1 - 1U) << FDCAN_DBTP_DTSEG1_Pos) &
                      FDCAN_DBTP_DTSEG1_Msk) |
                     (((dataTiming.tseg2 - 1U) << FDCAN_DBTP_DTSEG2_Pos) &
                      FDCAN_DBTP_DTSEG2_Msk) |
                     (((dataTiming.sjw - 1U) << FDCAN_DBTP_DSJW_Pos) &
                      FDCAN_DBTP_DSJW_Msk);
    }

    // Clear fixed Message RAM block before programming filters.
    volatile uint32_t *pRam = (volatile uint32_t *)pInfo->ramBase;
    for (uint32_t i = 0U; i < (STM32_FDCAN_RAM_STRIDE / 4U); ++i)
    {
        pRam[i] = 0U;
    }
    s_writeFilter(pInfo->ramBase, pCan, &pCfg->filter);
    pCan->TXBC = 0U; // FIFO operation.

    stm32Can_t *pHw = (stm32Can_t *)(void *)pObj->storage;
    memset(pHw, 0, sizeof(*pHw));
    pHw->pCan    = pCan;
    pHw->ramBase = pInfo->ramBase;
    pHw->it0Irqn = pInfo->it0Irqn;
    pHw->mode    = pCfg->mode;
    pHw->rxCb    = pCfg->rxCb;
    pHw->stateCb = pCfg->stateCb;
    pHw->pCbCtx  = pCfg->pCbCtx;
    embrHalAtomicStoreU32Rel(&pHw->state, (uint32_t)EMBR_HAL_CAN_STATE_ACTIVE);
    embrHalCanIrqGateInit(&pHw->gate);
    embrHalCanRxRingInit(&pHw->rxRing);

    pCan->IR  = 0xFFFFFFFFU;
    pCan->ILS = 0U;
    pCan->IE  = FDCAN_IE_MASK;
    pCan->ILE = FDCAN_ILE_EINT0;

    s_setHold(pHw, true);
    pObj->iface.pOps        = &kStm32CanOps;
    pObj->iface.pCtx        = pHw;
    pObj->iface.bSupportsFd = true;
    pObj->iface.bFdEnabled  = (pCfg->dataBitrate != 0U);
    EMBR_HAL_LOCK_BIND(pObj);

    HAL_NVIC_SetPriority(pInfo->it0Irqn, pCfg->irqPrio, 0U);
    HAL_NVIC_EnableIRQ(pInfo->it0Irqn);

    CLEAR_BIT(pCan->CCCR, FDCAN_CCCR_INIT);
    return s_waitBit(&pCan->CCCR, FDCAN_CCCR_INIT, 0U);
}

void
embrHalCanIrqHandler
(
    embrHalCanObj_t *pObj
)
{
    if (pObj == NULL || pObj->iface.pCtx == NULL)
    {
        return;
    }
    stm32Can_t *pHw = (stm32Can_t *)pObj->iface.pCtx;
    if (pHw->pCan == NULL)
    {
        return;
    }
    if (!embrHalCanIrqGateEnter(&pHw->gate))
    {
        pHw->pCan->IR = pHw->pCan->IR;
        return;
    }

    FDCAN_GlobalTypeDef *pCan = pHw->pCan;
    const uint32_t       ir   = pCan->IR;
    pCan->IR                  = ir;

    while ((pCan->RXF0S & FDCAN_RXF0S_F0FL) != 0U)
    {
        const uint32_t getIdx =
            (pCan->RXF0S & FDCAN_RXF0S_F0GI) >> FDCAN_RXF0S_F0GI_Pos;
        embrHalCanFrame_t frame = {0};
        s_readRxElement(
            pHw->ramBase + FDCAN_RAM_RXF0 + (getIdx * FDCAN_ELEM_BYTES), &frame
        );
        pCan->RXF0A = getIdx;
        if (embrHalCanRxRingPushIsr(&pHw->rxRing, &frame) && pHw->rxCb != NULL)
        {
            pHw->rxCb(pHw->pCbCtx);
        }
    }

    if ((ir & FDCAN_IR_RF0L) != 0U)
    {
        embrHalCanRxRingNoteLostIsr(&pHw->rxRing);
    }

    if ((ir & (FDCAN_IR_EW | FDCAN_IR_EP | FDCAN_IR_BO)) != 0U)
    {
        const embrHalCanState_t next = s_decodePsr(pCan->PSR);
        const uint32_t          prev = embrHalAtomicLoadU32Acq(&pHw->state);
        if ((uint32_t)next != prev)
        {
            embrHalAtomicStoreU32Rel(&pHw->state, (uint32_t)next);
            if (pHw->stateCb != NULL)
            {
                pHw->stateCb(pHw->pCbCtx, next);
            }
        }
    }

    embrHalCanIrqGateExit(&pHw->gate);
}

/* ==== Static Function Implementations ===================================== */

static const stm32FdcanInfo_t *
s_findFdcan
(
    uint8_t unit
)
{
    for (size_t i = 0U; i < (sizeof kFdcans / sizeof kFdcans[0]); ++i)
    {
        if (kFdcans[i].unit == unit)
        {
            return &kFdcans[i];
        }
    }
    return NULL;
}

static bool
s_waitBit
(
    const volatile uint32_t *pReg,
    uint32_t                 mask,
    uint32_t                 expected
)
{
    const uint32_t startMs = HAL_GetTick();
    while ((*pReg & mask) != expected)
    {
        if ((HAL_GetTick() - startMs) >= FDCAN_INIT_TIMEOUT_MS)
        {
            return false;
        }
    }
    return true;
}

static embrHalCanState_t
s_decodePsr
(
    uint32_t psr
)
{
    if ((psr & FDCAN_PSR_BO) != 0U)
    {
        return EMBR_HAL_CAN_STATE_BUS_OFF;
    }
    if ((psr & FDCAN_PSR_EP) != 0U)
    {
        return EMBR_HAL_CAN_STATE_PASSIVE;
    }
    if ((psr & FDCAN_PSR_EW) != 0U)
    {
        return EMBR_HAL_CAN_STATE_WARNING;
    }
    return EMBR_HAL_CAN_STATE_ACTIVE;
}

static void
s_writeFilter
(
    uintptr_t                 ramBase,
    FDCAN_GlobalTypeDef      *pCan,
    const embrHalCanFilter_t *pFilter
)
{
    // Reject all non-matching std/ext frames (ANFS=2, ANFE=2).
    uint32_t rxgfc =
        (2U << FDCAN_RXGFC_ANFS_Pos) | (2U << FDCAN_RXGFC_ANFE_Pos);

    if (!pFilter->bExtended)
    {
        rxgfc |= (1U << FDCAN_RXGFC_LSS_Pos);
        volatile uint32_t *pFlssa =
            (volatile uint32_t *)(ramBase + FDCAN_RAM_FLSSA);
        // SFT=2 (classic mask), SFEC=1 (store in RX FIFO 0).
        pFlssa[0] = (2U << 30U) | (1U << 27U) |
                    ((pFilter->id & EMBR_HAL_CAN_STD_ID_MAX) << 16U) |
                    (pFilter->mask & EMBR_HAL_CAN_STD_ID_MAX);
    }
    else
    {
        rxgfc |= (1U << FDCAN_RXGFC_LSE_Pos);
        volatile uint32_t *pFlesa =
            (volatile uint32_t *)(ramBase + FDCAN_RAM_FLESA);
        // EFEC=1 (store in RX FIFO 0), EFT=2 (classic mask).
        pFlesa[0] = (1U << 29U) | (pFilter->id & EMBR_HAL_CAN_EXT_ID_MAX);
        pFlesa[1] = (2U << 30U) | (pFilter->mask & EMBR_HAL_CAN_EXT_ID_MAX);
    }
    pCan->RXGFC = rxgfc;
}

static void
s_readRxElement
(
    uintptr_t          elemAddr,
    embrHalCanFrame_t *pFrame
)
{
    const volatile uint32_t *pWords = (const volatile uint32_t *)elemAddr;
    const uint32_t           r0     = pWords[0];
    const uint32_t           r1     = pWords[1];

    pFrame->bExtended = ((r0 & (1U << 30U)) != 0U);
    pFrame->bRemote   = ((r0 & (1U << 29U)) != 0U);
    pFrame->id  = pFrame->bExtended ? (r0 & EMBR_HAL_CAN_EXT_ID_MAX)
                                    : ((r0 >> 18U) & EMBR_HAL_CAN_STD_ID_MAX);
    pFrame->bFd = ((r1 & (1U << 21U)) != 0U);
    pFrame->bBitRateSwitch = ((r1 & (1U << 20U)) != 0U);
    const uint8_t dlc      = (uint8_t)((r1 >> 16U) & 0x0FU);
    pFrame->len            = embrHalCanDlcToLen(dlc, pFrame->bFd);

    if (!pFrame->bRemote)
    {
        const uint32_t nWords = ((uint32_t)pFrame->len + 3U) / 4U;
        for (uint32_t w = 0U; w < nWords; ++w)
        {
            const uint32_t word = pWords[2U + w];
            for (uint32_t b = 0U; b < 4U; ++b)
            {
                const uint32_t idx = (w * 4U) + b;
                if (idx < pFrame->len)
                {
                    pFrame->data[idx] = (uint8_t)((word >> (b * 8U)) & 0xFFU);
                }
            }
        }
    }
}

static void
s_writeTxElement
(
    uintptr_t                elemAddr,
    const embrHalCanFrame_t *pFrame
)
{
    volatile uint32_t *pWords = (volatile uint32_t *)elemAddr;
    uint8_t            dlc    = 0U;
    (void)embrHalCanLenToDlc(pFrame->len, pFrame->bFd, &dlc);

    uint32_t t0 = pFrame->bExtended
                      ? ((1U << 30U) | (pFrame->id & EMBR_HAL_CAN_EXT_ID_MAX))
                      : ((pFrame->id & EMBR_HAL_CAN_STD_ID_MAX) << 18U);
    if (pFrame->bRemote)
    {
        t0 |= (1U << 29U);
    }
    uint32_t t1 = ((uint32_t)dlc << 16U);
    if (pFrame->bFd)
    {
        t1 |= (1U << 21U);
    }
    if (pFrame->bBitRateSwitch)
    {
        t1 |= (1U << 20U);
    }
    pWords[0] = t0;
    pWords[1] = t1;

    if (!pFrame->bRemote)
    {
        const uint32_t nWords = ((uint32_t)pFrame->len + 3U) / 4U;
        for (uint32_t w = 0U; w < nWords; ++w)
        {
            uint32_t word = 0U;
            for (uint32_t b = 0U; b < 4U; ++b)
            {
                const uint32_t idx = (w * 4U) + b;
                if (idx < pFrame->len)
                {
                    word |= ((uint32_t)pFrame->data[idx] << (b * 8U));
                }
            }
            pWords[2U + w] = word;
        }
    }
}

static embrHalStatus_t
s_canSend
(
    void                    *pCtx,
    const embrHalCanFrame_t *pFrame,
    uint32_t                 timeoutMs
)
{
    stm32Can_t *pHw = (stm32Can_t *)pCtx;
    if (pHw == NULL || pHw->pCan == NULL)
    {
        return EMBR_HAL_INVALID;
    }
    if (pHw->mode == EMBR_HAL_CAN_MODE_LISTEN_ONLY)
    {
        return EMBR_HAL_INVALID;
    }

    FDCAN_GlobalTypeDef *pCan    = pHw->pCan;
    const uint32_t       startMs = HAL_GetTick();
    while ((pCan->TXFQS & FDCAN_TXFQS_TFQF) != 0U)
    {
        if ((pCan->PSR & FDCAN_PSR_BO) != 0U)
        {
            return EMBR_HAL_ERROR;
        }
        if (timeoutMs != EMBR_HAL_WAIT_FOREVER &&
            (HAL_GetTick() - startMs) >= timeoutMs)
        {
            return EMBR_HAL_TIMEOUT;
        }
    }
    if ((pCan->PSR & FDCAN_PSR_BO) != 0U)
    {
        return EMBR_HAL_ERROR;
    }

    const uint32_t putIdx =
        (pCan->TXFQS & FDCAN_TXFQS_TFQPI) >> FDCAN_TXFQS_TFQPI_Pos;
    s_writeTxElement(
        pHw->ramBase + FDCAN_RAM_TXB + (putIdx * FDCAN_ELEM_BYTES), pFrame
    );
    pCan->TXBAR = (1U << putIdx);
    return EMBR_HAL_OK;
}

static embrHalStatus_t
s_canReceive
(
    void              *pCtx,
    embrHalCanFrame_t *pFrame,
    uint32_t           timeoutMs
)
{
    stm32Can_t *pHw = (stm32Can_t *)pCtx;
    if (pHw == NULL)
    {
        return EMBR_HAL_INVALID;
    }
    const uint32_t startMs = HAL_GetTick();
    while (!embrHalCanRxRingPop(&pHw->rxRing, pFrame))
    {
        if (timeoutMs == 0U || (timeoutMs != EMBR_HAL_WAIT_FOREVER &&
                                (HAL_GetTick() - startMs) >= timeoutMs))
        {
            return EMBR_HAL_TIMEOUT;
        }
    }
    return EMBR_HAL_OK;
}

static uint32_t
s_canTakeLost
(
    void *pCtx
)
{
    stm32Can_t *pHw = (stm32Can_t *)pCtx;
    return (pHw != NULL) ? embrHalCanRxRingTakeLost(&pHw->rxRing) : 0U;
}

static embrHalCanState_t
s_canGetState
(
    void *pCtx
)
{
    const stm32Can_t *pHw = (const stm32Can_t *)pCtx;
    if (pHw == NULL)
    {
        return EMBR_HAL_CAN_STATE_BUS_OFF;
    }
    return (embrHalCanState_t)embrHalAtomicLoadU32Acq(&pHw->state);
}

static embrHalStatus_t
s_canRecover
(
    void *pCtx
)
{
    stm32Can_t *pHw = (stm32Can_t *)pCtx;
    if (pHw == NULL || pHw->pCan == NULL)
    {
        return EMBR_HAL_INVALID;
    }
    // RM0440 §44.3.1: clearing CCCR.INIT after bus-off starts the 128 x 11 bit recovery.
    CLEAR_BIT(pHw->pCan->CCCR, FDCAN_CCCR_INIT);
    return s_waitBit(&pHw->pCan->CCCR, FDCAN_CCCR_INIT, 0U) ? EMBR_HAL_OK
                                                            : EMBR_HAL_TIMEOUT;
}

static void
s_canStop
(
    void *pCtx
)
{
    stm32Can_t *pHw = (stm32Can_t *)pCtx;
    if (pHw == NULL || pHw->pCan == NULL)
    {
        return;
    }
    HAL_NVIC_DisableIRQ(pHw->it0Irqn);
    pHw->pCan->ILE = 0U;
    pHw->pCan->IE  = 0U;
    SET_BIT(pHw->pCan->CCCR, FDCAN_CCCR_INIT);
    embrHalCanIrqGateStop(&pHw->gate);
    s_setHold(pHw, false);
}

static void
s_setHold
(
    stm32Can_t *pHw,
    bool        bHold
)
{
    const uint32_t state = embrHalChipLock();
    embrHalSleepSetHold(&pHw->bHoldsClocks, bHold);
    embrHalChipUnlock(state);
}
