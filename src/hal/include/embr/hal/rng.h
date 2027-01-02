/**
 * @file rng.h
 * @brief Hardware true random number generator (RNG) HAL interface.
 *
 * Produces bytes strictly from the chip's hardware entropy peripheral; there
 * is never a software PRNG fallback. Chips without a hardware RNG (such as the
 * STM32F411), and host builds, return #EMBR_HAL_UNSUPPORTED for every call,
 * before looking at the arguments, so the answer says only that there is none.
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

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Fills @p pOut with @p len bytes from the chip's hardware RNG.
 *        From a task only.
 *
 * @param pOut      Destination buffer (must not be NULL).
 * @param len       Number of random bytes to generate (0 returns #EMBR_HAL_OK
 *                  on a chip with an RNG).
 * @param timeoutMs Maximum time to wait in milliseconds, or
 *                  #EMBR_HAL_WAIT_FOREVER.
 * @return #EMBR_HAL_OK on success, #EMBR_HAL_INVALID on bad arguments,
 *         #EMBR_HAL_BUSY if another task has the generator (with
 *         #EMBR_HAL_THREAD_SAFE this waits for it, up to @p timeoutMs), or on the ESP32s
 *         if the ADC is in use, whose noise it needs, #EMBR_HAL_TIMEOUT if the hardware did not produce @p len bytes
 *         within @p timeoutMs, #EMBR_HAL_ERROR if a hardware health error was
 *         detected (the backend recovers the peripheral before returning so
 *         the caller may retry), or #EMBR_HAL_UNSUPPORTED on chips without a
 *         hardware RNG, whatever the arguments.
 * @since hal 3.0.0
 */
embrHalStatus_t embrHalRngFill(void *pOut, size_t len, uint32_t timeoutMs);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_hal */
