/**
 * @file stm32_i2c_table.h
 * @brief STM32G4 I2C peripheral table (RM0440 §37). Separate from
 *        `stm32_family.h` to avoid merge conflicts across peripheral branches.
 */

#pragma once

/* ==== System Includes ===================================================== */
#include <stm32g4xx_hal.h>

/* ==== Standard Library Includes =========================================== */
#include <stdint.h>

/* ==== Internal Types ====================================================== */

/** @brief One STM32G4 I2C controller and its RCC/SYSCFG/NVIC bindings. */
typedef struct stm32G4I2cPort
{
    uint8_t            unit;
    I2C_TypeDef       *pInstance;
    volatile uint32_t *pClockEnable;
    volatile uint32_t *pClockReset;
    uint32_t           clockMask;
    uint32_t           fmpMask;
    IRQn_Type          evIrqn;
    IRQn_Type          erIrqn;
} stm32G4I2cPort_t;

/* ==== Constants =========================================================== */

/* clang-format off */
#define EMBR_HAL_STM32G4_I2CS                                                                                                                            \
    {1U, I2C1, &RCC->APB1ENR1, &RCC->APB1RSTR1, RCC_APB1ENR1_I2C1EN, SYSCFG_CFGR1_I2C1_FMP, I2C1_EV_IRQn, I2C1_ER_IRQn},                                 \
    {2U, I2C2, &RCC->APB1ENR1, &RCC->APB1RSTR1, RCC_APB1ENR1_I2C2EN, SYSCFG_CFGR1_I2C2_FMP, I2C2_EV_IRQn, I2C2_ER_IRQn},                                 \
    {3U, I2C3, &RCC->APB1ENR1, &RCC->APB1RSTR1, RCC_APB1ENR1_I2C3EN, SYSCFG_CFGR1_I2C3_FMP, I2C3_EV_IRQn, I2C3_ER_IRQn},                                 \
    {4U, I2C4, &RCC->APB1ENR2, &RCC->APB1RSTR2, RCC_APB1ENR2_I2C4EN, SYSCFG_CFGR1_I2C4_FMP, I2C4_EV_IRQn, I2C4_ER_IRQn},
/* clang-format on */
