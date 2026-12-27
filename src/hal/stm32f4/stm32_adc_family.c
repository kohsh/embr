/**
 * @file stm32_adc_family.c
 * @brief The STM32F4's ADC registers (RM0383 11).
 */

/* ==== Application Includes ================================================ */
#include "../stm32_common/stm32_adc.h"
#include "stm32_adc_pins.h"

/* ==== Constants =========================================================== */

/** @brief The fastest the ADC may be clocked (DS10314, table 67). */
#define ADC_MAX_HZ 36000000U

/** @brief From ADON to the first conversion (tSTAB). */
#define ADC_STABLE_US 3U

const uint16_t embrHalStm32AdcSampleHalfCycles[8] = {
    6U, 30U, 56U, 112U, 168U, 224U, 288U, 960U,
};

/* ==== Forward Declarations ================================================ */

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
        .pRegs = ADC1, .irqn = ADC_IRQn, .dmaRequest = DMA_CHANNEL_0};
    return unit == 1U;
}

bool
embrHalStm32AdcChannel
(
    uint8_t      unit,
    embrHalPin_t pin,
    uint8_t     *pChannel
)
{
    return embrHalStm32F4AdcPinToChannel(unit, pin, pChannel);
}

uint32_t
embrHalStm32AdcOpen
(
    ADC_TypeDef *pRegs
)
{
    __HAL_RCC_ADC1_CLK_ENABLE();
    // APB2 divided by 2, 4, 6 or 8.
    const uint32_t busHz = HAL_RCC_GetPCLK2Freq();
    uint32_t       code  = 0U;
    while (code < 3U && (busHz / (2U * (code + 1U))) > ADC_MAX_HZ)
    {
        ++code;
    }
    MODIFY_REG(ADC1_COMMON->CCR, ADC_CCR_ADCPRE, code << ADC_CCR_ADCPRE_Pos);
    pRegs->CR1 = 0U; // 12 bits
    pRegs->CR2 = 0U; // Right-aligned
    return busHz / (2U * (code + 1U));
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
        pRegs->SMPR2 =
            (pRegs->SMPR2 & ~(7UL << shift)) | ((uint32_t)code << shift);
    }
    else if (channel <= 18U)
    {
        const uint32_t shift = (uint32_t)(channel - 10U) * 3U;
        pRegs->SMPR1 =
            (pRegs->SMPR1 & ~(7UL << shift)) | ((uint32_t)code << shift);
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
    pRegs->CR1 = ADC_CR1_SCAN | (run == STM32_ADC_IRQ ? ADC_CR1_EOCIE : 0U) |
                 (run != STM32_ADC_POLL ? ADC_CR1_OVRIE : 0U);
    // EOCS: a flag for each value, which also turns the detection of lost ones on.
    pRegs->CR2 = ADC_CR2_ADON | ADC_CR2_EOCS |
                 (run != STM32_ADC_POLL ? ADC_CR2_CONT : 0U) |
                 (run == STM32_ADC_DMA ? (ADC_CR2_DMA | ADC_CR2_DDS) : 0U);
    for (volatile uint32_t i =
             ADC_STABLE_US * (SystemCoreClock / 1000000U) / 4U;
         i != 0U; i = i - 1U)
    {
    }
    SET_BIT(pRegs->CR2, ADC_CR2_SWSTART);
}

void
embrHalStm32AdcStop
(
    ADC_TypeDef *pRegs
)
{
    // Only turning it off ends a conversion at once (RM0383 11.3.1).
    pRegs->CR2 = 0U;
    pRegs->CR1 = 0U;
    pRegs->SR  = 0U;
}

bool
embrHalStm32AdcHasValue
(
    const ADC_TypeDef *pRegs
)
{
    return (pRegs->SR & ADC_SR_EOC) != 0U;
}

bool
embrHalStm32AdcOverrun
(
    const ADC_TypeDef *pRegs
)
{
    return (pRegs->SR & ADC_SR_OVR) != 0U;
}

/* ==== Static Function Implementations ===================================== */

static void
s_setSequence
(
    ADC_TypeDef   *pRegs,
    const uint8_t *pCh,
    uint8_t        count
)
{
    uint32_t sqr1 = ((uint32_t)(count - 1U) & 0x0FU) << ADC_SQR1_L_Pos;
    uint32_t sqr2 = 0U;
    uint32_t sqr3 = 0U;
    for (uint8_t i = 0U; i < count; ++i)
    {
        const uint32_t val = (uint32_t)pCh[i] & 0x1FU;
        if (i < 6U)
        {
            sqr3 |= val << ((uint32_t)i * 5U);
        }
        else if (i < 12U)
        {
            sqr2 |= val << ((uint32_t)(i - 6U) * 5U);
        }
        else
        {
            sqr1 |= val << ((uint32_t)(i - 12U) * 5U);
        }
    }
    pRegs->SQR1 = sqr1;
    pRegs->SQR2 = sqr2;
    pRegs->SQR3 = sqr3;
}
