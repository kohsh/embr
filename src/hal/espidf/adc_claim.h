/**
 * @file adc_claim.h
 * @brief The ADC has one user at a time: `adc.h`, or random numbers, whose noise comes
 *        from it.
 */

#pragma once

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>

/* ==== Function Prototypes ================================================= */

/** @brief Takes the ADC; false if it is in use. Any context. */
bool embrHalEspIdfAdcClaim(void);

/** @brief Gives it back. */
void embrHalEspIdfAdcRelease(void);
