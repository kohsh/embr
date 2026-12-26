/**
 * @file i2c_timing.h
 * @brief Portable I2C timing calculations for STM32F4 (CCR/TRISE) and STM32G4
 *        (TIMINGR), host-tested against the I2C specification (UM10204).
 *
 * Guarantees the resulting SCL frequency never exceeds `maxHz` and that both
 * SCL low and SCL high times meet the I2C bus specification minimums for
 * Standard (100 kHz), Fast (400 kHz), and (on STM32G4) Fast-mode Plus (1 MHz).
 *
 * @addtogroup embr_hal
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/i2c.h>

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
 * @brief STM32F4 I2C timing register values (RM0383 §18.6.2, §18.6.8, §18.6.9).
 * @since hal 3.0.0
 */
typedef struct embrHalI2cStm32F4Timing
{
    /** `I2C_CR2.FREQ` field: APB1 clock in MHz (2..50). */
    uint8_t freqMHz;
    /** Full `I2C_CCR` register value (F/S, DUTY, and 12-bit CCR). */
    uint16_t ccr;
    /** `I2C_TRISE` register value (1..63). */
    uint8_t trise;
    /** Actual resulting SCL frequency in Hz (never exceeds `maxHz`). */
    uint32_t actualHz;
} embrHalI2cStm32F4Timing_t;

/**
 * @brief STM32G4 `I2C_TIMINGR` value and resulting SCL frequency (RM0440 §37.4.9).
 * @since hal 3.0.0
 */
typedef struct embrHalI2cStm32G4Timing
{
    /** Packed `I2C_TIMINGR` register value. */
    uint32_t timingr;
    /** Actual resulting SCL frequency in Hz (never exceeds `maxHz`). */
    uint32_t actualHz;
} embrHalI2cStm32G4Timing_t;

/* ==== Inline Functions ==================================================== */

/**
 * @brief Ceiling integer division `(num + den - 1) / den` in 64 bits.
 * @since hal 3.0.0
 */
static inline uint64_t
embrHalI2cCeilDivU64(
    uint64_t num,
    uint64_t den
)
{
    return (num + den - 1U) / den;
}

/**
 * @brief Computes STM32F4 `CR2.FREQ`, `CCR`, and `TRISE` for @p pclk1Hz and
 *        @p maxHz (RM0383 §18.6.2, §18.6.8, §18.6.9).
 *
 * Supports Standard mode (up to 100 kHz) and Fast mode (up to 400 kHz).
 * Guarantees `actualHz <= maxHz`, `tLOW >= 4700 ns` / `tHIGH >= 4000 ns` in
 * Standard mode, and `tLOW >= 1300 ns` / `tHIGH >= 600 ns` in Fast mode.
 *
 * @return True on success; false if out of range or unattainable.
 * @since hal 3.0.0
 */
static inline bool
embrHalI2cComputeStm32F4Timing(
    uint32_t                   pclk1Hz,
    uint32_t                   maxHz,
    embrHalI2cStm32F4Timing_t *pOut
)
{
    if (pOut == NULL || maxHz == 0U || maxHz > EMBR_HAL_I2C_FAST_MAX_HZ)
    {
        return false;
    }

    const uint32_t freqMHz = pclk1Hz / 1000000U;
    const bool     bFast   = maxHz > EMBR_HAL_I2C_STD_MAX_HZ;
    if (freqMHz < (bFast ? 4U : 2U) || freqMHz > 50U)
    {
        return false;
    }

    if (!bFast)
    {
        // Standard mode: T_low = T_high = CCR / pclk1Hz, T_scl = 2 * CCR / pclk1Hz.
        const uint64_t ccrFreq =
            embrHalI2cCeilDivU64((uint64_t)pclk1Hz, 2ULL * (uint64_t)maxHz);
        const uint64_t ccrLow =
            embrHalI2cCeilDivU64(4700ULL * (uint64_t)pclk1Hz, 1000000000ULL);
        uint64_t ccr = (ccrFreq > ccrLow) ? ccrFreq : ccrLow;
        if (ccr < 4U)
        {
            ccr = 4U;
        }
        if (ccr > 0x0FFFU)
        {
            return false;
        }
        const uint32_t trise = freqMHz + 1U;
        if (trise > 0x3FU)
        {
            return false;
        }
        pOut->freqMHz  = (uint8_t)freqMHz;
        pOut->ccr      = (uint16_t)ccr;
        pOut->trise    = (uint8_t)trise;
        pOut->actualHz = (uint32_t)((uint64_t)pclk1Hz / (2ULL * ccr));
        return true;
    }

    // Fast mode: compare DUTY=0 (T_low:T_high = 2:1) and DUTY=1 (16:9).
    const uint64_t minLowTicks =
        embrHalI2cCeilDivU64(1300ULL * (uint64_t)pclk1Hz, 1000000000ULL);
    const uint64_t minHighTicks =
        embrHalI2cCeilDivU64(600ULL * (uint64_t)pclk1Hz, 1000000000ULL);

    uint32_t bestHz  = 0U;
    uint16_t bestCcr = 0U;

    // Candidate 0: DUTY=0 -> T_low = 2*CCR, T_high = 1*CCR, T_scl = 3*CCR.
    {
        const uint64_t cFreq =
            embrHalI2cCeilDivU64((uint64_t)pclk1Hz, 3ULL * (uint64_t)maxHz);
        const uint64_t cLow  = embrHalI2cCeilDivU64(minLowTicks, 2ULL);
        const uint64_t cHigh = minHighTicks;
        uint64_t       ccr   = cFreq;
        if (cLow > ccr)
        {
            ccr = cLow;
        }
        if (cHigh > ccr)
        {
            ccr = cHigh;
        }
        if (ccr < 1U)
        {
            ccr = 1U;
        }
        if (ccr <= 0x0FFFU)
        {
            const uint32_t hz = (uint32_t)((uint64_t)pclk1Hz / (3ULL * ccr));
            if (hz > bestHz && hz <= maxHz)
            {
                bestHz  = hz;
                bestCcr = (uint16_t)(0x8000U | ccr);
            }
        }
    }

    // Candidate 1: DUTY=1 -> T_low = 16*CCR, T_high = 9*CCR, T_scl = 25*CCR.
    {
        const uint64_t cFreq =
            embrHalI2cCeilDivU64((uint64_t)pclk1Hz, 25ULL * (uint64_t)maxHz);
        const uint64_t cLow  = embrHalI2cCeilDivU64(minLowTicks, 16ULL);
        const uint64_t cHigh = embrHalI2cCeilDivU64(minHighTicks, 9ULL);
        uint64_t       ccr   = cFreq;
        if (cLow > ccr)
        {
            ccr = cLow;
        }
        if (cHigh > ccr)
        {
            ccr = cHigh;
        }
        if (ccr < 1U)
        {
            ccr = 1U;
        }
        if (ccr <= 0x0FFFU)
        {
            const uint32_t hz = (uint32_t)((uint64_t)pclk1Hz / (25ULL * ccr));
            if (hz > bestHz && hz <= maxHz)
            {
                bestHz  = hz;
                bestCcr = (uint16_t)(0xC000U | ccr);
            }
        }
    }

    if (bestHz == 0U)
    {
        return false;
    }

    const uint32_t trise = ((300U * freqMHz) / 1000U) + 1U;
    if (trise > 0x3FU)
    {
        return false;
    }
    pOut->freqMHz  = (uint8_t)freqMHz;
    pOut->ccr      = bestCcr;
    pOut->trise    = (uint8_t)trise;
    pOut->actualHz = bestHz;
    return true;
}

/**
 * @brief Computes STM32G4 `I2C_TIMINGR` for @p i2cClkHz and @p maxHz
 *        (RM0440 §37.4.9, §37.7.5).
 *
 * Supports Standard (up to 100 kHz), Fast (up to 400 kHz), and Fast-mode Plus
 * (up to 1 MHz). Guarantees `actualHz <= maxHz`, `tLOW >= tLOW,min`,
 * `tHIGH >= tHIGH,min`, and `tSCLDEL >= tR,max + tSU;DAT,min` per UM10204.
 *
 * @return True on success; false if out of range or unattainable.
 * @since hal 3.0.0
 */
static inline bool
embrHalI2cComputeStm32G4Timing(
    uint32_t                   i2cClkHz,
    uint32_t                   maxHz,
    embrHalI2cStm32G4Timing_t *pOut
)
{
    if (pOut == NULL || i2cClkHz == 0U || maxHz == 0U ||
        maxHz > EMBR_HAL_I2C_FAST_PLUS_MAX_HZ)
    {
        return false;
    }

    // I2C specification (UM10204 Table 11) limits in nanoseconds.
    uint64_t tLowMinNs  = 4700ULL;
    uint64_t tHighMinNs = 4000ULL;
    uint64_t tSclDelNs  = 1250ULL; // t_r_max (1000) + t_SU;DAT_min (250)
    if (maxHz > EMBR_HAL_I2C_FAST_MAX_HZ)
    {
        tLowMinNs  = 500ULL;
        tHighMinNs = 260ULL;
        tSclDelNs  = 170ULL; // t_r_max (120) + t_SU;DAT_min (50)
    }
    else if (maxHz > EMBR_HAL_I2C_STD_MAX_HZ)
    {
        tLowMinNs  = 1300ULL;
        tHighMinNs = 600ULL;
        tSclDelNs  = 400ULL; // t_r_max (300) + t_SU;DAT_min (100)
    }

    bool     bFound      = false;
    uint32_t bestHz      = 0U;
    uint32_t bestTimingr = 0U;

    for (uint32_t presc = 0U; presc <= 15U; ++presc)
    {
        const uint64_t div     = (uint64_t)presc + 1ULL;
        const uint64_t denomHz = div * (uint64_t)maxHz;
        const uint64_t totalNeed =
            embrHalI2cCeilDivU64((uint64_t)i2cClkHz, denomHz);
        if (totalNeed < 2ULL || totalNeed > 512ULL)
        {
            continue;
        }

        const uint64_t scldelTicks = embrHalI2cCeilDivU64(
            tSclDelNs * (uint64_t)i2cClkHz, div * 1000000000ULL
        );
        if (scldelTicks == 0ULL || scldelTicks > 16ULL)
        {
            continue;
        }

        uint64_t lowTicks = embrHalI2cCeilDivU64(
            tLowMinNs * (uint64_t)i2cClkHz, div * 1000000000ULL
        );
        uint64_t highTicks = embrHalI2cCeilDivU64(
            tHighMinNs * (uint64_t)i2cClkHz, div * 1000000000ULL
        );
        if (lowTicks < 1ULL)
        {
            lowTicks = 1ULL;
        }
        if (highTicks < 1ULL)
        {
            highTicks = 1ULL;
        }
        if (lowTicks > 256ULL || highTicks > 256ULL)
        {
            continue;
        }

        if (lowTicks + highTicks < totalNeed)
        {
            const uint64_t extra = totalNeed - (lowTicks + highTicks);
            // Distribute slack roughly in proportion to tLowMin:tHighMin.
            uint64_t addLow  = (extra * tLowMinNs) / (tLowMinNs + tHighMinNs);
            uint64_t addHigh = extra - addLow;
            if (lowTicks + addLow > 256ULL)
            {
                const uint64_t spill  = (lowTicks + addLow) - 256ULL;
                addLow               -= spill;
                addHigh              += spill;
            }
            if (highTicks + addHigh > 256ULL)
            {
                const uint64_t spill  = (highTicks + addHigh) - 256ULL;
                addHigh              -= spill;
                addLow               += spill;
            }
            lowTicks  += addLow;
            highTicks += addHigh;
        }
        if (lowTicks > 256ULL || highTicks > 256ULL)
        {
            continue;
        }

        // Actual SCL frequency neglecting sync/filter overhead (upper bound).
        const uint64_t periodTicks = (lowTicks + highTicks) * div;
        const uint32_t actualHz = (uint32_t)((uint64_t)i2cClkHz / periodTicks);
        if (actualHz == 0U || actualHz > maxHz)
        {
            continue;
        }

        const uint32_t scldel = (uint32_t)(scldelTicks - 1ULL);
        // Keep SDADEL small and non-negative (tHD;DAT_min is 0 ns).
        const uint32_t sdadel  = (scldel >= 2U) ? 2U : scldel;
        const uint32_t sclh    = (uint32_t)(highTicks - 1ULL);
        const uint32_t scll    = (uint32_t)(lowTicks - 1ULL);
        const uint32_t timingr = (presc << 28U) | (scldel << 20U) |
                                 (sdadel << 16U) | (sclh << 8U) | scll;
        if (!bFound || actualHz > bestHz)
        {
            bFound      = true;
            bestHz      = actualHz;
            bestTimingr = timingr;
        }
    }

    if (!bFound)
    {
        return false;
    }
    pOut->timingr  = bestTimingr;
    pOut->actualHz = bestHz;
    return true;
}

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_hal */
