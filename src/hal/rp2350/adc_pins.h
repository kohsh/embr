/**
 * @file adc_pins.h
 * @brief RP2350A (Pico 2) pin-to-ADC-channel table (RP2350 Datasheet §12.4.1).
 *
 * Vendor-header-free so host unit tests exercise the exact lookup table
 * compiled into `embr::hal_rp2350`.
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
 * @brief Maps @p pin on RP2350A ADC unit `0` (GP26..GP29) to channel `0..3`.
 *        Returns false for any other unit or pin.
 */
static inline bool
embrHalRp2350AdcPinToChannel(
    uint8_t      unit,
    embrHalPin_t pin,
    uint8_t     *pChannel
)
{
    if (unit != 0U || !embrHalPinIsWired(pin) || pChannel == NULL)
    {
        return false;
    }
    const uint8_t gpio = embrHalPinNumber(pin);
    if (gpio >= 26U && gpio <= 29U)
    {
        *pChannel = (uint8_t)(gpio - 26U);
        return true;
    }
    return false;
}

#ifdef __cplusplus
}
#endif
