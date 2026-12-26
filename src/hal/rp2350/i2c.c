/**
 * @file i2c.c
 * @brief RP2350 I2C controller HAL implementation (DW_apb_i2c, RP2350
 *        Datasheet §12.2, opaque handle).
 */

/* ==== Application Includes ================================================ */
#include "pin_route.h"

#include <embr/hal/i2c.h>
#include <embr/hal/i2c_fsm.h>

/* ==== System Includes ===================================================== */
#include <hardware/gpio.h>
#include <hardware/i2c.h>
#include <hardware/irq.h>
#include <hardware/regs/i2c.h>
#include <hardware/sync.h>
#include <hardware/timer.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Constants =========================================================== */

#define RP2350_I2C_RECOVER_PULSES (9U)
#define RP2350_I2C_FIFO_DEPTH     (16U)
#define RP2350_I2C_IRQ_BASE_MASK                                               \
    (I2C_IC_INTR_MASK_M_RX_FULL_BITS | I2C_IC_INTR_MASK_M_TX_ABRT_BITS |       \
     I2C_IC_INTR_MASK_M_STOP_DET_BITS)

/* ==== Internal Types ====================================================== */

typedef struct rp2350I2c
{
    i2c_inst_t     *pI2c;
    uint32_t        irqNum;
    embrHalI2cFsm_t fsm;
    uint16_t        rxCmdPos;
    bool            bProbe;
} rp2350I2c_t;

_Static_assert(
    sizeof(rp2350I2c_t) <= EMBR_HAL_I2C_STORAGE_SIZE,
    "EMBR_HAL_I2C_STORAGE_SIZE is too small"
);
_Static_assert(
    _Alignof(rp2350I2c_t) <= 8U,
    "rp2350I2c_t alignment exceeds storage alignment"
);
_Static_assert(
    (offsetof(embrHalI2cObj_t, storage) % 8U) == 0U,
    "embrHalI2cObj_t.storage must be 8-byte aligned"
);

/* ==== Private Variables =================================================== */

static embrHalI2cObj_t *s_i2cOwners[2] = {NULL, NULL};

/* ==== Forward Declarations ================================================ */

static i2c_inst_t     *s_mapI2c(uint8_t unit, uint32_t *pIdx, uint32_t *pIrq);
static void            s_i2c0Irq(void);
static void            s_i2c1Irq(void);
static uint32_t        s_lock(rp2350I2c_t *pHw);
static void            s_unlock(rp2350I2c_t *pHw, uint32_t saved);
static void            s_recoverBus(uint32_t scl, uint32_t sda, bool bPullUps);
static void            s_setTarget(i2c_hw_t *pRegs, uint8_t address7);
static void            s_abortAndFlush(i2c_hw_t *pRegs);
static embrHalStatus_t s_mapAbort(uint32_t src);
static void            s_feedAsyncLocked(rp2350I2c_t *pHw);
static void            s_drainRxLocked(rp2350I2c_t *pHw);
static bool            s_timedOut(uint64_t startUs, uint32_t timeoutMs);
static embrHalStatus_t s_i2cTransfer(
    void          *pCtx,
    uint8_t        address7,
    const uint8_t *pTx,
    uint16_t       txLen,
    uint8_t       *pRx,
    uint16_t       rxLen,
    uint32_t       timeoutMs
);
static embrHalStatus_t s_i2cStart(
    void          *pCtx,
    uint8_t        address7,
    const uint8_t *pTx,
    uint16_t       txLen,
    uint8_t       *pRx,
    uint16_t       rxLen
);
static void s_i2cCancel(void *pCtx);

/* ==== Static Constants ==================================================== */

static const embrHalI2cOps_t rp2350I2cOps = {
    .transfer = s_i2cTransfer,
    .start    = s_i2cStart,
    .cancel   = s_i2cCancel,
};

/* ==== Public Function Implementations ===================================== */

bool
embrHalI2cCreate
(
    embrHalI2cObj_t          *pObj,
    const embrHalI2cConfig_t *pCfg
)
{
    if (pObj == NULL || pCfg == NULL || pCfg->maxHz == 0U ||
        pCfg->maxHz > EMBR_HAL_I2C_FAST_PLUS_MAX_HZ)
    {
        return false;
    }

    uint32_t    idx    = 0U;
    uint32_t    irqNum = 0U;
    i2c_inst_t *pI2c   = s_mapI2c(pCfg->unit, &idx, &irqNum);
    if (pI2c == NULL || !embrHalRp2350PinIsValid(pCfg->pinScl) ||
        !embrHalRp2350PinIsValid(pCfg->pinSda))
    {
        return false;
    }

    const uint32_t sclPin = embrHalPinNumber(pCfg->pinScl);
    const uint32_t sdaPin = embrHalPinNumber(pCfg->pinSda);
    s_recoverBus(sclPin, sdaPin, pCfg->bPullUps);

    // Configure rate via Pico SDK and guarantee actual SCL <= maxHz.
    uint32_t reqHz  = pCfg->maxHz;
    uint32_t realHz = i2c_init(pI2c, reqHz);
    while (realHz > pCfg->maxHz && reqHz > 1000U)
    {
        const uint32_t diff = realHz - pCfg->maxHz;
        reqHz               = (diff < reqHz) ? (reqHz - diff) : (reqHz / 2U);
        if (reqHz < 1000U)
        {
            reqHz = 1000U;
        }
        realHz = i2c_set_baudrate(pI2c, reqHz);
    }

    i2c_hw_t *pRegs  = i2c_get_hw(pI2c);
    pRegs->intr_mask = 0U;
    pRegs->rx_tl     = 0U; // Trigger RX_FULL on every received byte.
    pRegs->tx_tl     = 4U;
    (void)pRegs->clr_intr;

    const embrHalGpioPull_t pull =
        pCfg->bPullUps ? EMBR_HAL_GPIO_PULL_UP : EMBR_HAL_GPIO_PULL_NONE;
    if (!embrHalRp2350PinRoute(pCfg->pinScl, GPIO_FUNC_I2C, pull) ||
        !embrHalRp2350PinRoute(pCfg->pinSda, GPIO_FUNC_I2C, pull))
    {
        return false;
    }

    rp2350I2c_t *pHw = (rp2350I2c_t *)(void *)pObj->storage;
    memset(pHw, 0, sizeof(*pHw));
    pHw->pI2c   = pI2c;
    pHw->irqNum = irqNum;
    embrHalI2cFsmInit(&pHw->fsm, pCfg->doneCb, pCfg->pDoneCtx);

    pObj->iface.pOps = &rp2350I2cOps;
    pObj->iface.pCtx = pHw;
    EMBR_HAL_LOCK_BIND(pObj);

    s_i2cOwners[idx] = pObj;
    irq_set_exclusive_handler(irqNum, (idx == 0U) ? s_i2c0Irq : s_i2c1Irq);
    irq_set_priority(irqNum, (uint8_t)((pCfg->irqPrio & 0x0FU) << 4U));
    irq_set_enabled(irqNum, true);
    return true;
}

void
embrHalI2cIrqHandler
(
    embrHalI2cObj_t *pObj
)
{
    if (pObj == NULL || pObj->iface.pCtx == NULL)
    {
        return;
    }
    rp2350I2c_t *pHw = (rp2350I2c_t *)pObj->iface.pCtx;
    if (pHw->pI2c == NULL)
    {
        return;
    }

    i2c_hw_t              *pRegs   = i2c_get_hw(pHw->pI2c);
    embrHalI2cCompletion_t done    = {0};
    bool                   bInvoke = false;

    const uint32_t saved = s_lock(pHw);
    if (pHw->fsm.mode != EMBR_HAL_I2C_MODE_ACTIVE)
    {
        pRegs->intr_mask = 0U;
        (void)pRegs->clr_intr;
    }
    else
    {
        const uint32_t raw = pRegs->raw_intr_stat;
        s_drainRxLocked(pHw);

        if ((raw & I2C_IC_RAW_INTR_STAT_TX_ABRT_BITS) != 0U)
        {
            const embrHalStatus_t st = s_mapAbort(pRegs->tx_abrt_source);
            (void)pRegs->clr_tx_abrt;
            (void)pRegs->clr_stop_det;
            pRegs->intr_mask = 0U;
            bInvoke = embrHalI2cFsmIsrFinishLocked(&pHw->fsm, st, &done);
        }
        else if ((raw & I2C_IC_RAW_INTR_STAT_STOP_DET_BITS) != 0U)
        {
            s_drainRxLocked(pHw);
            (void)pRegs->clr_stop_det;
            pRegs->intr_mask = 0U;
            bInvoke =
                embrHalI2cFsmIsrFinishLocked(&pHw->fsm, EMBR_HAL_OK, &done);
        }
        else
        {
            s_feedAsyncLocked(pHw);
        }
    }
    s_unlock(pHw, saved);

    if (bInvoke && done.cb != NULL)
    {
        done.cb(done.pCtx, done.status);
        const uint32_t afterSaved = s_lock(pHw);
        embrHalI2cFsmIsrAfterCbLocked(&pHw->fsm);
        s_unlock(pHw, afterSaved);
    }
}

/* ==== Static Function Implementations ===================================== */

static i2c_inst_t *
s_mapI2c
(
    uint8_t   unit,
    uint32_t *pIdx,
    uint32_t *pIrq
)
{
    switch (unit)
    {
        case 0U:
            *pIdx = 0U;
            *pIrq = I2C0_IRQ;
            return i2c0;
        case 1U:
            *pIdx = 1U;
            *pIrq = I2C1_IRQ;
            return i2c1;
        default: return NULL;
    }
}

static void
s_i2c0Irq
(
    void
)
{
    embrHalI2cIrqHandler(s_i2cOwners[0]);
}

static void
s_i2c1Irq
(
    void
)
{
    embrHalI2cIrqHandler(s_i2cOwners[1]);
}

static uint32_t
s_lock
(
    rp2350I2c_t *pHw
)
{
    const uint32_t saved = save_and_disable_interrupts();
    embrHalI2cFsmLock(&pHw->fsm);
    return saved;
}

static void
s_unlock
(
    rp2350I2c_t *pHw,
    uint32_t     saved
)
{
    embrHalI2cFsmUnlock(&pHw->fsm);
    restore_interrupts(saved);
}

static void
s_recoverBus
(
    uint32_t scl,
    uint32_t sda,
    bool     bPullUps
)
{
    gpio_init(scl);
    gpio_init(sda);
    if (bPullUps)
    {
        gpio_pull_up(scl);
        gpio_pull_up(sda);
    }
    else
    {
        gpio_disable_pulls(scl);
        gpio_disable_pulls(sda);
    }
    // Open-drain release: input mode lets the pull-up pull the line high.
    gpio_set_dir(scl, GPIO_IN);
    gpio_set_dir(sda, GPIO_IN);
    busy_wait_us(5U);

    if (!gpio_get(sda))
    {
        for (uint32_t i = 0U; i < RP2350_I2C_RECOVER_PULSES; ++i)
        {
            gpio_put(scl, false);
            gpio_set_dir(scl, GPIO_OUT);
            busy_wait_us(5U);
            gpio_set_dir(scl, GPIO_IN);
            busy_wait_us(5U);
            if (gpio_get(sda))
            {
                break;
            }
        }
        // STOP condition: SDA low while SCL low, release SCL, then release SDA.
        gpio_put(scl, false);
        gpio_set_dir(scl, GPIO_OUT);
        busy_wait_us(5U);
        gpio_put(sda, false);
        gpio_set_dir(sda, GPIO_OUT);
        busy_wait_us(5U);
        gpio_set_dir(scl, GPIO_IN);
        busy_wait_us(5U);
        gpio_set_dir(sda, GPIO_IN);
        busy_wait_us(5U);
    }
}

static void
s_setTarget
(
    i2c_hw_t *pRegs,
    uint8_t   address7
)
{
    // DW_apb_i2c requires IC_ENABLE = 0 while changing IC_TAR.
    pRegs->enable = 0U;
    pRegs->tar    = (uint32_t)address7;
    pRegs->enable = I2C_IC_ENABLE_ENABLE_BITS;
}

static void
s_abortAndFlush
(
    i2c_hw_t *pRegs
)
{
    pRegs->intr_mask = 0U;
    if ((pRegs->enable & I2C_IC_ENABLE_ENABLE_BITS) != 0U)
    {
        pRegs->enable = I2C_IC_ENABLE_ENABLE_BITS | I2C_IC_ENABLE_ABORT_BITS;
        for (uint32_t tries = 0U; tries < 10000U; ++tries)
        {
            if ((pRegs->enable & I2C_IC_ENABLE_ABORT_BITS) == 0U)
            {
                break;
            }
        }
    }
    pRegs->enable = 0U;
    while ((pRegs->status & I2C_IC_STATUS_RFNE_BITS) != 0U)
    {
        (void)pRegs->data_cmd;
    }
    (void)pRegs->clr_intr;
    pRegs->enable = I2C_IC_ENABLE_ENABLE_BITS;
}

static embrHalStatus_t
s_mapAbort
(
    uint32_t src
)
{
    if ((src & I2C_IC_TX_ABRT_SOURCE_ARB_LOST_BITS) != 0U)
    {
        return EMBR_HAL_ERROR;
    }
    if ((src & (I2C_IC_TX_ABRT_SOURCE_ABRT_7B_ADDR_NOACK_BITS |
                I2C_IC_TX_ABRT_SOURCE_ABRT_TXDATA_NOACK_BITS)) != 0U)
    {
        return EMBR_HAL_NACK;
    }
    return EMBR_HAL_ERROR;
}

static void
s_drainRxLocked
(
    rp2350I2c_t *pHw
)
{
    i2c_hw_t        *pRegs = i2c_get_hw(pHw->pI2c);
    embrHalI2cFsm_t *pFsm  = &pHw->fsm;

    while ((pRegs->status & I2C_IC_STATUS_RFNE_BITS) != 0U)
    {
        const uint8_t byte = (uint8_t)(pRegs->data_cmd & 0xFFU);
        if (!pHw->bProbe && pFsm->rxPos < pFsm->rxLen)
        {
            pFsm->pRx[pFsm->rxPos++] = byte;
        }
    }
}

static void
s_feedAsyncLocked
(
    rp2350I2c_t *pHw
)
{
    i2c_hw_t        *pRegs = i2c_get_hw(pHw->pI2c);
    embrHalI2cFsm_t *pFsm  = &pHw->fsm;

    if (pHw->bProbe)
    {
        if (pHw->rxCmdPos == 0U &&
            (pRegs->status & I2C_IC_STATUS_TFNF_BITS) != 0U)
        {
            // DW_apb_i2c requires >= 1 byte per transaction; 1-byte read probes.
            pRegs->data_cmd =
                I2C_IC_DATA_CMD_CMD_BITS | I2C_IC_DATA_CMD_STOP_BITS;
            pHw->rxCmdPos = 1U;
        }
        pRegs->intr_mask = RP2350_I2C_IRQ_BASE_MASK;
        return;
    }

    while (pFsm->txPos < pFsm->txLen &&
           (pRegs->status & I2C_IC_STATUS_TFNF_BITS) != 0U)
    {
        uint32_t cmd = pFsm->pTx[pFsm->txPos];
        if ((pFsm->txPos + 1U) == pFsm->txLen && pFsm->rxLen == 0U)
        {
            cmd |= I2C_IC_DATA_CMD_STOP_BITS;
        }
        pRegs->data_cmd = cmd;
        pFsm->txPos++;
    }

    if (pFsm->txPos == pFsm->txLen)
    {
        while (pHw->rxCmdPos < pFsm->rxLen &&
               (pRegs->status & I2C_IC_STATUS_TFNF_BITS) != 0U &&
               (uint32_t)(pHw->rxCmdPos - pFsm->rxPos) <
                   (RP2350_I2C_FIFO_DEPTH - 1U))
        {
            uint32_t cmd = I2C_IC_DATA_CMD_CMD_BITS;
            if (pHw->rxCmdPos == 0U && pFsm->txLen > 0U)
            {
                cmd |= I2C_IC_DATA_CMD_RESTART_BITS;
            }
            if ((pHw->rxCmdPos + 1U) == pFsm->rxLen)
            {
                cmd |= I2C_IC_DATA_CMD_STOP_BITS;
            }
            pRegs->data_cmd = cmd;
            pHw->rxCmdPos++;
        }
    }

    const bool bMoreToPush =
        (pFsm->txPos < pFsm->txLen) || (pHw->rxCmdPos < pFsm->rxLen);
    pRegs->intr_mask = RP2350_I2C_IRQ_BASE_MASK |
                       (bMoreToPush ? I2C_IC_INTR_MASK_M_TX_EMPTY_BITS : 0U);
}

static bool
s_timedOut
(
    uint64_t startUs,
    uint32_t timeoutMs
)
{
    return timeoutMs != EMBR_HAL_WAIT_FOREVER &&
           (time_us_64() - startUs) >= ((uint64_t)timeoutMs * 1000ULL);
}

static embrHalStatus_t
s_i2cTransfer
(
    void          *pCtx,
    uint8_t        address7,
    const uint8_t *pTx,
    uint16_t       txLen,
    uint8_t       *pRx,
    uint16_t       rxLen,
    uint32_t       timeoutMs
)
{
    rp2350I2c_t *pHw = (rp2350I2c_t *)pCtx;
    if (pHw == NULL || pHw->pI2c == NULL)
    {
        return EMBR_HAL_INVALID;
    }

    uint32_t        saved  = s_lock(pHw);
    embrHalStatus_t status = embrHalI2cFsmBeginBlockingLocked(&pHw->fsm);
    s_unlock(pHw, saved);
    if (status != EMBR_HAL_OK)
    {
        return status;
    }

    i2c_hw_t      *pRegs   = i2c_get_hw(pHw->pI2c);
    const uint64_t startUs = time_us_64();
    const bool     bProbe  = (txLen == 0U && rxLen == 0U);

    pRegs->intr_mask = 0U;
    s_setTarget(pRegs, address7);
    (void)pRegs->clr_intr;

    uint16_t txPos    = 0U;
    uint16_t rxCmdPos = 0U;
    uint16_t rxPos    = 0U;
    bool     bSentPrb = false;

    for (;;)
    {
        const uint32_t raw = pRegs->raw_intr_stat;
        while ((pRegs->status & I2C_IC_STATUS_RFNE_BITS) != 0U)
        {
            const uint8_t byte = (uint8_t)(pRegs->data_cmd & 0xFFU);
            if (!bProbe && rxPos < rxLen)
            {
                pRx[rxPos++] = byte;
            }
        }
        if ((raw & I2C_IC_RAW_INTR_STAT_TX_ABRT_BITS) != 0U)
        {
            status = s_mapAbort(pRegs->tx_abrt_source);
            (void)pRegs->clr_tx_abrt;
            (void)pRegs->clr_stop_det;
            break;
        }
        if (bProbe)
        {
            if (!bSentPrb && (pRegs->status & I2C_IC_STATUS_TFNF_BITS) != 0U)
            {
                pRegs->data_cmd =
                    I2C_IC_DATA_CMD_CMD_BITS | I2C_IC_DATA_CMD_STOP_BITS;
                bSentPrb = true;
            }
        }
        else
        {
            while (txPos < txLen &&
                   (pRegs->status & I2C_IC_STATUS_TFNF_BITS) != 0U)
            {
                uint32_t cmd = pTx[txPos];
                if ((txPos + 1U) == txLen && rxLen == 0U)
                {
                    cmd |= I2C_IC_DATA_CMD_STOP_BITS;
                }
                pRegs->data_cmd = cmd;
                txPos++;
            }
            if (txPos == txLen)
            {
                while (rxCmdPos < rxLen &&
                       (pRegs->status & I2C_IC_STATUS_TFNF_BITS) != 0U &&
                       (uint32_t)(rxCmdPos - rxPos) <
                           (RP2350_I2C_FIFO_DEPTH - 1U))
                {
                    uint32_t cmd = I2C_IC_DATA_CMD_CMD_BITS;
                    if (rxCmdPos == 0U && txLen > 0U)
                    {
                        cmd |= I2C_IC_DATA_CMD_RESTART_BITS;
                    }
                    if ((rxCmdPos + 1U) == rxLen)
                    {
                        cmd |= I2C_IC_DATA_CMD_STOP_BITS;
                    }
                    pRegs->data_cmd = cmd;
                    rxCmdPos++;
                }
            }
        }

        const uint32_t endRaw = pRegs->raw_intr_stat;
        if ((endRaw & I2C_IC_RAW_INTR_STAT_TX_ABRT_BITS) != 0U)
        {
            status = s_mapAbort(pRegs->tx_abrt_source);
            (void)pRegs->clr_tx_abrt;
            (void)pRegs->clr_stop_det;
            break;
        }
        if ((endRaw & I2C_IC_RAW_INTR_STAT_STOP_DET_BITS) != 0U)
        {
            while ((pRegs->status & I2C_IC_STATUS_RFNE_BITS) != 0U)
            {
                const uint8_t byte = (uint8_t)(pRegs->data_cmd & 0xFFU);
                if (!bProbe && rxPos < rxLen)
                {
                    pRx[rxPos++] = byte;
                }
            }
            (void)pRegs->clr_stop_det;
            status = EMBR_HAL_OK;
            break;
        }
        if (s_timedOut(startUs, timeoutMs))
        {
            s_abortAndFlush(pRegs);
            status = EMBR_HAL_TIMEOUT;
            break;
        }
    }

    saved = s_lock(pHw);
    embrHalI2cFsmEndBlockingLocked(&pHw->fsm);
    s_unlock(pHw, saved);
    return status;
}

static embrHalStatus_t
s_i2cStart
(
    void          *pCtx,
    uint8_t        address7,
    const uint8_t *pTx,
    uint16_t       txLen,
    uint8_t       *pRx,
    uint16_t       rxLen
)
{
    rp2350I2c_t *pHw = (rp2350I2c_t *)pCtx;
    if (pHw == NULL || pHw->pI2c == NULL)
    {
        return EMBR_HAL_INVALID;
    }

    const uint32_t        saved  = s_lock(pHw);
    const embrHalStatus_t status = embrHalI2cFsmBeginAsyncLocked(
        &pHw->fsm, address7, pTx, txLen, pRx, rxLen
    );
    if (status == EMBR_HAL_OK)
    {
        i2c_hw_t *pRegs  = i2c_get_hw(pHw->pI2c);
        pHw->rxCmdPos    = 0U;
        pHw->bProbe      = (txLen == 0U && rxLen == 0U);
        pRegs->intr_mask = 0U;
        s_setTarget(pRegs, address7);
        (void)pRegs->clr_intr;
        s_feedAsyncLocked(pHw);
    }
    s_unlock(pHw, saved);
    return status;
}

static void
s_i2cCancel
(
    void *pCtx
)
{
    rp2350I2c_t *pHw = (rp2350I2c_t *)pCtx;
    if (pHw == NULL || pHw->pI2c == NULL)
    {
        return;
    }

    uint32_t saved = s_lock(pHw);
    embrHalI2cFsmBeginCancelLocked(&pHw->fsm);
    s_abortAndFlush(i2c_get_hw(pHw->pI2c));
    while (embrHalI2cFsmIsCallbackActiveLocked(&pHw->fsm))
    {
        s_unlock(pHw, saved);
        saved = s_lock(pHw);
    }
    embrHalI2cFsmEndCancelLocked(&pHw->fsm);
    s_unlock(pHw, saved);
}
