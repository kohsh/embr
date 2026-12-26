/**
 * @file rng.h
 * @brief Hardware true random number generator (RNG) HAL interface.
 *
 * Produces bytes strictly from the chip's hardware entropy peripheral; there
 * is never a software PRNG fallback. Chips without a hardware RNG (such as the
 * STM32F411) return #EMBR_HAL_UNSUPPORTED.
 *
 * Hardware health errors (STM32G4 seed and clock errors, RP2350 TRNG
 * autocorrelation/CRNGT/von Neumann errors, and continuous stuck-output
 * checks) are reported as #EMBR_HAL_ERROR after the backend resets and
 * re-enables the peripheral so a subsequent call can succeed. On any error or
 * timeout, @p pOut is cleared before returning.
 *
 * **ESP32-P4 and ESP32-S3 entropy note:** On Espressif chips the hardware RNG
 * produces truly random numbers only while a physical noise source feeds it
 * (Wi-Fi/Bluetooth RF on chips that have them, or the SAR ADC / internal
 * oscillator noise source). The ESP-IDF backend enables the SAR ADC entropy
 * source on first use and on recovery; if the application later reconfigures
 * the SAR ADC without RF enabled, true randomness is no longer guaranteed.
 *
 * @addtogroup embr_hal
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/lock.h>
#include <embr/hal/status.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/**
 * @brief Portable FIPS 140-2 continuous RNG health test state.
 *
 * Rejects consecutive identical 32-bit words from the hardware generator so a
 * stuck output register is caught even on hardware without dedicated fault
 * status flags.
 *
 * @since hal 3.0.0
 */
typedef struct embrHalRngHealth
{
    bool     bHasPrev;
    uint32_t prevWord;
} embrHalRngHealth_t;

/**
 * @brief Backend word-provider callback used by embrHalRngFillFromWords().
 *
 * @param pCtx        Backend context.
 * @param pWord       Receives one 32-bit random word on #EMBR_HAL_OK.
 * @param remainingMs Remaining timeout budget in milliseconds, or
 *                    #EMBR_HAL_WAIT_FOREVER.
 * @return #EMBR_HAL_OK, #EMBR_HAL_TIMEOUT, or #EMBR_HAL_ERROR (after backend
 *         recovery).
 * @since hal 3.0.0
 */
typedef embrHalStatus_t (*embrHalRngNextWordFn_t)(
    void     *pCtx,
    uint32_t *pWord,
    uint32_t  remainingMs
);

/** @brief Monotonic millisecond clock callback for portable timeout math. @since hal 3.0.0 */
typedef uint32_t (*embrHalRngNowMsFn_t)(void);

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Fills @p pOut with @p len bytes from the chip's hardware RNG.
 *        From a task only.
 *
 * @param pOut      Destination buffer (must not be NULL).
 * @param len       Number of random bytes to generate (0 returns #EMBR_HAL_OK).
 * @param timeoutMs Maximum time to wait in milliseconds, or
 *                  #EMBR_HAL_WAIT_FOREVER.
 * @return #EMBR_HAL_OK on success, #EMBR_HAL_INVALID on bad arguments,
 *         #EMBR_HAL_BUSY if the thread-safety lock could not be acquired in
 *         time, #EMBR_HAL_TIMEOUT if the hardware did not produce @p len bytes
 *         within @p timeoutMs, #EMBR_HAL_ERROR if a hardware health error was
 *         detected (the backend recovers the peripheral before returning so
 *         the caller may retry), or #EMBR_HAL_UNSUPPORTED on chips without a
 *         hardware RNG.
 * @since hal 3.0.0
 */
embrHalStatus_t embrHalRngFill(void *pOut, size_t len, uint32_t timeoutMs);

/* ==== Portable Shared Helpers (For Backends & Host Tests) ================= */

/** @brief Resets continuous health-test history (call after hardware recovery). @since hal 3.0.0 */
static inline void
embrHalRngHealthReset(
    embrHalRngHealth_t *pHealth
)
{
    if (pHealth != NULL)
    {
        pHealth->bHasPrev = false;
        pHealth->prevWord = 0U;
    }
}

/**
 * @brief Checks @p word against the previous hardware output.
 * @return False if @p word repeats the previous word (stuck generator).
 * @since hal 3.0.0
 */
static inline bool
embrHalRngHealthCheck(
    embrHalRngHealth_t *pHealth,
    uint32_t            word
)
{
    if (pHealth == NULL)
    {
        return false;
    }
    if (pHealth->bHasPrev && word == pHealth->prevWord)
    {
        pHealth->bHasPrev = false;
        pHealth->prevWord = 0U;
        return false;
    }
    pHealth->prevWord = word;
    pHealth->bHasPrev = true;
    return true;
}

/**
 * @brief Portable fill loop shared by RNG backends and host unit tests.
 *
 * Pulls 32-bit words via @p nextWord, runs embrHalRngHealthCheck(), unpacks
 * little-endian bytes into @p pOut, enforces @p timeoutMs via @p nowMs, and
 * clears @p pOut on any failure so partial or compromised bytes are not left
 * behind.
 *
 * @since hal 3.0.0
 */
static inline embrHalStatus_t
embrHalRngFillFromWords(
    void                  *pOut,
    size_t                 len,
    uint32_t               timeoutMs,
    embrHalRngHealth_t    *pHealth,
    embrHalRngNextWordFn_t nextWord,
    void                  *pCtx,
    embrHalRngNowMsFn_t    nowMs
)
{
    if (pOut == NULL || pHealth == NULL || nextWord == NULL || nowMs == NULL)
    {
        return EMBR_HAL_INVALID;
    }
    if (len == 0U)
    {
        return EMBR_HAL_OK;
    }

    uint8_t       *pDst    = (uint8_t *)pOut;
    const uint32_t startMs = nowMs();
    size_t         filled  = 0U;

    while (filled < len)
    {
        uint32_t remainingMs = EMBR_HAL_WAIT_FOREVER;
        if (timeoutMs != EMBR_HAL_WAIT_FOREVER)
        {
            const uint32_t elapsed = nowMs() - startMs;
            if (elapsed >= timeoutMs)
            {
                for (size_t i = 0U; i < filled; ++i)
                {
                    pDst[i] = 0U;
                }
                return EMBR_HAL_TIMEOUT;
            }
            remainingMs = timeoutMs - elapsed;
        }

        uint32_t              word   = 0U;
        const embrHalStatus_t status = nextWord(pCtx, &word, remainingMs);
        if (status != EMBR_HAL_OK)
        {
            if (status == EMBR_HAL_ERROR)
            {
                embrHalRngHealthReset(pHealth);
            }
            for (size_t i = 0U; i < filled; ++i)
            {
                pDst[i] = 0U;
            }
            return status;
        }

        if (!embrHalRngHealthCheck(pHealth, word))
        {
            for (size_t i = 0U; i < filled; ++i)
            {
                pDst[i] = 0U;
            }
            return EMBR_HAL_ERROR;
        }

        const size_t chunk = ((len - filled) < 4U) ? (len - filled) : 4U;
        for (size_t b = 0U; b < chunk; ++b)
        {
            pDst[filled + b] = (uint8_t)((word >> (b * 8U)) & 0xFFU);
        }
        filled += chunk;
    }

    return EMBR_HAL_OK;
}

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_hal */
