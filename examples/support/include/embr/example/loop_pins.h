/**
 * @file loop_pins.h
 * @brief Two free pins of each board, for examples that need a wire between them or a
 *        signal from outside.
 */

#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/pin.h>

#if defined(EMBR_EXAMPLE_BOARD_STM32F411CE_BLACKPILL) ||                       \
    defined(EMBR_EXAMPLE_BOARD_STM32G474CE_WEACT)
#include <embr/hal/stm32/pin.h>
#endif

/* ==== Constants =========================================================== */

#if defined(EMBR_EXAMPLE_BOARD_STM32F411CE_BLACKPILL) ||                       \
    defined(EMBR_EXAMPLE_BOARD_STM32G474CE_WEACT)
#define EMBR_EXAMPLE_PIN_OUT EMBR_HAL_STM32_PIN(B, 12) /**< PB12 */
#define EMBR_EXAMPLE_PIN_IN  EMBR_HAL_STM32_PIN(B, 5)  /**< PB5 */
/** @brief A pin that nothing is on, which channel 1 of PWM unit 3 reaches. */
#define EMBR_EXAMPLE_PIN_PWM EMBR_HAL_STM32_PIN_AF(B, 4, 2)
/** @brief A pin that shares its interrupt line with EMBR_EXAMPLE_PIN_IN. */
#define EMBR_EXAMPLE_PIN_SAME_LINE EMBR_HAL_STM32_PIN(A, 5)
/** @brief A pin that can turn the chip on again: PA0. */
#define EMBR_EXAMPLE_PIN_WAKE EMBR_HAL_STM32_PIN(A, 0)
#elif defined(EMBR_EXAMPLE_BOARD_RP2350_PICO2_ARM) ||                          \
    defined(EMBR_EXAMPLE_BOARD_RP2350_PICO2_RISCV)
#define EMBR_EXAMPLE_PIN_OUT  EMBR_HAL_PIN(3) /**< GP3 */
#define EMBR_EXAMPLE_PIN_IN   EMBR_HAL_PIN(2) /**< GP2 */
#define EMBR_EXAMPLE_PIN_PWM  EMBR_HAL_PIN(4) /**< GP4 */
/** @brief A pin that can turn the chip on again: GP5. */
#define EMBR_EXAMPLE_PIN_WAKE EMBR_HAL_PIN(5)
#elif defined(EMBR_EXAMPLE_BOARD_ESP32P4_PICO)
#define EMBR_EXAMPLE_PIN_OUT  EMBR_HAL_PIN(21) /**< GPIO21 */
#define EMBR_EXAMPLE_PIN_IN   EMBR_HAL_PIN(20) /**< GPIO20 */
#define EMBR_EXAMPLE_PIN_PWM  EMBR_HAL_PIN(22) /**< GPIO22 */
/** @brief A pin that can turn the chip on again: GPIO4. */
#define EMBR_EXAMPLE_PIN_WAKE EMBR_HAL_PIN(4)
#elif defined(EMBR_EXAMPLE_BOARD_ESP32S3_FEATHER)
#define EMBR_EXAMPLE_PIN_OUT  EMBR_HAL_PIN(6) /**< GPIO6 */
#define EMBR_EXAMPLE_PIN_IN   EMBR_HAL_PIN(5) /**< GPIO5 */
#define EMBR_EXAMPLE_PIN_PWM  EMBR_HAL_PIN(9) /**< GPIO9 */
/** @brief A pin that can turn the chip on again: GPIO10. */
#define EMBR_EXAMPLE_PIN_WAKE EMBR_HAL_PIN(10)
#else
#error "no such board"
#endif
