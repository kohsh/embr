/**
 * @file stm32_i2c.c
 * @brief STM32F4 I2C controller HAL implementation (RM0383 §18, opaque handle,
 *        zero globals).
 */

/* ==== Application Includes ================================================ */
#include "stm32_i2c_pins.h"
#include "stm32_i2c_table.h"

#include <embr/hal/i2c.h>
#include <embr/hal/i2c_fsm.h>
#include <embr/hal/i2c_timing.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Constants =========================================================== */

#define STM32F4_I2C_IRQ_MASK                                                   \
    (I2C_CR2_ITEVTEN | I2C_CR2_ITBUFEN | I2C_CR2_ITERREN)

/* ==== Internal Types ====================================================== */

typedef struct stm32F4I2c
{
    I2C_TypeDef              *pRegs;
    embrHalI2cStm32F4Timing_t timing;
    embrHalI2cFsm_t           fsm;
} stm32F4I2c_t;

_Static_assert(
    sizeof(stm32F4I2c_t) <= EMBR_HAL_I2C_STORAGE_SIZE,
    "EMBR_HAL_I2C_STORAGE_SIZE is too small"
);
_Static_assert(
    _Alignof(stm32F4I2c_t) <= 8U,
    "stm32F4I2c_t alignment exceeds storage alignment"
);
_Static_assert(
    (offsetof(embrHalI2cObj_t, storage) % 8U) == 0U,
    "embrHalI2cObj_t.storage must be 8-byte aligned"
);

/* ==== Forward Declarations ================================================ */

static const stm32F4I2cPort_t *s_findPort(uint8_t unit);
static uint32_t                s_lock(stm32F4I2c_t *pHw);
static void                    s_unlock(stm32F4I2c_t *pHw, uint32_t primask);
static void                    s_applyTiming(stm32F4I2c_t *pHw);
static void                    s_resetPeripheral(stm32F4I2c_t *pHw);
static bool                    s_timedOut(uint32_t startMs, uint32_t timeoutMs);
static embrHalStatus_t         s_waitFlag(
    I2C_TypeDef *pRegs,
    uint32_t     flagMask,
    uint32_t     startMs,
    uint32_t     timeoutMs
);
static embrHalStatus_t s_blockingWrite(
    I2C_TypeDef   *pRegs,
    uint8_t        address7,
    const uint8_t *pTx,
    uint16_t       txLen,
    bool           bSendStop,
    uint32_t       startMs,
    uint32_t       timeoutMs
);
static embrHalStatus_t s_blockingRead(
    I2C_TypeDef *pRegs,
    uint8_t      address7,
    uint8_t     *pRx,
    uint16_t     rxLen,
    uint32_t     startMs,
    uint32_t     timeoutMs
);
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
static bool
s_stepIsrLocked(stm32F4I2c_t *pHw, uint32_t sr1, embrHalStatus_t *pResult);

/* ==== Static Constants ==================================================== */

static const stm32F4I2cPort_t kPorts[] = {EMBR_HAL_STM32F4_I2CS};

static const embrHalI2cOps_t stm32F4I2cOps = {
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
    if (pObj == NULL || pCfg == NULL)
    {
        return false;
    }
    const stm32F4I2cPort_t *pPort = s_findPort(pCfg->unit);
    if (pPort == NULL)
    {
        return false;
    }

    embrHalI2cStm32F4Timing_t timing;
    if (!embrHalI2cComputeStm32F4Timing(
            HAL_RCC_GetPCLK1Freq(), pCfg->maxHz, &timing
        ))
    {
        return false;
    }

    if (!embrHalStm32I2cPreparePins(pCfg->pinScl, pCfg->pinSda, pCfg->bPullUps))
    {
        return false;
    }

    stm32F4I2c_t *pHw = (stm32F4I2c_t *)(void *)pObj->storage;
    memset(pHw, 0, sizeof(*pHw));
    pHw->pRegs  = pPort->pInstance;
    pHw->timing = timing;
    embrHalI2cFsmInit(&pHw->fsm, pCfg->doneCb, pCfg->pDoneCtx);

    SET_BIT(*pPort->pClockEnable, pPort->clockMask);
    (void)READ_BIT(*pPort->pClockEnable, pPort->clockMask);

    SET_BIT(*pPort->pClockReset, pPort->clockMask);
    CLEAR_BIT(*pPort->pClockReset, pPort->clockMask);

    s_applyTiming(pHw);

    HAL_NVIC_SetPriority(pPort->evIrqn, pCfg->irqPrio, 0U);
    HAL_NVIC_EnableIRQ(pPort->evIrqn);
    HAL_NVIC_SetPriority(pPort->erIrqn, pCfg->irqPrio, 0U);
    HAL_NVIC_EnableIRQ(pPort->erIrqn);

    pObj->iface.pOps = &stm32F4I2cOps;
    pObj->iface.pCtx = pHw;
    EMBR_HAL_LOCK_BIND(pObj);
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
    stm32F4I2c_t *pHw = (stm32F4I2c_t *)pObj->iface.pCtx;
    if (pHw->pRegs == NULL)
    {
        return;
    }

    embrHalI2cCompletion_t done    = {0};
    bool                   bInvoke = false;

    const uint32_t primask = s_lock(pHw);
    if (pHw->fsm.mode != EMBR_HAL_I2C_MODE_ACTIVE)
    {
        // Spurious or cancelled: mask interrupts and clear error flags.
        CLEAR_BIT(pHw->pRegs->CR2, STM32F4_I2C_IRQ_MASK);
        pHw->pRegs->SR1 = ~(I2C_SR1_AF | I2C_SR1_BERR | I2C_SR1_ARLO);
    }
    else
    {
        const uint32_t  sr1    = pHw->pRegs->SR1;
        embrHalStatus_t result = EMBR_HAL_OK;
        if (s_stepIsrLocked(pHw, sr1, &result))
        {
            CLEAR_BIT(pHw->pRegs->CR2, STM32F4_I2C_IRQ_MASK);
            bInvoke = embrHalI2cFsmIsrFinishLocked(&pHw->fsm, result, &done);
        }
    }
    s_unlock(pHw, primask);

    if (bInvoke && done.cb != NULL)
    {
        done.cb(done.pCtx, done.status);
        const uint32_t afterMask = s_lock(pHw);
        embrHalI2cFsmIsrAfterCbLocked(&pHw->fsm);
        s_unlock(pHw, afterMask);
    }
}

/* ==== Static Function Implementations ===================================== */

static const stm32F4I2cPort_t *
s_findPort
(
    uint8_t unit
)
{
    for (size_t i = 0U; i < (sizeof kPorts / sizeof kPorts[0]); ++i)
    {
        if (kPorts[i].unit == unit)
        {
            return &kPorts[i];
        }
    }
    return NULL;
}

static uint32_t
s_lock
(
    stm32F4I2c_t *pHw
)
{
    const uint32_t primask = __get_PRIMASK();
    __disable_irq();
    embrHalI2cFsmLock(&pHw->fsm);
    return primask;
}

static void
s_unlock
(
    stm32F4I2c_t *pHw,
    uint32_t      primask
)
{
    embrHalI2cFsmUnlock(&pHw->fsm);
    __set_PRIMASK(primask);
}

static void
s_applyTiming
(
    stm32F4I2c_t *pHw
)
{
    I2C_TypeDef *pRegs = pHw->pRegs;
    // RM0383 §18.6.8/§18.6.9: CCR and TRISE must be programmed with PE = 0.
    pRegs->CR1   = 0U;
    pRegs->CR2   = (uint32_t)pHw->timing.freqMHz;
    pRegs->CCR   = (uint32_t)pHw->timing.ccr;
    pRegs->TRISE = (uint32_t)pHw->timing.trise;
    pRegs->OAR1  = 0x4000U;
    pRegs->CR1   = I2C_CR1_PE;
}

static void
s_resetPeripheral
(
    stm32F4I2c_t *pHw
)
{
    I2C_TypeDef *pRegs = pHw->pRegs;
    CLEAR_BIT(pRegs->CR2, STM32F4_I2C_IRQ_MASK);
    pRegs->CR1 = I2C_CR1_SWRST;
    pRegs->CR1 = 0U;
    s_applyTiming(pHw);
}

static bool
s_timedOut
(
    uint32_t startMs,
    uint32_t timeoutMs
)
{
    return timeoutMs != EMBR_HAL_WAIT_FOREVER &&
           (HAL_GetTick() - startMs) >= timeoutMs;
}

static embrHalStatus_t
s_waitFlag
(
    I2C_TypeDef *pRegs,
    uint32_t     flagMask,
    uint32_t     startMs,
    uint32_t     timeoutMs
)
{
    for (;;)
    {
        const uint32_t sr1 = pRegs->SR1;
        if ((sr1 & (I2C_SR1_BERR | I2C_SR1_ARLO)) != 0U)
        {
            pRegs->SR1 = ~(I2C_SR1_BERR | I2C_SR1_ARLO);
            SET_BIT(pRegs->CR1, I2C_CR1_STOP);
            return EMBR_HAL_ERROR;
        }
        if ((sr1 & I2C_SR1_AF) != 0U)
        {
            pRegs->SR1 = ~I2C_SR1_AF;
            SET_BIT(pRegs->CR1, I2C_CR1_STOP);
            return EMBR_HAL_NACK;
        }
        if ((sr1 & flagMask) != 0U)
        {
            return EMBR_HAL_OK;
        }
        if (s_timedOut(startMs, timeoutMs))
        {
            return EMBR_HAL_TIMEOUT;
        }
    }
}

static embrHalStatus_t
s_blockingWrite
(
    I2C_TypeDef   *pRegs,
    uint8_t        address7,
    const uint8_t *pTx,
    uint16_t       txLen,
    bool           bSendStop,
    uint32_t       startMs,
    uint32_t       timeoutMs
)
{
    SET_BIT(pRegs->CR1, I2C_CR1_START);
    embrHalStatus_t st = s_waitFlag(pRegs, I2C_SR1_SB, startMs, timeoutMs);
    if (st != EMBR_HAL_OK)
    {
        return st;
    }

    pRegs->DR = (uint32_t)((uint32_t)address7 << 1U);
    st        = s_waitFlag(pRegs, I2C_SR1_ADDR, startMs, timeoutMs);
    if (st != EMBR_HAL_OK)
    {
        return st;
    }
    (void)pRegs->SR1;
    (void)pRegs->SR2;

    for (uint16_t i = 0U; i < txLen; ++i)
    {
        st = s_waitFlag(pRegs, I2C_SR1_TXE, startMs, timeoutMs);
        if (st != EMBR_HAL_OK)
        {
            return st;
        }
        pRegs->DR = pTx[i];
    }

    if (txLen > 0U)
    {
        st = s_waitFlag(pRegs, I2C_SR1_BTF, startMs, timeoutMs);
        if (st != EMBR_HAL_OK)
        {
            return st;
        }
    }

    if (bSendStop)
    {
        SET_BIT(pRegs->CR1, I2C_CR1_STOP);
    }
    return EMBR_HAL_OK;
}

static embrHalStatus_t
s_blockingRead
(
    I2C_TypeDef *pRegs,
    uint8_t      address7,
    uint8_t     *pRx,
    uint16_t     rxLen,
    uint32_t     startMs,
    uint32_t     timeoutMs
)
{
    CLEAR_BIT(pRegs->CR1, I2C_CR1_POS);
    if (rxLen > 1U)
    {
        SET_BIT(pRegs->CR1, I2C_CR1_ACK);
    }
    else
    {
        CLEAR_BIT(pRegs->CR1, I2C_CR1_ACK);
    }

    SET_BIT(pRegs->CR1, I2C_CR1_START);
    embrHalStatus_t st = s_waitFlag(pRegs, I2C_SR1_SB, startMs, timeoutMs);
    if (st != EMBR_HAL_OK)
    {
        return st;
    }

    pRegs->DR = (uint32_t)(((uint32_t)address7 << 1U) | 1U);
    st        = s_waitFlag(pRegs, I2C_SR1_ADDR, startMs, timeoutMs);
    if (st != EMBR_HAL_OK)
    {
        return st;
    }

    if (rxLen == 1U)
    {
        CLEAR_BIT(pRegs->CR1, I2C_CR1_ACK);
        (void)pRegs->SR1;
        (void)pRegs->SR2;
        SET_BIT(pRegs->CR1, I2C_CR1_STOP);
        st = s_waitFlag(pRegs, I2C_SR1_RXNE, startMs, timeoutMs);
        if (st != EMBR_HAL_OK)
        {
            return st;
        }
        pRx[0] = (uint8_t)pRegs->DR;
        return EMBR_HAL_OK;
    }

    (void)pRegs->SR1;
    (void)pRegs->SR2;
    for (uint16_t i = 0U; i < rxLen; ++i)
    {
        st = s_waitFlag(pRegs, I2C_SR1_RXNE, startMs, timeoutMs);
        if (st != EMBR_HAL_OK)
        {
            return st;
        }
        if ((rxLen - i) == 2U)
        {
            CLEAR_BIT(pRegs->CR1, I2C_CR1_ACK);
            SET_BIT(pRegs->CR1, I2C_CR1_STOP);
        }
        pRx[i] = (uint8_t)pRegs->DR;
    }
    return EMBR_HAL_OK;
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
    stm32F4I2c_t *pHw = (stm32F4I2c_t *)pCtx;
    if (pHw == NULL || pHw->pRegs == NULL)
    {
        return EMBR_HAL_INVALID;
    }

    uint32_t        primask = s_lock(pHw);
    embrHalStatus_t status  = embrHalI2cFsmBeginBlockingLocked(&pHw->fsm);
    s_unlock(pHw, primask);
    if (status != EMBR_HAL_OK)
    {
        return status;
    }

    I2C_TypeDef   *pRegs   = pHw->pRegs;
    const uint32_t startMs = HAL_GetTick();
    CLEAR_BIT(pRegs->CR2, STM32F4_I2C_IRQ_MASK);

    if (txLen > 0U || rxLen == 0U)
    {
        status = s_blockingWrite(
            pRegs, address7, pTx, txLen, rxLen == 0U, startMs, timeoutMs
        );
    }
    if (status == EMBR_HAL_OK && rxLen > 0U)
    {
        status =
            s_blockingRead(pRegs, address7, pRx, rxLen, startMs, timeoutMs);
    }
    if (status == EMBR_HAL_TIMEOUT || status == EMBR_HAL_ERROR)
    {
        s_resetPeripheral(pHw);
    }

    primask = s_lock(pHw);
    embrHalI2cFsmEndBlockingLocked(&pHw->fsm);
    s_unlock(pHw, primask);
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
    stm32F4I2c_t *pHw = (stm32F4I2c_t *)pCtx;
    if (pHw == NULL || pHw->pRegs == NULL)
    {
        return EMBR_HAL_INVALID;
    }

    const uint32_t        primask = s_lock(pHw);
    const embrHalStatus_t status  = embrHalI2cFsmBeginAsyncLocked(
        &pHw->fsm, address7, pTx, txLen, pRx, rxLen
    );
    if (status == EMBR_HAL_OK)
    {
        I2C_TypeDef *pRegs = pHw->pRegs;
        CLEAR_BIT(pRegs->CR1, I2C_CR1_POS);
        if (pHw->fsm.phase == EMBR_HAL_I2C_PHASE_RX && rxLen > 1U)
        {
            SET_BIT(pRegs->CR1, I2C_CR1_ACK);
        }
        else
        {
            CLEAR_BIT(pRegs->CR1, I2C_CR1_ACK);
        }
        SET_BIT(pRegs->CR2, I2C_CR2_ITEVTEN | I2C_CR2_ITERREN);
        SET_BIT(pRegs->CR1, I2C_CR1_START);
    }
    s_unlock(pHw, primask);
    return status;
}

static void
s_i2cCancel
(
    void *pCtx
)
{
    stm32F4I2c_t *pHw = (stm32F4I2c_t *)pCtx;
    if (pHw == NULL || pHw->pRegs == NULL)
    {
        return;
    }

    uint32_t primask = s_lock(pHw);
    embrHalI2cFsmBeginCancelLocked(&pHw->fsm);
    s_resetPeripheral(pHw);
    while (embrHalI2cFsmIsCallbackActiveLocked(&pHw->fsm))
    {
        s_unlock(pHw, primask);
        primask = s_lock(pHw);
    }
    embrHalI2cFsmEndCancelLocked(&pHw->fsm);
    s_unlock(pHw, primask);
}

static bool
s_stepIsrLocked
(
    stm32F4I2c_t    *pHw,
    uint32_t         sr1,
    embrHalStatus_t *pResult
)
{
    I2C_TypeDef     *pRegs = pHw->pRegs;
    embrHalI2cFsm_t *pFsm  = &pHw->fsm;

    if ((sr1 & (I2C_SR1_BERR | I2C_SR1_ARLO)) != 0U)
    {
        pRegs->SR1 = ~(I2C_SR1_BERR | I2C_SR1_ARLO);
        SET_BIT(pRegs->CR1, I2C_CR1_STOP);
        *pResult = EMBR_HAL_ERROR;
        return true;
    }
    if ((sr1 & I2C_SR1_AF) != 0U)
    {
        pRegs->SR1 = ~I2C_SR1_AF;
        SET_BIT(pRegs->CR1, I2C_CR1_STOP);
        *pResult = EMBR_HAL_NACK;
        return true;
    }
    if ((sr1 & I2C_SR1_SB) != 0U)
    {
        const uint32_t dir = (pFsm->phase == EMBR_HAL_I2C_PHASE_RX) ? 1U : 0U;
        pRegs->DR          = ((uint32_t)pFsm->address7 << 1U) | dir;
        return false;
    }
    if ((sr1 & I2C_SR1_ADDR) != 0U)
    {
        if (pFsm->phase == EMBR_HAL_I2C_PHASE_PROBE)
        {
            (void)pRegs->SR1;
            (void)pRegs->SR2;
            SET_BIT(pRegs->CR1, I2C_CR1_STOP);
            *pResult = EMBR_HAL_OK;
            return true;
        }
        if (pFsm->phase == EMBR_HAL_I2C_PHASE_RX && pFsm->rxLen == 1U)
        {
            CLEAR_BIT(pRegs->CR1, I2C_CR1_ACK);
            (void)pRegs->SR1;
            (void)pRegs->SR2;
            SET_BIT(pRegs->CR1, I2C_CR1_STOP);
        }
        else
        {
            (void)pRegs->SR1;
            (void)pRegs->SR2;
        }
        SET_BIT(pRegs->CR2, I2C_CR2_ITBUFEN);
        return false;
    }
    if (pFsm->phase == EMBR_HAL_I2C_PHASE_TX)
    {
        if ((sr1 & I2C_SR1_TXE) != 0U && pFsm->txPos < pFsm->txLen)
        {
            pRegs->DR = pFsm->pTx[pFsm->txPos++];
            if (pFsm->txPos == pFsm->txLen)
            {
                CLEAR_BIT(pRegs->CR2, I2C_CR2_ITBUFEN);
            }
            return false;
        }
        if ((sr1 & I2C_SR1_BTF) != 0U && pFsm->txPos == pFsm->txLen)
        {
            if (pFsm->rxLen > 0U)
            {
                pFsm->phase = EMBR_HAL_I2C_PHASE_RX;
                if (pFsm->rxLen > 1U)
                {
                    SET_BIT(pRegs->CR1, I2C_CR1_ACK);
                }
                else
                {
                    CLEAR_BIT(pRegs->CR1, I2C_CR1_ACK);
                }
                SET_BIT(pRegs->CR1, I2C_CR1_START);
                return false;
            }
            SET_BIT(pRegs->CR1, I2C_CR1_STOP);
            *pResult = EMBR_HAL_OK;
            return true;
        }
    }
    if (pFsm->phase == EMBR_HAL_I2C_PHASE_RX && (sr1 & I2C_SR1_RXNE) != 0U)
    {
        if ((pFsm->rxLen - pFsm->rxPos) == 2U)
        {
            CLEAR_BIT(pRegs->CR1, I2C_CR1_ACK);
            SET_BIT(pRegs->CR1, I2C_CR1_STOP);
        }
        pFsm->pRx[pFsm->rxPos++] = (uint8_t)pRegs->DR;
        if (pFsm->rxPos == pFsm->rxLen)
        {
            *pResult = EMBR_HAL_OK;
            return true;
        }
    }
    return false;
}
