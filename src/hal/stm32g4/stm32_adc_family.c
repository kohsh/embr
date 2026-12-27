/**
 * @file stm32_adc_family.c
 * @brief The STM32G4's ADC registers (RM0440 21).
 */

/* ==== Application Includes ================================================ */
#include "../stm32_common/stm32_adc.h"
#include "stm32_adc_pins.h"

/* ==== Constants =========================================================== */

/** @brief The longest to wait for the ADC's own steps, all of them microseconds. */
#define ADC_STEP_MS 10U

const uint16_t embrHalStm32AdcSampleHalfCycles[8] = {
    5U, 13U, 25U, 49U, 95U, 185U, 495U, 1281U,
};

/* ==== Forward Declarations ================================================ */

static bool s_await(const volatile uint32_t *pReg, uint32_t mask, bool bSet);
static void
s_setSequence(ADC_TypeDef *pRegs, const uint8_t *pCh, uint8_t count);

/* ==== Function Implementations ============================================ */

bool
embrHalStm32AdcFind
(
    uint8_t         unit,
    stm32AdcUnit_t *pUnit
)
{
    *pUnit = (stm32AdcUnit_t){
        .pRegs      = unit == 1U ? ADC1 : ADC2,
        .irqn       = ADC1_2_IRQn,
        .dmaRequest = unit == 1U ? DMA_REQUEST_ADC1 : DMA_REQUEST_ADC2,
    };
    return unit == 1U || unit == 2U;
}

bool
embrHalStm32AdcChannel
(
    uint8_t      unit,
    embrHalPin_t pin,
    uint8_t     *pChannel
)
{
    return embrHalStm32G4AdcPinToChannel(unit, pin, pChannel);
}

uint32_t
embrHalStm32AdcOpen
(
    ADC_TypeDef *pRegs
)
{
    __HAL_RCC_ADC12_CLK_ENABLE();
    // The bus clock divided by 4: at most 42.5 MHz, of the 60 it may have.
    MODIFY_REG(ADC12_COMMON->CCR, ADC_CCR_CKMODE, 3UL << ADC_CCR_CKMODE_Pos);

    if ((pRegs->CR & ADC_CR_ADEN) != 0U)
    {
        embrHalStm32AdcStop(pRegs);
        SET_BIT(pRegs->CR, ADC_CR_ADDIS);
        if (!s_await(&pRegs->CR, ADC_CR_ADEN, false))
        {
            return 0U;
        }
    }
    CLEAR_BIT(pRegs->CR, ADC_CR_DEEPPWD);
    SET_BIT(pRegs->CR, ADC_CR_ADVREGEN);
    HAL_Delay(1U); // The regulator: 20 us
    CLEAR_BIT(pRegs->CR, ADC_CR_ADCALDIF);
    SET_BIT(pRegs->CR, ADC_CR_ADCAL);
    if (!s_await(&pRegs->CR, ADC_CR_ADCAL, false))
    {
        return 0U;
    }
    pRegs->ISR = ADC_ISR_ADRDY;
    SET_BIT(pRegs->CR, ADC_CR_ADEN);
    if (!s_await(&pRegs->ISR, ADC_ISR_ADRDY, true))
    {
        return 0U;
    }
    return HAL_RCC_GetHCLKFreq() / 4U;
}

void
embrHalStm32AdcSetSampling
(
    ADC_TypeDef *pRegs,
    uint8_t      channel,
    uint8_t      code
)
{
    if (channel <= 9U)
    {
        const uint32_t shift = (uint32_t)channel * 3U;
        pRegs->SMPR1 =
            (pRegs->SMPR1 & ~(7UL << shift)) | ((uint32_t)code << shift);
    }
    else if (channel <= 18U)
    {
        const uint32_t shift = (uint32_t)(channel - 10U) * 3U;
        pRegs->SMPR2 =
            (pRegs->SMPR2 & ~(7UL << shift)) | ((uint32_t)code << shift);
    }
}

void
embrHalStm32AdcStart
(
    ADC_TypeDef   *pRegs,
    const uint8_t *pChannels,
    uint8_t        count,
    stm32AdcRun_t  run
)
{
    embrHalStm32AdcStop(pRegs);
    s_setSequence(pRegs, pChannels, count);
    // 12 bits, right-aligned. A value that nobody takes stays, and sets OVR.
    pRegs->CFGR = (run != STM32_ADC_POLL ? ADC_CFGR_CONT : 0U) |
                  (run == STM32_ADC_DMA ? ADC_CFGR_DMAEN : 0U);
    pRegs->IER  = (run == STM32_ADC_IRQ ? ADC_IER_EOCIE : 0U) |
                  (run != STM32_ADC_POLL ? ADC_IER_OVRIE : 0U);
    SET_BIT(pRegs->CR, ADC_CR_ADSTART);
}

void
embrHalStm32AdcStop
(
    ADC_TypeDef *pRegs
)
{
    pRegs->IER = 0U;
    if ((pRegs->CR & ADC_CR_ADSTART) != 0U)
    {
        SET_BIT(pRegs->CR, ADC_CR_ADSTP);
        while ((pRegs->CR & ADC_CR_ADSTP) != 0U) // A few of its clocks
        {
        }
    }
    CLEAR_BIT(pRegs->CFGR, ADC_CFGR_CONT | ADC_CFGR_DMAEN);
    pRegs->ISR = ADC_ISR_EOC | ADC_ISR_EOS | ADC_ISR_OVR;
}

bool
embrHalStm32AdcHasValue
(
    const ADC_TypeDef *pRegs
)
{
    return (pRegs->ISR & ADC_ISR_EOC) != 0U;
}

bool
embrHalStm32AdcOverrun
(
    const ADC_TypeDef *pRegs
)
{
    return (pRegs->ISR & ADC_ISR_OVR) != 0U;
}

/* ==== Static Function Implementations ===================================== */

/** @brief Waits until a bit is set or clear. False if it takes too long. */
static bool
s_await
(
    const volatile uint32_t *pReg,
    uint32_t                 mask,
    bool                     bSet
)
{
    const uint32_t startMs = HAL_GetTick();
    while (((*pReg & mask) != 0U) != bSet)
    {
        if ((HAL_GetTick() - startMs) > ADC_STEP_MS)
        {
            return false;
        }
    }
    return true;
}

static void
s_setSequence
(
    ADC_TypeDef   *pRegs,
    const uint8_t *pCh,
    uint8_t        count
)
{
    // RM0440 §21.7.11: SQR1 holds L[3:0] and SQ1..SQ4 at bit offsets 6,12,18,24.
    // SQR2 holds SQ5..SQ9 at bit offsets 0,6,12,18,24.
    uint32_t sqr1 = (uint32_t)(count - 1U) & 0x0FU;
    uint32_t sqr2 = 0U;
    for (uint8_t i = 0U; i < count; ++i)
    {
        const uint32_t val = (uint32_t)pCh[i] & 0x1FU;
        if (i < 4U)
        {
            sqr1 |= val << (6U + ((uint32_t)i * 6U));
        }
        else if (i < 9U)
        {
            sqr2 |= val << ((uint32_t)(i - 4U) * 6U);
        }
    }
    pRegs->SQR1 = sqr1;
    pRegs->SQR2 = sqr2;
}
