/**
 * @file stm32_adc_pins.h
 * @brief STM32F411 pin-to-ADC-channel table (DS10314 Table 8 / RM0383 §11.3.3).
 *
 * Vendor-header-free so host unit tests exercise the exact lookup table
 * compiled into `embr::hal_stm32f4`.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/pin.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Inline Lookup ======================================================= */

/**
 * @brief Maps @p pin on STM32F411 ADC @p unit (`1` for ADC1) to its channel
 *        number (`0..15`). Returns false if the unit or pin has no ADC input.
 */
static inline bool
embrHalStm32F4AdcPinToChannel(
    uint8_t      unit,
    embrHalPin_t pin,
    uint8_t     *pChannel
)
{
    if (unit != 1U || !embrHalPinIsWired(pin) || pChannel == NULL)
    {
        return false;
    }
    const uint8_t port = embrHalPinPort(pin);
    const uint8_t num  = embrHalPinNumber(pin);
    // Port A = 0, Port B = 1, Port C = 2 (matches EMBR_HAL_STM32_PORT_*).
    if (port == 0U && num <= 7U)
    {
        *pChannel = num;
        return true;
    }
    if (port == 1U && num <= 1U)
    {
        *pChannel = (uint8_t)(8U + num);
        return true;
    }
    if (port == 2U && num <= 5U)
    {
        *pChannel = (uint8_t)(10U + num);
        return true;
    }
    return false;
}

#ifdef __cplusplus
}
#endif
