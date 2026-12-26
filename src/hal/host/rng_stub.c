/**
 * @file rng_stub.c
 * @brief Host-build stub for `embr/hal/rng.h`.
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
