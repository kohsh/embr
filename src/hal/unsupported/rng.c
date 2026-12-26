/**
 * @file rng.c
 * @brief Shared fallback for chips without a hardware RNG.
 */

/* ==== Library Includes ==================================================== */
#include <embr/hal/rng.h>

/* ==== Public Function Implementations ===================================== */

embrHalStatus_t
embrHalRngFill
(
    void    *pOut,
    size_t   len,
    uint32_t timeoutMs
)
{
    (void)pOut;
    (void)len;
    (void)timeoutMs;
    return EMBR_HAL_UNSUPPORTED;
}
