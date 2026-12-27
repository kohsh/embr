/**
 * @file pins.h
 * @brief Three analog pins of each board, not in the order of their channels, and on STM32
 *        the ADC's DMA stream and interrupts. twin.py knows their channels.
 */

#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/adc.h>

#if defined(EMBR_EXAMPLE_BOARD_STM32F411CE_BLACKPILL) ||                       \
    defined(EMBR_EXAMPLE_BOARD_STM32G474CE_WEACT)
#include <embr/hal/stm32/dma.h>
#include <embr/hal/stm32/pin.h>
#define EXAMPLE_ADC_UNIT       1U
#define EXAMPLE_ADC_PIN_HIGH   EMBR_HAL_STM32_PIN(B, 0) /**< PB0 */
#define EXAMPLE_ADC_PIN_RISING EMBR_HAL_STM32_PIN(A, 0) /**< PA0 */
#define EXAMPLE_ADC_PIN_LOW    EMBR_HAL_STM32_PIN(A, 1) /**< PA1 */
#define EXAMPLE_ADC_PIN_NONE   EMBR_HAL_STM32_PIN(C, 13)
#elif defined(EMBR_EXAMPLE_BOARD_RP2350_PICO2_ARM) ||                          \
    defined(EMBR_EXAMPLE_BOARD_RP2350_PICO2_RISCV)
#define EXAMPLE_ADC_UNIT       0U
#define EXAMPLE_ADC_PIN_HIGH   EMBR_HAL_PIN(28) /**< GP28 */
#define EXAMPLE_ADC_PIN_RISING EMBR_HAL_PIN(26) /**< GP26 */
#define EXAMPLE_ADC_PIN_LOW    EMBR_HAL_PIN(27) /**< GP27 */
#define EXAMPLE_ADC_PIN_NONE   EMBR_HAL_PIN(2)
#elif defined(EMBR_EXAMPLE_BOARD_ESP32P4_PICO)
#define EXAMPLE_ADC_UNIT       1U
#define EXAMPLE_ADC_PIN_HIGH   EMBR_HAL_PIN(22) /**< GPIO22 */
#define EXAMPLE_ADC_PIN_RISING EMBR_HAL_PIN(20) /**< GPIO20 */
#define EXAMPLE_ADC_PIN_LOW    EMBR_HAL_PIN(21) /**< GPIO21 */
#define EXAMPLE_ADC_PIN_NONE   EMBR_HAL_PIN(2)
#elif defined(EMBR_EXAMPLE_BOARD_ESP32S3_FEATHER)
#define EXAMPLE_ADC_UNIT       1U
#define EXAMPLE_ADC_PIN_HIGH   EMBR_HAL_PIN(10) /**< GPIO10 */
#define EXAMPLE_ADC_PIN_RISING EMBR_HAL_PIN(8)  /**< GPIO8, A5 */
#define EXAMPLE_ADC_PIN_LOW    EMBR_HAL_PIN(9)  /**< GPIO9 */
#define EXAMPLE_ADC_PIN_NONE   EMBR_HAL_PIN(38)
#else
#error "no such board"
#endif

/** @brief The example's ADC, in main.c. */
extern embrHalAdcObj_t g_exampleAdc;

#if defined(EMBR_EXAMPLE_BOARD_STM32F411CE_BLACKPILL)
/** @brief RM0383, table 28: ADC1 is on stream 0 or 4 of DMA2. */
static const embrHalStm32AdcDma_t s_exampleDma = {
    .rx = {.controller = 2U, .stream = 0U},
};
#define EXAMPLE_ADC_BACKEND     (&s_exampleDma)
#define EXAMPLE_ADC_HANDLER     ADC_IRQHandler
#define EXAMPLE_ADC_DMA_HANDLER DMA2_Stream0_IRQHandler
#elif defined(EMBR_EXAMPLE_BOARD_STM32G474CE_WEACT)
/** @brief Any channel: this is channel 3 in the manual. */
static const embrHalStm32AdcDma_t s_exampleDma = {
    .rx = {.controller = 1U, .stream = 2U},
};
#define EXAMPLE_ADC_BACKEND     (&s_exampleDma)
#define EXAMPLE_ADC_HANDLER     ADC1_2_IRQHandler
#define EXAMPLE_ADC_DMA_HANDLER DMA1_Channel3_IRQHandler
#else
#define EXAMPLE_ADC_BACKEND NULL
#endif

#ifdef EXAMPLE_ADC_HANDLER
void EXAMPLE_ADC_HANDLER(void);
void EXAMPLE_ADC_DMA_HANDLER(void);

void
EXAMPLE_ADC_HANDLER(
    void
)
{
    embrHalAdcIrqHandler(&g_exampleAdc);
}

void
EXAMPLE_ADC_DMA_HANDLER(
    void
)
{
    embrHalAdcDmaIrqHandler(&g_exampleAdc);
}
#endif
