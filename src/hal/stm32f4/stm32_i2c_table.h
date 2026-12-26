/**
 * @file stm32_i2c_table.h
 * @brief STM32F4 I2C peripheral table (RM0383 §18). Separate from
 *        `stm32_family.h` to avoid merge conflicts across peripheral branches.
 */

#pragma once

/* ==== System Includes ===================================================== */
#include <stm32f4xx_hal.h>

/* ==== Standard Library Includes =========================================== */
#include <stdint.h>

/* ==== Internal Types ====================================================== */

/** @brief One STM32F4 I2C controller and its RCC/NVIC bindings. */
typedef struct stm32F4I2cPort
{
    uint8_t            unit;
    I2C_TypeDef       *pInstance;
    volatile uint32_t *pClockEnable;
    volatile uint32_t *pClockReset;
    uint32_t           clockMask;
    IRQn_Type          evIrqn;
    IRQn_Type          erIrqn;
} stm32F4I2cPort_t;

/* ==== Constants =========================================================== */

/* clang-format off */
#define EMBR_HAL_STM32F4_I2CS                                                                                             \
    {1U, I2C1, &RCC->APB1ENR, &RCC->APB1RSTR, RCC_APB1ENR_I2C1EN, I2C1_EV_IRQn, I2C1_ER_IRQn},                            \
    {2U, I2C2, &RCC->APB1ENR, &RCC->APB1RSTR, RCC_APB1ENR_I2C2EN, I2C2_EV_IRQn, I2C2_ER_IRQn},                            \
    {3U, I2C3, &RCC->APB1ENR, &RCC->APB1RSTR, RCC_APB1ENR_I2C3EN, I2C3_EV_IRQn, I2C3_ER_IRQn},
/* clang-format on */
