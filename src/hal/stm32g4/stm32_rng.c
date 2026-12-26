/**
 * @file stm32_rng.c
 * @brief STM32G474 hardware RNG HAL implementation (RM0440 §31).
 */

/* ==== Application Includes ================================================ */
#include "stm32_family.h"

/* ==== Library Includes ==================================================== */
#include <embr/hal/atomic.h>
#include <embr/hal/lock.h>
#include <embr/hal/rng.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ==== Constants =========================================================== */

/** @brief Fault status and interrupt bits in RNG_SR (RM0440 §31.6.2). */
#define RNG_FAULT_MASK                                                         \
    (RNG_SR_SEIS | RNG_SR_SECS | RNG_SR_CEIS | RNG_SR_CECS)

/** @brief Bounded wait while waiting for HSI48 or recovery to settle. */
#define RNG_SETUP_TIMEOUT_MS (50U)

/* ==== Static Variables ==================================================== */

static bool               s_bReady = false;
static embrHalRngHealth_t s_health;
#if EMBR_HAL_THREAD_SAFE
static embrHalLock_t     s_lock;
static volatile uint32_t s_lockReady = 0U;
#endif

/* ==== Forward Declarations ================================================ */

static uint32_t        s_nowMs(void);
static bool            s_rngInit(void);
static void            s_rngRecover(void);
static embrHalStatus_t s_rngNextWord(
    void     *pCtx,
    uint32_t *pWord,
    uint32_t  remainingMs
);

/* ==== Public Function Implementations ===================================== */

embrHalStatus_t
embrHalRngFill
(
    void    *pOut,
    size_t   len,
    uint32_t timeoutMs
)
{
    if (pOut == NULL)
    {
        return EMBR_HAL_INVALID;
    }
    if (len == 0U)
    {
        return EMBR_HAL_OK;
    }

#if EMBR_HAL_THREAD_SAFE
    if (embrHalAtomicLoadU32Acq(&s_lockReady) == 0U)
    {
        __disable_irq();
        if (s_lockReady == 0U)
        {
            embrHalLockInit(&s_lock);
            embrHalAtomicStoreU32Rel(&s_lockReady, 1U);
        }
        __enable_irq();
    }
    if (!embrHalLockTake(&s_lock, timeoutMs))
    {
        return EMBR_HAL_BUSY;
    }
#endif

    embrHalStatus_t status = EMBR_HAL_OK;
    if (!s_bReady && !s_rngInit())
    {
        status = EMBR_HAL_ERROR;
    }
    else
    {
        status = embrHalRngFillFromWords(
            pOut, len, timeoutMs, &s_health, s_rngNextWord, NULL, s_nowMs
        );
        if (status == EMBR_HAL_ERROR)
        {
            // Ensure recovery ran even if the continuous health check tripped.
            s_rngRecover();
        }
    }

#if EMBR_HAL_THREAD_SAFE
    embrHalLockGive(&s_lock);
#endif
    return status;
}

/* ==== Static Function Implementations ===================================== */

static uint32_t
s_nowMs
(
    void
)
{
    return HAL_GetTick();
}

static bool
s_rngInit
(
    void
)
{
    // RM0440 §31.3.1: RNG needs the 48 MHz kernel clock (HSI48 on CLK48SEL=0).
    SET_BIT(RCC->CRRCR, RCC_CRRCR_HSI48ON);
    const uint32_t startMs = HAL_GetTick();
    while ((RCC->CRRCR & RCC_CRRCR_HSI48RDY) == 0U)
    {
        if ((HAL_GetTick() - startMs) >= RNG_SETUP_TIMEOUT_MS)
        {
            return false;
        }
    }
    MODIFY_REG(RCC->CCIPR, RCC_CCIPR_CLK48SEL, 0U);

    __HAL_RCC_RNG_CLK_ENABLE();
    (void)READ_BIT(RCC->AHB2ENR, RCC_AHB2ENR_RNGEN);

    // Clear latched errors (rc_w0) and enable RNG with clock error detection on.
    RNG->CR = 0U;
    RNG->SR = ~(RNG_SR_SEIS | RNG_SR_CEIS);
    RNG->CR = RNG_CR_RNGEN;

    embrHalRngHealthReset(&s_health);
    s_bReady = true;
    return true;
}

static void
s_rngRecover
(
    void
)
{
    // RM0440 §31.3.7: clear SEIS/CEIS (write 0), cycle RNGEN, wait for SECS/CECS=0.
    RNG->SR = ~(RNG_SR_SEIS | RNG_SR_CEIS);
    CLEAR_BIT(RNG->CR, RNG_CR_RNGEN);
    SET_BIT(RCC->CRRCR, RCC_CRRCR_HSI48ON);
    SET_BIT(RNG->CR, RNG_CR_RNGEN);

    const uint32_t startMs = HAL_GetTick();
    while ((RNG->SR & (RNG_SR_SECS | RNG_SR_CECS)) != 0U)
    {
        if ((HAL_GetTick() - startMs) >= RNG_SETUP_TIMEOUT_MS)
        {
            break;
        }
    }
    RNG->SR = ~(RNG_SR_SEIS | RNG_SR_CEIS);
    embrHalRngHealthReset(&s_health);
}

static embrHalStatus_t
s_rngNextWord
(
    void     *pCtx,
    uint32_t *pWord,
    uint32_t  remainingMs
)
{
    (void)pCtx;
    const uint32_t startMs = HAL_GetTick();

    while (true)
    {
        const uint32_t sr = RNG->SR;
        if ((sr & RNG_FAULT_MASK) != 0U)
        {
            s_rngRecover();
            return EMBR_HAL_ERROR;
        }
        if ((sr & RNG_SR_DRDY) != 0U)
        {
            const uint32_t word = RNG->DR;
            if ((RNG->SR & RNG_FAULT_MASK) != 0U)
            {
                s_rngRecover();
                return EMBR_HAL_ERROR;
            }
            *pWord = word;
            return EMBR_HAL_OK;
        }
        if (remainingMs != EMBR_HAL_WAIT_FOREVER &&
            (HAL_GetTick() - startMs) >= remainingMs)
        {
            return EMBR_HAL_TIMEOUT;
        }
    }
}
