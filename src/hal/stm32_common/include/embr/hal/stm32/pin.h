/**
 * @file pin.h
 * @ingroup embr_hal_stm32
 * @brief Pins of an STM32, for the HAL's configs.
 *
 * @defgroup embr_hal_stm32 HAL Backends: What the STM32s Share (C11 firmware)
 * @brief Pins and DMA routes for @ref embr_hal_stm32f4 and @ref embr_hal_stm32g4.
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/pin.h>

/* ==== Defines ============================================================= */

/** @brief Ports, for #EMBR_HAL_STM32_PIN. @since hal_stm32f4 3.0.0 */
#define EMBR_HAL_STM32_PORT_A (0U)
#define EMBR_HAL_STM32_PORT_B (1U)
#define EMBR_HAL_STM32_PORT_C (2U)
#define EMBR_HAL_STM32_PORT_D (3U)
#define EMBR_HAL_STM32_PORT_E (4U)
#define EMBR_HAL_STM32_PORT_F (5U)
#define EMBR_HAL_STM32_PORT_G (6U)
#define EMBR_HAL_STM32_PORT_H (7U)

/**
 * @brief A pin used as GPIO: `EMBR_HAL_STM32_PIN(C, 13)` is PC13.
 * @since hal_stm32f4 3.0.0
 */
#define EMBR_HAL_STM32_PIN(port, number)                                       \
    EMBR_HAL_PIN_MAKE(EMBR_HAL_STM32_PORT_##port, (number), 0U)

/**
 * @brief A pin that a peripheral uses, with the alternate function from the
 *        chip's datasheet: `EMBR_HAL_STM32_PIN_AF(A, 9, 7)` is PA9 on AF7.
 * @since hal_stm32f4 3.0.0
 */
#define EMBR_HAL_STM32_PIN_AF(port, number, function)                          \
    EMBR_HAL_PIN_MAKE(EMBR_HAL_STM32_PORT_##port, (number), (function))

/** @} */ /* end of embr_hal_stm32 */
