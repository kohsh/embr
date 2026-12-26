/**
 * @file pins.h
 * @brief DAC output pin and DMA IRQ handler for each board that has a DAC.
 */

#pragma once

#if defined(EMBR_EXAMPLE_BOARD_STM32G474CE_WEACT)
#include <embr/hal/stm32/pin.h>
#define DAC_PIN             EMBR_HAL_STM32_PIN(A, 4)
#define DAC_DMA_IRQ_HANDLER DMA1_Channel1_IRQHandler
#else
#error "DAC example has no pin map for this board"
#endif
