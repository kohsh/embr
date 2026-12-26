/**
 * @file pins.h
 * @brief I2C bus unit and pins for the `i2c` example on each reference board.
 */

#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/pin.h>

#if defined(EMBR_EXAMPLE_BOARD_STM32F411CE_BLACKPILL)
#include <embr/hal/stm32/pin.h>
#define EXAMPLE_I2C_UNIT       1U
#define EXAMPLE_I2C_PIN_SCL    EMBR_HAL_STM32_PIN_AF(B, 6, 4)
#define EXAMPLE_I2C_PIN_SDA    EMBR_HAL_STM32_PIN_AF(B, 7, 4)
#define EXAMPLE_I2C_STM32_IRQS 1
#define EXAMPLE_I2C_EV_HANDLER I2C1_EV_IRQHandler
#define EXAMPLE_I2C_ER_HANDLER I2C1_ER_IRQHandler
#elif defined(EMBR_EXAMPLE_BOARD_STM32G474CE_WEACT)
#include <embr/hal/stm32/pin.h>
#define EXAMPLE_I2C_UNIT       1U
#define EXAMPLE_I2C_PIN_SCL    EMBR_HAL_STM32_PIN_AF(B, 8, 4)
#define EXAMPLE_I2C_PIN_SDA    EMBR_HAL_STM32_PIN_AF(B, 9, 4)
#define EXAMPLE_I2C_STM32_IRQS 1
#define EXAMPLE_I2C_EV_HANDLER I2C1_EV_IRQHandler
#define EXAMPLE_I2C_ER_HANDLER I2C1_ER_IRQHandler
#elif defined(EMBR_EXAMPLE_BOARD_RP2350_PICO2_ARM) ||                          \
    defined(EMBR_EXAMPLE_BOARD_RP2350_PICO2_RISCV)
#define EXAMPLE_I2C_UNIT    0U
#define EXAMPLE_I2C_PIN_SCL EMBR_HAL_PIN(5)
#define EXAMPLE_I2C_PIN_SDA EMBR_HAL_PIN(4)
#elif defined(EMBR_EXAMPLE_BOARD_ESP32P4_PICO)
#define EXAMPLE_I2C_UNIT    0U
#define EXAMPLE_I2C_PIN_SCL EMBR_HAL_PIN(8)
#define EXAMPLE_I2C_PIN_SDA EMBR_HAL_PIN(7)
#elif defined(EMBR_EXAMPLE_BOARD_ESP32S3_FEATHER)
#define EXAMPLE_I2C_UNIT    0U
#define EXAMPLE_I2C_PIN_SCL EMBR_HAL_PIN(4)
#define EXAMPLE_I2C_PIN_SDA EMBR_HAL_PIN(3)
#else
#error "no I2C pin mapping for this example board"
#endif
