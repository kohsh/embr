/**
 * @file pin.h
 * @ingroup embr_lite_stm32f4
 * @brief GPIO set-up for the port's modules (private to the port): a pin's
 *        port number picks its register block and its clock-enable bit.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/lite/stm32f4/types.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

/* ==== Public Function Declarations ======================================== */

/** @brief The pin's GPIO register block. */
GPIO_TypeDef *embrLitePinGpio(embrLitePin_t pin);

/** @brief A push-pull output, high speed, starting at @p bHigh. */
void embrLitePinOutput(embrLitePin_t pin, bool bHigh);

/** @brief An alternate function @p af, very high speed, no pull. */
void embrLitePinAlternate(embrLitePin_t pin, uint8_t af);

/** @brief An input, pulled up (@p bPullUp) or down. */
void embrLitePinInput(embrLitePin_t pin, bool bPullUp);

/** @brief Back to its reset state: input, no pull. */
void embrLitePinRelease(embrLitePin_t pin);

/** @brief Drives an output pin. */
void embrLitePinWrite(embrLitePin_t pin, bool bHigh);

/** @brief Reads a pin's level. */
bool embrLitePinRead(embrLitePin_t pin);
