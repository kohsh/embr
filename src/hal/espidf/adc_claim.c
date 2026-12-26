/**
 * @file adc_claim.c
 * @brief Who has the ADC.
 */

/* ==== Application Includes ================================================ */
#include "adc_claim.h"

/* ==== Library Includes ==================================================== */
#include <embr/hal/atomic.h>

/* ==== Static Variables ==================================================== */

static volatile uint32_t s_taken = 0U;

/* ==== Function Implementations ============================================ */

bool
embrHalEspIdfAdcClaim
(
    void
)
{
    return embrHalAtomicExchangeU32(&s_taken, 1U) == 0U;
}

void
embrHalEspIdfAdcRelease
(
    void
)
{
    embrHalAtomicStoreU32Rel(&s_taken, 0U);
}
