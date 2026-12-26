/**
 * @file stm32_i2c.c
 * @brief STM32G4 I2C controller HAL implementation (RM0440 §37, opaque handle,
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

#define STM32G4_I2C_MAX_CHUNK (255U)
#define STM32G4_I2C_IRQ_MASK                                                   \
    (I2C_CR1_TXIE | I2C_CR1_RXIE | I2C_CR1_NACKIE | I2C_CR1_STOPIE |           \
     I2C_CR1_TCIE | I2C_CR1_ERRIE)
#define STM32G4_I2C_ALL_ICR                                                    \
    (I2C_ICR_NACKCF | I2C_ICR_STOPCF | I2C_ICR_BERRCF | I2C_ICR_ARLOCF |       \
     I2C_ICR_OVRCF)

/* ==== Internal Types ====================================================== */

typedef struct stm32G4I2c
{
    I2C_TypeDef              *pRegs;
    embrHalI2cStm32G4Timing_t timing;
    embrHalI2cFsm_t           fsm;
    uint16_t                  chunkRem;
} stm32G4I2c_t;

_Static_assert(
    sizeof(stm32G4I2c_t) <= EMBR_HAL_I2C_STORAGE_SIZE,
    "EMBR_HAL_I2C_STORAGE_SIZE is too small"
);
_Static_assert(
    _Alignof(stm32G4I2c_t) <= 8U,
    "stm32G4I2c_t alignment exceeds storage alignment"
);
_Static_assert(
    (offsetof(embrHalI2cObj_t, storage) % 8U) == 0U,
    "embrHalI2cObj_t.storage must be 8-byte aligned"
);

/* ==== Forward Declarations ================================================ */

static const stm32G4I2cPort_t *s_findPort(uint8_t unit);
static uint32_t                s_lock(stm32G4I2c_t *pHw);
static void                    s_unlock(stm32G4I2c_t *pHw, uint32_t primask);
static void                    s_resetPeripheral(stm32G4I2c_t *pHw);
static bool                    s_timedOut(uint32_t startMs, uint32_t timeoutMs);
static void                    s_programCr2(
    I2C_TypeDef *pRegs,
    uint8_t      address7,
    bool         bRead,
    uint16_t     rem,
    bool         bAutoEndLast,
    bool         bStart
);
static embrHalStatus_t s_blockingPhase(
    I2C_TypeDef   *pRegs,
    uint8_t        address7,
    const uint8_t *pTx,
    uint8_t       *pRx,
    uint16_t       len,
    bool           bRead,
    bool           bAutoEndLast,
    uint32_t       startMs,
    uint32_t       timeoutMs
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
s_stepIsrLocked(stm32G4I2c_t *pHw, uint32_t isr, embrHalStatus_t *pResult);

/* ==== Static Constants ==================================================== */

static const stm32G4I2cPort_t kPorts[] = {EMBR_HAL_STM32G4_I2CS};

static const embrHalI2cOps_t stm32G4I2cOps = {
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
    const stm32G4I2cPort_t *pPort = s_findPort(pCfg->unit);
    if (pPort == NULL)
    {
        return false;
    }

    embrHalI2cStm32G4Timing_t timing;
    if (!embrHalI2cComputeStm32G4Timing(
            HAL_RCC_GetPCLK1Freq(), pCfg->maxHz, &timing
        ))
    {
        return false;
    }

    if (!embrHalStm32I2cPreparePins(pCfg->pinScl, pCfg->pinSda, pCfg->bPullUps))
    {
        return false;
    }

    stm32G4I2c_t *pHw = (stm32G4I2c_t *)(void *)pObj->storage;
    memset(pHw, 0, sizeof(*pHw));
    pHw->pRegs  = pPort->pInstance;
    pHw->timing = timing;
    embrHalI2cFsmInit(&pHw->fsm, pCfg->doneCb, pCfg->pDoneCtx);

    SET_BIT(*pPort->pClockEnable, pPort->clockMask);
    (void)READ_BIT(*pPort->pClockEnable, pPort->clockMask);

    SET_BIT(*pPort->pClockReset, pPort->clockMask);
    CLEAR_BIT(*pPort->pClockReset, pPort->clockMask);

    if (pCfg->maxHz > EMBR_HAL_I2C_FAST_MAX_HZ)
    {
        SET_BIT(RCC->APB2ENR, RCC_APB2ENR_SYSCFGEN);
        (void)READ_BIT(RCC->APB2ENR, RCC_APB2ENR_SYSCFGEN);
        SET_BIT(SYSCFG->CFGR1, pPort->fmpMask);
    }

    // RM0440 §37.7.5: TIMINGR must be configured while PE = 0.
    pHw->pRegs->CR1     = 0U;
    pHw->pRegs->TIMINGR = timing.timingr;
    pHw->pRegs->CR1     = I2C_CR1_PE;

    HAL_NVIC_SetPriority(pPort->evIrqn, pCfg->irqPrio, 0U);
    HAL_NVIC_EnableIRQ(pPort->evIrqn);
    HAL_NVIC_SetPriority(pPort->erIrqn, pCfg->irqPrio, 0U);
    HAL_NVIC_EnableIRQ(pPort->erIrqn);

    pObj->iface.pOps = &stm32G4I2cOps;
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
    stm32G4I2c_t *pHw = (stm32G4I2c_t *)pObj->iface.pCtx;
    if (pHw->pRegs == NULL)
    {
        return;
    }

    embrHalI2cCompletion_t done    = {0};
    bool                   bInvoke = false;

    const uint32_t primask = s_lock(pHw);
    if (pHw->fsm.mode != EMBR_HAL_I2C_MODE_ACTIVE)
    {
        CLEAR_BIT(pHw->pRegs->CR1, STM32G4_I2C_IRQ_MASK);
        pHw->pRegs->ICR = STM32G4_I2C_ALL_ICR;
    }
    else
    {
        const uint32_t  isr    = pHw->pRegs->ISR;
        embrHalStatus_t result = EMBR_HAL_OK;
        if (s_stepIsrLocked(pHw, isr, &result))
        {
            CLEAR_BIT(pHw->pRegs->CR1, STM32G4_I2C_IRQ_MASK);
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

static const stm32G4I2cPort_t *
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
    stm32G4I2c_t *pHw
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
    stm32G4I2c_t *pHw,
    uint32_t      primask
)
{
    embrHalI2cFsmUnlock(&pHw->fsm);
    __set_PRIMASK(primask);
}

static void
s_resetPeripheral
(
    stm32G4I2c_t *pHw
)
{
    I2C_TypeDef *pRegs = pHw->pRegs;
    // RM0440 §37.4.6: clearing PE resets internal state and ISR flags.
    pRegs->CR1 = 0U;
    (void)pRegs->CR1;
    pRegs->ICR = STM32G4_I2C_ALL_ICR;
    pRegs->CR1 = I2C_CR1_PE;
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

static void
s_programCr2
(
    I2C_TypeDef *pRegs,
    uint8_t      address7,
    bool         bRead,
    uint16_t     rem,
    bool         bAutoEndLast,
    bool         bStart
)
{
    const uint16_t chunk =
        (rem > STM32G4_I2C_MAX_CHUNK) ? (uint16_t)STM32G4_I2C_MAX_CHUNK : rem;
    const bool bReload = rem > STM32G4_I2C_MAX_CHUNK;
    uint32_t   cr2 =
        ((uint32_t)address7 << 1U) | ((uint32_t)chunk << I2C_CR2_NBYTES_Pos);
    if (bRead)
    {
        cr2 |= I2C_CR2_RD_WRN;
    }
    if (bReload)
    {
        cr2 |= I2C_CR2_RELOAD;
    }
    else if (bAutoEndLast)
    {
        cr2 |= I2C_CR2_AUTOEND;
    }
    if (bStart)
    {
        cr2 |= I2C_CR2_START;
    }
    pRegs->CR2 = cr2;
}

static embrHalStatus_t
s_blockingPhase
(
    I2C_TypeDef   *pRegs,
    uint8_t        address7,
    const uint8_t *pTx,
    uint8_t       *pRx,
    uint16_t       len,
    bool           bRead,
    bool           bAutoEndLast,
    uint32_t       startMs,
    uint32_t       timeoutMs
)
{
    pRegs->ICR = STM32G4_I2C_ALL_ICR;
    s_programCr2(pRegs, address7, bRead, len, bAutoEndLast, true);

    uint16_t pos = 0U;
    for (;;)
    {
        const uint32_t isr = pRegs->ISR;
        if ((isr & (I2C_ISR_BERR | I2C_ISR_ARLO)) != 0U)
        {
            pRegs->ICR = I2C_ICR_BERRCF | I2C_ICR_ARLOCF | I2C_ICR_STOPCF;
            return EMBR_HAL_ERROR;
        }
        if ((isr & I2C_ISR_NACKF) != 0U)
        {
            pRegs->ICR = I2C_ICR_NACKCF | I2C_ICR_STOPCF;
            return EMBR_HAL_NACK;
        }
        if (!bRead && (isr & I2C_ISR_TXIS) != 0U && pos < len)
        {
            pRegs->TXDR = pTx[pos++];
            continue;
        }
        if (bRead && (isr & I2C_ISR_RXNE) != 0U && pos < len)
        {
            pRx[pos++] = (uint8_t)pRegs->RXDR;
            continue;
        }
        if ((isr & I2C_ISR_TCR) != 0U && pos < len)
        {
            s_programCr2(
                pRegs, address7, bRead, (uint16_t)(len - pos), bAutoEndLast,
                false
            );
            continue;
        }
        if (bAutoEndLast && (isr & I2C_ISR_STOPF) != 0U)
        {
            pRegs->ICR = I2C_ICR_STOPCF;
            return EMBR_HAL_OK;
        }
        if (!bAutoEndLast && (isr & I2C_ISR_TC) != 0U)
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
    stm32G4I2c_t *pHw = (stm32G4I2c_t *)pCtx;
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
    CLEAR_BIT(pRegs->CR1, STM32G4_I2C_IRQ_MASK);

    if (txLen > 0U || rxLen == 0U)
    {
        status = s_blockingPhase(
            pRegs, address7, pTx, NULL, txLen, false, rxLen == 0U, startMs,
            timeoutMs
        );
    }
    if (status == EMBR_HAL_OK && rxLen > 0U)
    {
        status = s_blockingPhase(
            pRegs, address7, NULL, pRx, rxLen, true, true, startMs, timeoutMs
        );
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
    stm32G4I2c_t *pHw = (stm32G4I2c_t *)pCtx;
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
        I2C_TypeDef *pRegs      = pHw->pRegs;
        pRegs->ICR              = STM32G4_I2C_ALL_ICR;
        const bool     bRead    = pHw->fsm.phase == EMBR_HAL_I2C_PHASE_RX;
        const uint16_t len      = bRead ? rxLen : txLen;
        const bool     bAutoEnd = bRead || (rxLen == 0U);
        pHw->chunkRem           = len;
        SET_BIT(pRegs->CR1, STM32G4_I2C_IRQ_MASK);
        s_programCr2(pRegs, address7, bRead, len, bAutoEnd, true);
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
    stm32G4I2c_t *pHw = (stm32G4I2c_t *)pCtx;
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
    stm32G4I2c_t    *pHw,
    uint32_t         isr,
    embrHalStatus_t *pResult
)
{
    I2C_TypeDef     *pRegs = pHw->pRegs;
    embrHalI2cFsm_t *pFsm  = &pHw->fsm;

    if ((isr & (I2C_ISR_BERR | I2C_ISR_ARLO)) != 0U)
    {
        pRegs->ICR = I2C_ICR_BERRCF | I2C_ICR_ARLOCF | I2C_ICR_STOPCF;
        *pResult   = EMBR_HAL_ERROR;
        return true;
    }
    if ((isr & I2C_ISR_NACKF) != 0U)
    {
        pRegs->ICR = I2C_ICR_NACKCF | I2C_ICR_STOPCF;
        *pResult   = EMBR_HAL_NACK;
        return true;
    }
    if (pFsm->phase == EMBR_HAL_I2C_PHASE_TX && (isr & I2C_ISR_TXIS) != 0U &&
        pFsm->txPos < pFsm->txLen)
    {
        pRegs->TXDR = pFsm->pTx[pFsm->txPos++];
        return false;
    }
    if (pFsm->phase == EMBR_HAL_I2C_PHASE_RX && (isr & I2C_ISR_RXNE) != 0U &&
        pFsm->rxPos < pFsm->rxLen)
    {
        pFsm->pRx[pFsm->rxPos++] = (uint8_t)pRegs->RXDR;
        return false;
    }
    if ((isr & I2C_ISR_TCR) != 0U)
    {
        const bool     bRead    = pFsm->phase == EMBR_HAL_I2C_PHASE_RX;
        const uint16_t rem      = bRead ? (uint16_t)(pFsm->rxLen - pFsm->rxPos)
                                        : (uint16_t)(pFsm->txLen - pFsm->txPos);
        const bool     bAutoEnd = bRead || (pFsm->rxLen == 0U);
        s_programCr2(pRegs, pFsm->address7, bRead, rem, bAutoEnd, false);
        return false;
    }
    if ((isr & I2C_ISR_TC) != 0U && pFsm->phase == EMBR_HAL_I2C_PHASE_TX &&
        pFsm->rxLen > 0U)
    {
        pFsm->phase = EMBR_HAL_I2C_PHASE_RX;
        s_programCr2(pRegs, pFsm->address7, true, pFsm->rxLen, true, true);
        return false;
    }
    if ((isr & I2C_ISR_STOPF) != 0U)
    {
        pRegs->ICR = I2C_ICR_STOPCF;
        *pResult   = EMBR_HAL_OK;
        return true;
    }
    return false;
}
