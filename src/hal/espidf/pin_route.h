/**
 * @file pin_route.h
 * @brief The pull and drive strength of a pin that an ESP-IDF driver has already
 *        connected to its peripheral.
 */

#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/gpio.h>

/* ==== System Includes ===================================================== */
#include <hal/gpio_types.h>

/* ==== Function Prototypes ================================================= */

/** @brief The pin's number. */
gpio_num_t embrHalEspIdfGpioPin(const embrHalGpioObj_t *pObj);

/** @brief True if @p pin is one the chip has. */
bool embrHalEspIdfPinIsValid(embrHalPin_t pin);

/** @brief Sets the pin's pull and drive strength; false if there is no such pin. */
bool embrHalEspIdfPinTune(
    embrHalPin_t       pin,
    embrHalGpioPull_t  pull,
    embrHalGpioSpeed_t speed
);
