/**
 * @file stm32_dac.c
 * @brief STM32G474 DAC1 HAL implementation (RM0440 §22) with TIM7-paced DMA.
 *
 * Maps PA4 -> DAC1_OUT1 (default DMA1_Channel1) and PA5 -> DAC1_OUT2 (default
 * DMA1_Channel2). Uses `DHR12L1`/`DHR12L2` so 16-bit full-scale samples
 * (`0..65535`) stream directly from caller memory via 16-bit DMA without copy
 * or scaling. Paced by TIM7 TRGO (RM0440 Table 181, `TSEL = 2`).
 */

/* ==== Application Includes ================================================ */
#include "../irq/async_gate.h"
#include "../irq/chip.h"
#include "stm32_dma.h"
#include "stm32_pin.h"
#include "stm32_timer.h"

/* ==== Library Includes ==================================================== */
#include <embr/hal/dac.h>
#include <embr/hal/timing.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* ==== Constants =========================================================== */

/** @brief RM0440 Table 181: DAC1 external trigger 2 = TIM7_TRGO. */
#define STM32G4_DAC_TSEL_TIM7_TRGO (2U)
#define STM32G4_DAC_PACING_TIMER   (7U)
#define STM32G4_DAC_MAX_DMA_COUNT  (65535U)

/* ==== Internal Types ====================================================== */

typedef struct stm32Dac
{
    /** Must remain first member for container recovery in DMA callback. */
    DMA_HandleTypeDef  hdma;
    uint8_t            channel; /**< 0 = DAC1_CH1 (PA4), 1 = DAC1_CH2 (PA5). */
    uint32_t           dmaRequest;
    embrHalStm32Dma_t  dmaSel;
    uint32_t           irqPrio;
    bool               bLoop;
    embrHalDacDoneFn_t doneCb;
    void              *pDoneCtx;
    embrHalAsyncGate_t gate;
} stm32Dac_t;

_Static_assert(
    offsetof(stm32Dac_t, hdma) == 0U,
    "stm32Dac_t.hdma must be the first struct member"
);
_Static_assert(
    sizeof(stm32Dac_t) <= EMBR_HAL_DAC_STORAGE_SIZE,
    "EMBR_HAL_DAC_STORAGE_SIZE is too small for stm32Dac_t"
);
_Static_assert(
    _Alignof(stm32Dac_t) <= 8U,
    "stm32Dac_t alignment exceeds storage alignment"
);
_Static_assert(
    (offsetof(embrHalDacObj_t, storage) % 8U) == 0U,
    "embrHalDacObj_t.storage must be 8-byte aligned"
);

/* ==== Static Variables ==================================================== */

/** @brief The channel that TIM7 paces, or NULL. */
static const stm32Dac_t *s_pPacing = NULL;

/* ==== Forward Declarations ================================================ */

static bool               s_mapPin(embrHalPin_t pin, uint8_t *pChannel);
static uint32_t           s_chShift(uint8_t ch);
static volatile uint32_t *s_dhr12l(uint8_t ch);
static void               s_stopHw(stm32Dac_t *pHw);
static void               s_dmaXferCpltCb(DMA_HandleTypeDef *pHdma);
static embrHalStatus_t    s_dacWrite(void *pCtx, uint16_t value);
static embrHalStatus_t    s_dacStart(
    void           *pCtx,
    const uint16_t *pValues,
    uint32_t        count,
    uint32_t        rateHz,
    bool            bLoop
);
static embrHalStatus_t s_startHw(
    stm32Dac_t                *pHw,
    const uint16_t            *pValues,
    uint32_t                   count,
    const embrHalTimerSplit_t *pSplit,
    bool                       bLoop
);
static void s_dacCancel(void *pCtx);

static const embrHalDacOps_t kStm32DacOps = {
    .write  = s_dacWrite,
    .start  = s_dacStart,
    .cancel = s_dacCancel,
};

/* ==== Public Function Implementations ===================================== */

bool
embrHalDacCreate
(
    embrHalDacObj_t          *pObj,
    const embrHalDacConfig_t *pCfg
)
{
    uint8_t ch = 0U;
    if (pObj == NULL || pCfg == NULL || !s_mapPin(pCfg->pin, &ch))
    {
        return false;
    }

    uint16_t      mask  = 0U;
    GPIO_TypeDef *pPort = embrHalStm32PinOpen(pCfg->pin, &mask);
    if (pPort == NULL)
    {
        return false;
    }
    GPIO_InitTypeDef gpio = {0};
    gpio.Pin              = mask;
    gpio.Mode             = GPIO_MODE_ANALOG;
    gpio.Pull             = GPIO_NOPULL;
    HAL_GPIO_Init(pPort, &gpio);

    SET_BIT(RCC->AHB2ENR, RCC_AHB2ENR_DAC1EN);
    (void)READ_BIT(RCC->AHB2ENR, RCC_AHB2ENR_DAC1EN);

    const stm32Timer_t *pTim7 = embrHalStm32TimerFind(STM32G4_DAC_PACING_TIMER);
    if (pTim7 == NULL)
    {
        return false;
    }
    embrHalStm32TimerEnableClock(pTim7);

    stm32Dac_t *pHw = (stm32Dac_t *)(void *)pObj->storage;
    memset(pHw, 0, sizeof(*pHw));
    pHw->channel = ch;
    pHw->dmaRequest =
        (ch == 0U) ? DMA_REQUEST_DAC1_CHANNEL1 : DMA_REQUEST_DAC1_CHANNEL2;
    pHw->irqPrio  = pCfg->irqPrio;
    pHw->doneCb   = pCfg->doneCb;
    pHw->pDoneCtx = pCfg->pDoneCtx;
    if (pCfg->pBackend != NULL)
    {
        pHw->dmaSel = *(const embrHalStm32Dma_t *)pCfg->pBackend;
    }
    else
    {
        // Default: DMA1 channel 1 (stream 0) for CH1, channel 2 (stream 1) for CH2.
        pHw->dmaSel.controller = 1U;
        pHw->dmaSel.stream     = ch;
    }

    if (!embrHalStm32DmaOpen(
            &pHw->hdma, &pHw->dmaSel, pHw->dmaRequest, DMA_MEMORY_TO_PERIPH,
            pCfg->irqPrio
        ))
    {
        return false;
    }

    // Enable channel in normal buffered pin mode, immediate software output.
    const uint32_t shift = s_chShift(ch);
    CLEAR_BIT(DAC1->CR, (0xFFFFU << shift));
    MODIFY_REG(DAC1->MCR, (0x7U << shift), 0U);
    SET_BIT(DAC1->CR, (DAC_CR_EN1 << shift));
    *s_dhr12l(ch) = 0U;

    pObj->iface.pOps = &kStm32DacOps;
    pObj->iface.pCtx = pHw;
    EMBR_HAL_LOCK_BIND(pObj);
    return true;
}

void
embrHalDacDmaIrqHandler
(
    embrHalDacObj_t *pObj
)
{
    if (pObj == NULL || pObj->iface.pCtx == NULL)
    {
        return;
    }
    stm32Dac_t *pHw = (stm32Dac_t *)pObj->iface.pCtx;
    if (pHw->hdma.Instance != NULL)
    {
        HAL_DMA_IRQHandler(&pHw->hdma);
    }
}

/* ==== Static Function Implementations ===================================== */

static bool
s_mapPin
(
    embrHalPin_t pin,
    uint8_t     *pChannel
)
{
    if (!embrHalPinIsWired(pin) || embrHalPinPort(pin) != 0U)
    {
        return false; // Only Port A (PA4, PA5) has DAC1 outputs.
    }
    const uint8_t num = embrHalPinNumber(pin);
    if (num == 4U)
    {
        *pChannel = 0U;
        return true;
    }
    if (num == 5U)
    {
        *pChannel = 1U;
        return true;
    }
    return false;
}

static uint32_t
s_chShift
(
    uint8_t ch
)
{
    return (ch == 0U) ? 0U : 16U;
}

static volatile uint32_t *
s_dhr12l
(
    uint8_t ch
)
{
    return (ch == 0U) ? &DAC1->DHR12L1 : &DAC1->DHR12L2;
}

static void
s_stopHw
(
    stm32Dac_t *pHw
)
{
    if (s_pPacing == pHw)
    {
        CLEAR_BIT(TIM7->CR1, TIM_CR1_CEN);
        s_pPacing = NULL;
    }
    (void)HAL_DMA_Abort(&pHw->hdma);
    const uint32_t shift = s_chShift(pHw->channel);
    // Keep EN on so the output pin holds its last voltage; turn off DMA/trigger.
    CLEAR_BIT(DAC1->CR, (DAC_CR_DMAEN1 | DAC_CR_TEN1) << shift);
}

static void
s_dmaXferCpltCb
(
    DMA_HandleTypeDef *pHdma
)
{
    if (pHdma == NULL)
    {
        return;
    }
    stm32Dac_t *pHw   = (stm32Dac_t *)pHdma;
    uint32_t    state = embrHalChipLock();
    bool        bCall = false;
    if (pHw->bLoop)
    {
        bCall = embrHalAsyncPass(&pHw->gate);
    }
    else if (embrHalAsyncFinish(&pHw->gate))
    {
        s_stopHw(pHw);
        bCall = true;
    }
    embrHalChipUnlock(state);
    if (!bCall)
    {
        return;
    }

    if (pHw->doneCb != NULL)
    {
        pHw->doneCb(pHw->pDoneCtx);
    }

    state = embrHalChipLock();
    embrHalAsyncCalledBack(&pHw->gate);
    embrHalChipUnlock(state);
}

static embrHalStatus_t
s_dacWrite
(
    void    *pCtx,
    uint16_t value
)
{
    stm32Dac_t *pHw = (stm32Dac_t *)pCtx;
    if (pHw == NULL)
    {
        return EMBR_HAL_INVALID;
    }
    uint32_t   state  = embrHalChipLock();
    const bool bTaken = embrHalAsyncBegin(&pHw->gate, EMBR_HAL_ASYNC_BLOCKING);
    embrHalChipUnlock(state);
    if (!bTaken)
    {
        return EMBR_HAL_BUSY;
    }
    const uint32_t shift = s_chShift(pHw->channel);
    if ((DAC1->CR & ((DAC_CR_TEN1 | DAC_CR_DMAEN1) << shift)) != 0U)
    {
        CLEAR_BIT(
            DAC1->CR, (DAC_CR_EN1 | DAC_CR_TEN1 | DAC_CR_DMAEN1) << shift
        );
        SET_BIT(DAC1->CR, DAC_CR_EN1 << shift);
    }
    *s_dhr12l(pHw->channel) = value;
    state                   = embrHalChipLock();
    embrHalAsyncEnd(&pHw->gate);
    embrHalChipUnlock(state);
    return EMBR_HAL_OK;
}

static embrHalStatus_t
s_dacStart
(
    void           *pCtx,
    const uint16_t *pValues,
    uint32_t        count,
    uint32_t        rateHz,
    bool            bLoop
)
{
    stm32Dac_t *pHw = (stm32Dac_t *)pCtx;
    if (pHw == NULL || count > STM32G4_DAC_MAX_DMA_COUNT)
    {
        return EMBR_HAL_INVALID;
    }

    const stm32Timer_t *pTim7 = embrHalStm32TimerFind(STM32G4_DAC_PACING_TIMER);
    if (pTim7 == NULL)
    {
        return EMBR_HAL_ERROR;
    }
    const uint32_t      timClkHz = embrHalStm32TimerClockHz(pTim7);
    embrHalTimerSplit_t split    = {0};
    if (!embrHalTimerSplitFor(timClkHz, rateHz, 65536U, 65536U, &split))
    {
        return EMBR_HAL_INVALID;
    }

    const uint32_t  state  = embrHalChipLock();
    embrHalStatus_t status = EMBR_HAL_BUSY;
    // Both channels go by TIM7: it can't have two rates.
    if (s_pPacing == NULL &&
        embrHalAsyncBegin(&pHw->gate, EMBR_HAL_ASYNC_RUNNING))
    {
        status = s_startHw(pHw, pValues, count, &split, bLoop);
        if (status != EMBR_HAL_OK)
        {
            s_stopHw(pHw);
            embrHalAsyncEnd(&pHw->gate);
        }
    }
    embrHalChipUnlock(state);
    return status;
}

/** @brief Starts the DMA and the timer that paces it. */
static embrHalStatus_t
s_startHw
(
    stm32Dac_t                *pHw,
    const uint16_t            *pValues,
    uint32_t                   count,
    const embrHalTimerSplit_t *pSplit,
    bool                       bLoop
)
{
    s_pPacing = pHw;

    // Configure DMA channel for 16-bit halfword M2P transfer to DHR12L.
    CLEAR_BIT(TIM7->CR1, TIM_CR1_CEN);
    (void)HAL_DMA_Abort(&pHw->hdma);
    pHw->hdma.Init.Request             = pHw->dmaRequest;
    pHw->hdma.Init.Direction           = DMA_MEMORY_TO_PERIPH;
    pHw->hdma.Init.PeriphInc           = DMA_PINC_DISABLE;
    pHw->hdma.Init.MemInc              = DMA_MINC_ENABLE;
    pHw->hdma.Init.PeriphDataAlignment = DMA_PDATAALIGN_HALFWORD;
    pHw->hdma.Init.MemDataAlignment    = DMA_MDATAALIGN_HALFWORD;
    pHw->hdma.Init.Mode                = bLoop ? DMA_CIRCULAR : DMA_NORMAL;
    pHw->hdma.Init.Priority            = DMA_PRIORITY_HIGH;
    if (HAL_DMA_Init(&pHw->hdma) != HAL_OK ||
        HAL_DMA_RegisterCallback(
            &pHw->hdma, HAL_DMA_XFER_CPLT_CB_ID, s_dmaXferCpltCb
        ) != HAL_OK)
    {
        return EMBR_HAL_ERROR;
    }

    pHw->bLoop = bLoop;

    // RM0440 §22.4.1: TSEL can only be changed while EN=0.
    const uint32_t shift = s_chShift(pHw->channel);
    CLEAR_BIT(DAC1->CR, (0xFFFFU << shift));
    SET_BIT(
        DAC1->CR, (
                      (STM32G4_DAC_TSEL_TIM7_TRGO << DAC_CR_TSEL1_Pos) |
                      DAC_CR_TEN1 | DAC_CR_DMAEN1
                  ) << shift
    );
    SET_BIT(DAC1->CR, DAC_CR_EN1 << shift);

    if (HAL_DMA_Start_IT(
            &pHw->hdma, (uint32_t)(uintptr_t)pValues,
            (uint32_t)(uintptr_t)s_dhr12l(pHw->channel), count
        ) != HAL_OK)
    {
        return EMBR_HAL_ERROR;
    }

    // Configure TIM7 TRGO on Update (MMS = 010) and start pacing.
    TIM7->CR1 = 0U;
    TIM7->CR2 = TIM_CR2_MMS_1;
    TIM7->PSC = pSplit->prescaler - 1U;
    TIM7->ARR = pSplit->counts - 1U;
    TIM7->EGR = TIM_EGR_UG;
    TIM7->SR  = 0U;
    TIM7->CR1 = TIM_CR1_ARPE | TIM_CR1_CEN;
    return EMBR_HAL_OK;
}

static void
s_dacCancel
(
    void *pCtx
)
{
    stm32Dac_t *pHw = (stm32Dac_t *)pCtx;
    if (pHw == NULL)
    {
        return;
    }
    uint32_t state = embrHalChipLock();
    if (embrHalAsyncCancelBegin(&pHw->gate))
    {
        s_stopHw(pHw);
        while (embrHalAsyncIsCallingBack(&pHw->gate))
        {
            embrHalChipUnlock(state);
            state = embrHalChipLock();
        }
        embrHalAsyncCancelEnd(&pHw->gate);
    }
    embrHalChipUnlock(state);
}
