/**
 * @file stm32_pin.h
 * @brief Turning an `embrHalPin_t` into a port and a bit, and giving a pin to a
 *        peripheral.
 */

#pragma once

/* ==== Application Includes ================================================ */
#include "stm32_family.h"

/* ==== Library Includes ==================================================== */
#include <embr/hal/gpio.h>

/* ==== Function Prototypes ================================================= */

/** @brief The pin's number, and in @p pPort its port, A being 0. */
uint32_t embrHalStm32GpioLine(const embrHalGpioObj_t *pObj, uint32_t *pPort);

/**
 * @brief The registers of @p pin's port, with the port's clock on.
 * @return NULL if the chip has no such pin.
 */
GPIO_TypeDef *embrHalStm32PinOpen(embrHalPin_t pin, uint16_t *pMask);

/**
 * @brief Gives @p pin to the peripheral its alternate function names.
 * @return False if the chip has no such pin.
 */
bool embrHalStm32PinRoute(
    embrHalPin_t       pin,
    embrHalGpioPull_t  pull,
    embrHalGpioSpeed_t speed
);
