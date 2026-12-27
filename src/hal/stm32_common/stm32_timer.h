/**
 * @file stm32_timer.h
 * @brief The timers a chip has, for every driver built on one (PWM, quadrature,
 *        the tick).
 */

#pragma once

/* ==== Application Includes ================================================ */
#include "stm32_family.h"

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

/* ==== Type Definitions ==================================================== */

/** @brief One timer: its number in the reference manual, and what it hangs on. */
typedef struct stm32Timer
{
    uint8_t            id;
    TIM_TypeDef       *pInstance;
    volatile uint32_t *pClockEnable; /**< The RCC register that turns it on. */
    uint32_t           clockMask;    /**< Its bit there. */
    IRQn_Type          updateIrqn;
    bool               bApb2;    /**< On APB2, else on APB1. */
    bool               bEncoder; /**< Counts a quadrature signal. */
    bool               bPwm;     /**< Has output channels. */
} stm32Timer_t;

/* ==== Function Prototypes ================================================= */

/** @brief Timer @p id, or NULL if this chip has none. */
const stm32Timer_t *embrHalStm32TimerFind(uint8_t id);

/** @brief Turns the timer's clock on. */
void embrHalStm32TimerEnableClock(const stm32Timer_t *pTimer);

/** @brief What the timer counts at with a prescaler of 1, in Hz. */
uint32_t embrHalStm32TimerClockHz(const stm32Timer_t *pTimer);

/** @brief Stops the millisecond tick, for a sleep. With the chip's lock held. */
void embrHalStm32TickPause(void);

/** @brief Lets the tick go on, @p us later than it stopped. With the lock held. */
void embrHalStm32TickResume(uint64_t us);
