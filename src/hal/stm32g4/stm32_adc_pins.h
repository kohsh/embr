/**
 * @file stm32_adc_pins.h
 * @brief STM32G474 pin-to-ADC-channel table (DS12288 Table 12 / RM0440 §21.3.3).
 *
 * Vendor-header-free so host unit tests exercise the exact lookup table
 * compiled into `embr::hal_stm32g4`.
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

/* ==== Types =============================================================== */

typedef struct embrHalStm32G4AdcPinEntry
{
    uint8_t unit;
    uint8_t port;
    uint8_t num;
    uint8_t channel;
} embrHalStm32G4AdcPinEntry_t;

/* ==== Inline Lookup ======================================================= */

/**
 * @brief Maps @p pin on STM32G474 ADC @p unit (`1` for ADC1, `2` for ADC2) to
 *        its channel number (`1..17`). Returns false if not wired to that ADC.
 */
static inline bool
embrHalStm32G4AdcPinToChannel(
    uint8_t      unit,
    embrHalPin_t pin,
    uint8_t     *pChannel
)
{
    // Ports: A=0, B=1, C=2, F=5 (matches EMBR_HAL_STM32_PORT_*).
    static const embrHalStm32G4AdcPinEntry_t kMap[] = {
        /* ADC1 */
        {1U, 0U, 0U, 1U},   /* PA0  -> ADC1_IN1  */
        {1U, 0U, 1U, 2U},   /* PA1  -> ADC1_IN2  */
        {1U, 0U, 2U, 3U},   /* PA2  -> ADC1_IN3  */
        {1U, 0U, 3U, 4U},   /* PA3  -> ADC1_IN4  */
        {1U, 1U, 14U, 5U},  /* PB14 -> ADC1_IN5  */
        {1U, 2U, 0U, 6U},   /* PC0  -> ADC1_IN6  */
        {1U, 2U, 1U, 7U},   /* PC1  -> ADC1_IN7  */
        {1U, 2U, 2U, 8U},   /* PC2  -> ADC1_IN8  */
        {1U, 2U, 3U, 9U},   /* PC3  -> ADC1_IN9  */
        {1U, 5U, 0U, 10U},  /* PF0  -> ADC1_IN10 */
        {1U, 1U, 12U, 11U}, /* PB12 -> ADC1_IN11 */
        {1U, 1U, 1U, 12U},  /* PB1  -> ADC1_IN12 */
        {1U, 1U, 11U, 14U}, /* PB11 -> ADC1_IN14 */
        {1U, 1U, 0U, 15U},  /* PB0  -> ADC1_IN15 */
        /* ADC2 */
        {2U, 0U, 0U, 1U},   /* PA0  -> ADC2_IN1  */
        {2U, 0U, 1U, 2U},   /* PA1  -> ADC2_IN2  */
        {2U, 0U, 6U, 3U},   /* PA6  -> ADC2_IN3  */
        {2U, 0U, 7U, 4U},   /* PA7  -> ADC2_IN4  */
        {2U, 2U, 4U, 5U},   /* PC4  -> ADC2_IN5  */
        {2U, 2U, 0U, 6U},   /* PC0  -> ADC2_IN6  */
        {2U, 2U, 1U, 7U},   /* PC1  -> ADC2_IN7  */
        {2U, 2U, 2U, 8U},   /* PC2  -> ADC2_IN8  */
        {2U, 2U, 3U, 9U},   /* PC3  -> ADC2_IN9  */
        {2U, 5U, 1U, 10U},  /* PF1  -> ADC2_IN10 */
        {2U, 2U, 5U, 11U},  /* PC5  -> ADC2_IN11 */
        {2U, 1U, 2U, 12U},  /* PB2  -> ADC2_IN12 */
        {2U, 0U, 5U, 13U},  /* PA5  -> ADC2_IN13 */
        {2U, 1U, 11U, 14U}, /* PB11 -> ADC2_IN14 */
        {2U, 1U, 15U, 15U}, /* PB15 -> ADC2_IN15 */
        {2U, 0U, 4U, 17U},  /* PA4  -> ADC2_IN17 */
    };

    if (!embrHalPinIsWired(pin) || pChannel == NULL)
    {
        return false;
    }
    const uint8_t port = embrHalPinPort(pin);
    const uint8_t num  = embrHalPinNumber(pin);
    for (size_t i = 0U; i < (sizeof kMap / sizeof kMap[0]); ++i)
    {
        if (kMap[i].unit == unit && kMap[i].port == port && kMap[i].num == num)
        {
            *pChannel = kMap[i].channel;
            return true;
        }
    }
    return false;
}

#ifdef __cplusplus
}
#endif
