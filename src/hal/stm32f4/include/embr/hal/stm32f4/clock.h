/**
 * @file clock.h
 * @ingroup embr_hal_stm32f4
 * @brief STM32F4-specific clock tree descriptor for
 *        #embrHalClockConfig_t::pBackendConfig.
 *
 * @defgroup embr_hal_stm32f4 HAL Backend: STM32F4 (C11 firmware)
 * @brief STM32F4 implementation of @ref embr_hal on STM32CubeF4.
 * @{
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/**
 * @brief STM32-specific PLL and bus clock tree parameters passed via
 *        #embrHalClockConfig_t::pBackendConfig.
 * @since hal_stm32f4 2.0.0
 */
typedef struct embrHalStm32ClockConfig
{
    /** Oscillator input divider M. */
    uint32_t pllM;
    /** PLL VCO multiplier N. */
    uint32_t pllN;
    /** Main SYSCLK divider P (2, 4, 6, or 8). */
    uint32_t pllP;
    /** USB 48 MHz divider Q. */
    uint32_t pllQ;
    /** Main PLL R divider (used on STM32G4; 0 on STM32F4). */
    uint32_t pllR;
    /** AHB prescaler (1, 2, 4, ...). */
    uint32_t ahbDiv;
    /** APB1 prescaler (1, 2, 4, 8, 16). */
    uint32_t apb1Div;
    /** APB2 prescaler (1, 2, 4, 8, 16). */
    uint32_t apb2Div;
    /** Flash read latency wait states. */
    uint32_t flashWaitStates;
    /** Core regulator voltage scale (1, 2, or 3). */
    uint32_t voltageScale;
    /** True on STM32G4 to enable HSI48 + CRS for 48 MHz USB. */
    bool bUseHsi48Usb;
} embrHalStm32ClockConfig_t;

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_hal_stm32f4 */
