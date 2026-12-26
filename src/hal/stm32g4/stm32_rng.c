/**
 * @file stm32_rng.c
 * @brief STM32G474 hardware RNG HAL implementation (RM0440 §31).
 */

/* ==== Application Includes ================================================ */
#include "../rng/rng_source.h"

/* ==== Library Includes ==================================================== */
#include "stm32_family.h"
#include <embr/hal/system.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ==== Constants =========================================================== */

/** @brief Fault status and interrupt bits in RNG_SR (RM0440 §31.6.2). */
#define RNG_FAULT_MASK (RNG_SR_SEIS | RNG_SR_SECS | RNG_SR_CEIS | RNG_SR_CECS)

/** @brief Bounded wait while waiting for HSI48 or recovery to settle. */
#define RNG_SETUP_TIMEOUT_MS (50U)

/* ==== Forward Declarations ================================================ */

static embrHalStatus_t s_start(void);
static embrHalStatus_t s_word(uint32_t *pWord, uint32_t withinMs);

/* ==== Constants the Shared Code Uses ====================================== */

const embrHalRngPort_t embrHalChipRngPort = {
    .start = s_start,
    .word  = s_word,
    .nowMs = embrHalSystemGetTickMs,
};

/* ==== Static Function Implementations ===================================== */

/** @brief The clock and the generator, from any state (RM0440 31.3.1, 31.3.7). */
static embrHalStatus_t
s_start
(
    void
)
{
    // It needs a 48 MHz clock: HSI48, with CLK48SEL = 0.
    SET_BIT(RCC->CRRCR, RCC_CRRCR_HSI48ON);
    const uint32_t startMs = HAL_GetTick();
    while ((RCC->CRRCR & RCC_CRRCR_HSI48RDY) == 0U)
    {
        if ((HAL_GetTick() - startMs) >= RNG_SETUP_TIMEOUT_MS)
        {
            return EMBR_HAL_ERROR;
        }
    }
    MODIFY_REG(RCC->CCIPR, RCC_CCIPR_CLK48SEL, 0U);
    __HAL_RCC_RNG_CLK_ENABLE();
    (void)READ_BIT(RCC->AHB2ENR, RCC_AHB2ENR_RNGEN);

    // Off and on again, with the latched errors cleared, ends an error.
    RNG->CR = 0U;
    RNG->SR = ~(RNG_SR_SEIS | RNG_SR_CEIS);
    RNG->CR = RNG_CR_RNGEN;
    return EMBR_HAL_OK;
}

static embrHalStatus_t
s_word
(
    uint32_t *pWord,
    uint32_t  withinMs
)
{
    const uint32_t startMs = HAL_GetTick();
    for (;;)
    {
        const uint32_t status = RNG->SR;
        if ((status & RNG_FAULT_MASK) != 0U)
        {
            return EMBR_HAL_ERROR;
        }
        if ((status & RNG_SR_DRDY) != 0U)
        {
            *pWord = RNG->DR;
            // An error may have come with this very word.
            return (RNG->SR & RNG_FAULT_MASK) != 0U ? EMBR_HAL_ERROR
                                                    : EMBR_HAL_OK;
        }
        if (withinMs != EMBR_HAL_WAIT_FOREVER &&
            (HAL_GetTick() - startMs) > withinMs)
        {
            return EMBR_HAL_TIMEOUT;
        }
    }
}
