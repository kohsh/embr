/**
 * @file adc_pins.h
 * @brief ESP32-P4 and ESP32-S3 pin-to-ADC-channel tables (ESP-IDF
 *        `soc/adc_channel.h`).
 *
 * Vendor-header-free so host unit tests exercise the exact lookup tables
 * compiled into `embr::hal_espidf`.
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

/* ==== Inline Lookups ====================================================== */

/**
 * @brief Maps @p pin on ESP32-P4 ADC @p unit (`1` = ADC1 GPIO16..23 ch 0..7,
 *        `2` = ADC2 GPIO49..54 ch 0..5).
 */
static inline bool
embrHalEsp32P4AdcPinToChannel(
    uint8_t      unit,
    embrHalPin_t pin,
    uint8_t     *pChannel
)
{
    if (!embrHalPinIsWired(pin) || pChannel == NULL)
    {
        return false;
    }
    const uint8_t gpio = embrHalPinNumber(pin);
    if (unit == 1U && gpio >= 16U && gpio <= 23U)
    {
        *pChannel = (uint8_t)(gpio - 16U);
        return true;
    }
    if (unit == 2U && gpio >= 49U && gpio <= 54U)
    {
        *pChannel = (uint8_t)(gpio - 49U);
        return true;
    }
    return false;
}

/**
 * @brief Maps @p pin on ESP32-S3 ADC @p unit (`1` = ADC1 GPIO1..10 ch 0..9,
 *        `2` = ADC2 GPIO11..20 ch 0..9).
 */
static inline bool
embrHalEsp32S3AdcPinToChannel(
    uint8_t      unit,
    embrHalPin_t pin,
    uint8_t     *pChannel
)
{
    if (!embrHalPinIsWired(pin) || pChannel == NULL)
    {
        return false;
    }
    const uint8_t gpio = embrHalPinNumber(pin);
    if (unit == 1U && gpio >= 1U && gpio <= 10U)
    {
        *pChannel = (uint8_t)(gpio - 1U);
        return true;
    }
    if (unit == 2U && gpio >= 11U && gpio <= 20U)
    {
        *pChannel = (uint8_t)(gpio - 11U);
        return true;
    }
    return false;
}

#ifdef __cplusplus
}
#endif
