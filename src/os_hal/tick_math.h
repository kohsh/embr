/**
 * @file tick_math.h
 * @brief The kernel's tick by the HAL's clock, for the sleeps in which it stands still.
 */

#pragma once

/* ==== Standard Library Includes =========================================== */
#include <stdint.h>

/* ==== Type Definitions ==================================================== */

/** @brief A tick whose moment is known. All others follow from it, so that nothing adds up. */
typedef struct embrOsHalTickOrigin
{
    uint64_t us;
    uint32_t tick;
    uint32_t hz;
} embrOsHalTickOrigin_t;

/* ==== Inline Functions ==================================================== */

/** @brief How many ticks after the origin the last one was, at @p us. */
static inline uint64_t
embrOsHalTicksAt(
    const embrOsHalTickOrigin_t *pOrigin,
    uint64_t                     us
)
{
    return us <= pOrigin->us ? 0U
                             : ((us - pOrigin->us) * pOrigin->hz) / 1000000U;
}

/** @brief The moment of the tick that comes @p ticks after the origin, rounded up. */
static inline uint64_t
embrOsHalTickUs(
    const embrOsHalTickOrigin_t *pOrigin,
    uint64_t                     ticks
)
{
    return pOrigin->us +
           (((ticks * 1000000U) + pOrigin->hz - 1U) / pOrigin->hz);
}
