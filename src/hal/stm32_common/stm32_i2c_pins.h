/**
 * @file stm32_i2c_pins.h
 * @brief Shared STM32 I2C pin recovery (9-clock bus clear) and open-drain
 *        alternate-function routing for STM32F4 and STM32G4.
 */

#pragma once

/* ==== Application Includes ================================================ */
#include "stm32_family.h"

/* ==== Library Includes ==================================================== */
#include <embr/hal/pin.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>

/* ==== Function Prototypes ================================================= */

/**
 * @brief Recovers an I2C bus if SDA is held low (clocks SCL up to nine times
 *        and emits STOP), then configures SCL and SDA as open-drain alternate
 *        function pins.
 * @return False if either pin is invalid on this chip.
 */
bool embrHalStm32I2cPreparePins(
    embrHalPin_t pinScl,
    embrHalPin_t pinSda,
    bool         bPullUps
);
