/**
 * @file sweep.h
 * @brief Runs a piece of code again and again with an interrupt one instruction later
 *        each time, until it has come at every instruction.
 *
 * Needs something that raises EMBR_EXAMPLE_PIN_IN a growing time after
 * EMBR_EXAMPLE_PIN_OUT went high, and leaves it high until that goes high again: in
 * Renode `EmbrIrqSweep.cs`, on a board a pulse
 * generator. An example adds `../support/sweep.c` to its sources.
 */

#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/gpio_irq.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/** @brief One piece of code, and what must hold whenever it was interrupted. */
typedef struct embrExampleSweep
{
    const char *pName;
    /** Before each round, without interrupts from the pin. NULL if there is nothing. */
    void (*prepare)(void);
    /** The code under test. */
    void (*run)(void);
    /** What the interrupt does. */
    void (*interrupt)(void);
    /** After each round, told if the callback ran: true if all is as it should be. */
    bool (*isSound)(bool bInterrupted);
    /**
     * For code that waits for the interrupt, and so always has it inside: how many rounds
     * to run. 0: until it comes too late.
     */
    uint32_t rounds;
} embrExampleSweep_t;

/** @brief What a sweep found. */
typedef struct embrExampleSweepResult
{
    uint32_t rounds;  /**< Rounds whose signal came inside the code. */
    uint32_t unsound; /**< Rounds after which something was wrong. */
} embrExampleSweepResult_t;

/* ==== Function Prototypes ================================================= */

/** @brief Opens the pins. Once, before any sweep. */
void embrExampleSweepInit(void);

/** @brief The pin whose interrupt it is, for code under test that needs it. */
embrHalGpioObj_t *embrExampleSweepPin(void);

/** @brief How the pin calls back, to enable it again after disabling it. */
const embrHalGpioIrqConfig_t *embrExampleSweepConfig(void);

/** @brief Sweeps the interrupt through the code, and prints the result. */
embrExampleSweepResult_t embrExampleSweepRun(const embrExampleSweep_t *pSweep);

#ifdef __cplusplus
}
#endif
