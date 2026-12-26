/**
 * @file pin_route.h
 * @brief Giving a pin to one of the RP2350's peripherals.
 */

#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/gpio.h>
#include <hardware/gpio.h>

/* ==== Function Prototypes ================================================= */

/** @brief The pin's number. */
uint32_t embrHalRp2350GpioPin(const embrHalGpioObj_t *pObj);

/** @brief True if @p pin is one the chip has. */
bool embrHalRp2350PinIsValid(embrHalPin_t pin);

/** @brief Gives @p pin to @p function; false if the chip has no such pin. */
bool embrHalRp2350PinRoute(
    embrHalPin_t      pin,
    gpio_function_t   function,
    embrHalGpioPull_t pull
);
