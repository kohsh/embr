/**
 * @file clock.h
 * @ingroup embr_hal_stm32g4
 * @brief STM32G4-specific clock tree descriptor for
 *        #embrHalClockConfig_t::pBackendConfig.
 *
 * @defgroup embr_hal_stm32g4 HAL Backend: STM32G4 (C11 firmware)
 * @brief STM32G4 implementation of @ref embr_hal on STM32CubeG4.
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
 * @since hal_stm32g4 1.0.0
 */
typedef struct embrHalStm32G4ClockConfig
{
    /** Oscillator input divider M. */
    uint32_t pllM;
    /** PLL VCO multiplier N. */
    uint32_t pllN;
    /** PLL P divider (optional). */
    uint32_t pllP;
    /** PLL Q divider. */
    uint32_t pllQ;
    /** Main SYSCLK PLL R divider (2, 4, 6, or 8 on STM32G4). */
    uint32_t pllR;
    /** AHB prescaler (1, 2, 4, ...). */
    uint32_t ahbDiv;
    /** APB1 prescaler (1, 2, 4, 8, 16). */
    uint32_t apb1Div;
    /** APB2 prescaler (1, 2, 4, 8, 16). */
    uint32_t apb2Div;
    /** Flash read latency wait states. */
    uint32_t flashWaitStates;
    /** Core regulator voltage scale (1 = Range 1). */
    uint32_t voltageScale;
    /** True on STM32G4 to enable HSI48 + CRS for 48 MHz USB. */
    bool bUseHsi48Usb;
} embrHalStm32ClockConfig_t;

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_hal_stm32g4 */
