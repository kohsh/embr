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

/** @brief The pin's GPIO register block. @since lite_stm32f4 1.0.0 */
GPIO_TypeDef *embrLitePinGpio(embrLitePin_t pin);

/**
 * @brief A push-pull output, high speed, starting at @p bHigh.
 * @since lite_stm32f4 1.0.0
 */
void embrLitePinOutput(embrLitePin_t pin, bool bHigh);

/**
 * @brief An alternate function @p af, very high speed, no pull.
 * @since lite_stm32f4 1.0.0
 */
void embrLitePinAlternate(embrLitePin_t pin, uint8_t af);

/**
 * @brief An input, pulled up (@p bPullUp) or down.
 * @since lite_stm32f4 1.0.0
 */
void embrLitePinInput(embrLitePin_t pin, bool bPullUp);

/** @brief Back to its reset state: input, no pull. @since lite_stm32f4 1.0.0 */
void embrLitePinRelease(embrLitePin_t pin);

/** @brief Drives an output pin. @since lite_stm32f4 1.0.0 */
void embrLitePinWrite(embrLitePin_t pin, bool bHigh);

/** @brief Reads a pin's level. @since lite_stm32f4 1.0.0 */
bool embrLitePinRead(embrLitePin_t pin);
