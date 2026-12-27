/**
 * @file stm32_adc.h
 * @brief What each STM32 family does in its own way in `stm32_adc.c`: the ADC's
 *        registers have the same tasks in both, and other places.
 */

#pragma once

/* ==== Application Includes ================================================ */
#include "stm32_family.h"

/* ==== Library Includes ==================================================== */
#include <embr/hal/pin.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ==== Type Definitions ==================================================== */

/** @brief One of the chip's ADCs. */
typedef struct stm32AdcUnit
{
    ADC_TypeDef *pRegs;
    IRQn_Type    irqn;
    uint32_t     dmaRequest;
} stm32AdcUnit_t;

/** @brief How conversions run. */
typedef enum stm32AdcRun
{
    STM32_ADC_POLL = 0U, /**< The sequence once, watched by the program. */
    STM32_ADC_IRQ,       /**< Over and over, an interrupt for each value. */
    STM32_ADC_DMA,       /**< Over and over, each value by DMA. */
} stm32AdcRun_t;

/* ==== Constants =========================================================== */

/** @brief The eight sample times, in half cycles of the ADC's clock, ascending. */
extern const uint16_t embrHalStm32AdcSampleHalfCycles[8];

/* ==== Function Prototypes ================================================= */

/** @brief ADC number @p unit; false if there is none. */
bool embrHalStm32AdcFind(uint8_t unit, stm32AdcUnit_t *pUnit);

/** @brief The channel of @p pin on ADC @p unit; false if it has none there. */
bool embrHalStm32AdcChannel(uint8_t unit, embrHalPin_t pin, uint8_t *pChannel);

/** @brief Clock, calibration, and ready to start. The ADC's clock in Hz, 0 on failure. */
uint32_t embrHalStm32AdcOpen(ADC_TypeDef *pRegs);

/** @brief Gives @p channel sample time number @p code. */
void
embrHalStm32AdcSetSampling(ADC_TypeDef *pRegs, uint8_t channel, uint8_t code);

/** @brief Stops, forgets old values, and converts @p count channels in this order. */
void embrHalStm32AdcStart(
    ADC_TypeDef   *pRegs,
    const uint8_t *pChannels,
    uint8_t        count,
    stm32AdcRun_t  run
);

/** @brief Stops now: no value of what ran before comes after this. */
void embrHalStm32AdcStop(ADC_TypeDef *pRegs);

/** @brief True if a value is there, or got lost because nobody took the one before. */
bool embrHalStm32AdcHasValue(const ADC_TypeDef *pRegs);

/** @brief True if a value got lost. */
bool embrHalStm32AdcOverrun(const ADC_TypeDef *pRegs);
