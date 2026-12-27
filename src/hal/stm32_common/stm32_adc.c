/**
 * @file stm32_adc.c
 * @brief `adc.h` on STM32: batches by DMA if the config names a stream, else with an
 *        interrupt for each value.
 */

/* ==== Application Includes ================================================ */
#include "stm32_adc.h"

#include "../irq/adc_engine.h"
#include "../irq/chip.h"
#include "stm32_dma.h"
#include "stm32_pin.h"

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Constants =========================================================== */

#define MAX_DMA_VALUES 0xFFFFU

/* ==== Internal Types ====================================================== */

typedef struct stm32Adc
{
    embrHalAdcEngine_t engine;
    stm32AdcUnit_t     unit;
    DMA_HandleTypeDef  hdma;
    bool               bHasDma;
    uint8_t            channels[EMBR_HAL_ADC_MAX_PINS];
    /** Where the next value goes, and how many are still to come. */
    uint16_t *pNext;
    uint32_t  left;
    /** From the DMA's callbacks to s_isOver(). */
    bool bDmaDone;
    bool bDmaFailed;
} stm32Adc_t;

_Static_assert(
    sizeof(stm32Adc_t) <= EMBR_HAL_ADC_STORAGE_SIZE,
    "EMBR_HAL_ADC_STORAGE_SIZE is too small"
);

/* ==== Forward Declarations ================================================ */

static bool s_openPin(embrHalPin_t pin);
static bool s_openDma(stm32Adc_t *pHw, const embrHalAdcConfig_t *pCfg);
static embrHalStatus_t
s_convert(void *pCtx, uint8_t index, uint16_t *pRaw, uint32_t timeoutMs);
static bool s_start(void *pCtx, uint16_t *pRaw, uint32_t samples);
static bool s_isOver(void *pCtx, embrHalStatus_t *pStatus);
static void s_stop(void *pCtx);
static void s_onDmaDone(DMA_HandleTypeDef *pHdma);
static void s_onDmaError(DMA_HandleTypeDef *pHdma);

/* ==== Static Constants ==================================================== */

static const embrHalAdcPort_t kPort = {
    .pIrq        = &embrHalChipIrqPort,
    .convert     = s_convert,
    .start       = s_start,
    .isOver      = s_isOver,
    .stop        = s_stop,
    .fullScaleMv = VDD_VALUE,
};

/* ==== Public Function Implementations ===================================== */

bool
embrHalAdcCreate
(
    embrHalAdcObj_t          *pObj,
    const embrHalAdcConfig_t *pCfg
)
{
    stm32AdcUnit_t unit;
    if (pObj == NULL || !embrHalAdcConfigIsValid(pCfg) ||
        !embrHalStm32AdcFind(pCfg->unit, &unit))
    {
        return false;
    }
    stm32Adc_t *pHw = (stm32Adc_t *)(void *)pObj->storage;
    memset(pHw, 0, sizeof(*pHw));
    pHw->unit = unit;
    for (uint8_t i = 0U; i < pCfg->pinCount; ++i)
    {
        if (!embrHalStm32AdcChannel(
                pCfg->unit, pCfg->pPins[i], &pHw->channels[i]
            ) ||
            !s_openPin(pCfg->pPins[i]))
        {
            return false;
        }
    }
    if (!s_openDma(pHw, pCfg))
    {
        return false;
    }

    const uint32_t clockHz = embrHalStm32AdcOpen(unit.pRegs);
    if (clockHz == 0U)
    {
        return false;
    }
    const size_t code = embrHalAdcPickSampleIndex(
        clockHz, pCfg->sampleNs, embrHalStm32AdcSampleHalfCycles,
        sizeof embrHalStm32AdcSampleHalfCycles /
            sizeof embrHalStm32AdcSampleHalfCycles[0]
    );
    for (uint8_t i = 0U; i < pCfg->pinCount; ++i)
    {
        embrHalStm32AdcSetSampling(unit.pRegs, pHw->channels[i], (uint8_t)code);
    }

    embrHalAdcEngineBind(pObj, &pHw->engine, &kPort, pHw, pCfg);
    HAL_NVIC_SetPriority(unit.irqn, pCfg->irqPrio, 0U);
    HAL_NVIC_EnableIRQ(unit.irqn);
    return true;
}

void
embrHalAdcIrqHandler
(
    embrHalAdcObj_t *pObj
)
{
    if (pObj != NULL && pObj->iface.pCtx != NULL)
    {
        embrHalAdcEngineInterrupt((embrHalAdcEngine_t *)pObj->iface.pCtx);
    }
}

void
embrHalAdcDmaIrqHandler
(
    embrHalAdcObj_t *pObj
)
{
    if (pObj == NULL || pObj->iface.pCtx == NULL)
    {
        return;
    }
    stm32Adc_t *pHw = (stm32Adc_t *)(void *)pObj->storage;
    if (pHw->bHasDma)
    {
        HAL_DMA_IRQHandler(&pHw->hdma); // Calls s_onDmaDone() or s_onDmaError()
        embrHalAdcEngineInterrupt(&pHw->engine);
    }
}

/* ==== Static Function Implementations ===================================== */

static bool
s_openPin
(
    embrHalPin_t pin
)
{
    uint16_t      mask  = 0U;
    GPIO_TypeDef *pPort = embrHalStm32PinOpen(pin, &mask);
    if (pPort == NULL)
    {
        return false;
    }
    GPIO_InitTypeDef gpio = {0};
    gpio.Pin              = mask;
    gpio.Mode             = GPIO_MODE_ANALOG;
    gpio.Pull             = GPIO_NOPULL;
    HAL_GPIO_Init(pPort, &gpio);
    return true;
}

/** @brief True also if the config names no stream. */
static bool
s_openDma
(
    stm32Adc_t               *pHw,
    const embrHalAdcConfig_t *pCfg
)
{
    const embrHalStm32AdcDma_t *pDma =
        (const embrHalStm32AdcDma_t *)pCfg->pBackend;
    if (pDma == NULL || pDma->rx.controller == 0U)
    {
        return true;
    }
    if (!embrHalStm32DmaOpen(
            &pHw->hdma, &pDma->rx, pHw->unit.dmaRequest, DMA_PERIPH_TO_MEMORY,
            pCfg->irqPrio
        ))
    {
        return false;
    }
    pHw->hdma.Init.PeriphDataAlignment = DMA_PDATAALIGN_HALFWORD;
    pHw->hdma.Init.MemDataAlignment    = DMA_MDATAALIGN_HALFWORD;
    if (HAL_DMA_Init(&pHw->hdma) != HAL_OK)
    {
        return false;
    }
    pHw->hdma.Parent            = pHw;
    pHw->hdma.XferCpltCallback  = s_onDmaDone;
    pHw->hdma.XferErrorCallback = s_onDmaError;
    pHw->bHasDma                = true;
    return true;
}

static embrHalStatus_t
s_convert
(
    void     *pCtx,
    uint8_t   index,
    uint16_t *pRaw,
    uint32_t  timeoutMs
)
{
    stm32Adc_t    *pHw     = (stm32Adc_t *)pCtx;
    ADC_TypeDef   *pRegs   = pHw->unit.pRegs;
    const uint32_t startMs = HAL_GetTick();
    embrHalStm32AdcStart(pRegs, &pHw->channels[index], 1U, STM32_ADC_POLL);
    while (!embrHalStm32AdcHasValue(pRegs))
    {
        if (timeoutMs != EMBR_HAL_WAIT_FOREVER &&
            (HAL_GetTick() - startMs) > timeoutMs)
        {
            embrHalStm32AdcStop(pRegs);
            return EMBR_HAL_TIMEOUT;
        }
    }
    *pRaw = (uint16_t)pRegs->DR;
    return EMBR_HAL_OK;
}

static bool
s_start
(
    void     *pCtx,
    uint16_t *pRaw,
    uint32_t  samples
)
{
    stm32Adc_t *pHw    = (stm32Adc_t *)pCtx;
    pHw->pNext         = pRaw;
    pHw->left          = samples;
    pHw->bDmaDone      = false;
    pHw->bDmaFailed    = false;
    ADC_TypeDef *pRegs = pHw->unit.pRegs;
    if (pHw->bHasDma)
    {
        embrHalStm32AdcStop(pRegs);
        if (samples > MAX_DMA_VALUES ||
            HAL_DMA_Start_IT(
                &pHw->hdma, (uint32_t)(uintptr_t)&pRegs->DR,
                (uint32_t)(uintptr_t)pRaw, samples
            ) != HAL_OK)
        {
            return false;
        }
    }
    embrHalStm32AdcStart(
        pRegs, pHw->channels, pHw->engine.pinCount,
        pHw->bHasDma ? STM32_ADC_DMA : STM32_ADC_IRQ
    );
    return true;
}

static bool
s_isOver
(
    void            *pCtx,
    embrHalStatus_t *pStatus
)
{
    stm32Adc_t  *pHw   = (stm32Adc_t *)pCtx;
    ADC_TypeDef *pRegs = pHw->unit.pRegs;
    if (pHw->bHasDma && !pHw->bDmaFailed &&
        __HAL_DMA_GET_COUNTER(&pHw->hdma) == 0U)
    {
        // All values are there. The ADC runs on until this stops it, and reports
        // that nobody takes its values: maybe before the DMA's interrupt comes.
        embrHalStm32AdcStop(pRegs);
    }
    if (pHw->bDmaFailed || embrHalStm32AdcOverrun(pRegs))
    {
        s_stop(pHw);
        *pStatus = EMBR_HAL_ERROR;
        return true;
    }
    *pStatus = EMBR_HAL_OK;
    if (pHw->bHasDma)
    {
        const bool bDone = pHw->bDmaDone;
        pHw->bDmaDone    = false;
        return bDone;
    }
    if (embrHalStm32AdcHasValue(pRegs))
    {
        *pHw->pNext = (uint16_t)pRegs->DR;
        pHw->pNext++;
        pHw->left--;
    }
    if (pHw->left != 0U)
    {
        return false;
    }
    embrHalStm32AdcStop(pRegs);
    return true;
}

static void
s_stop
(
    void *pCtx
)
{
    stm32Adc_t *pHw = (stm32Adc_t *)pCtx;
    embrHalStm32AdcStop(pHw->unit.pRegs);
    if (pHw->bHasDma)
    {
        (void)HAL_DMA_Abort(&pHw->hdma);
    }
    pHw->bDmaDone   = false;
    pHw->bDmaFailed = false;
}

static void
s_onDmaDone
(
    DMA_HandleTypeDef *pHdma
)
{
    ((stm32Adc_t *)pHdma->Parent)->bDmaDone = true;
}

static void
s_onDmaError
(
    DMA_HandleTypeDef *pHdma
)
{
    ((stm32Adc_t *)pHdma->Parent)->bDmaFailed = true;
}
