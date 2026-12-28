/**
 * @file stm32_chip.c
 * @brief Why an STM32 started, its number, and resetting it.
 */

/* ==== Application Includes ================================================ */
#include "stm32_family.h"
#include "stm32_power_family.h"

/* ==== Library Includes ==================================================== */
#include <embr/hal/system.h>

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Constants =========================================================== */

#define UNIQUE_ID_BYTES 12U

#define RESET_FLAGS 0xFE000000U /**< All in RCC_CSR, on both families. */

/* ==== Static Variables ==================================================== */

static embrHalResetCause_t s_cause   = EMBR_HAL_RESET_UNKNOWN;
static bool                s_bCaused = false;

/* ==== Function Implementations ============================================ */

embrHalResetCause_t
embrHalSystemResetCause
(
    void
)
{
    if (!s_bCaused)
    {
        // The chip adds each reset's flag to the ones before: clear them, or a
        // later reset looks like this one. A power-on sets the pin's flag, too.
        const uint32_t flags = RCC->CSR;
        const bool     bWoke =
            embrHalStm32TakeStandbyWake((flags & RESET_FLAGS) == 0U);
        if ((flags & (RCC_CSR_IWDGRSTF | RCC_CSR_WWDGRSTF)) != 0U &&
            (flags & EMBR_HAL_STM32_RESET_POWER) == 0U)
        {
            s_cause = EMBR_HAL_RESET_WATCHDOG;
        }
        else if (bWoke)
        {
            s_cause = EMBR_HAL_RESET_WAKE; // It counts as a power reset, too
        }
        else if ((flags & EMBR_HAL_STM32_RESET_POWER) != 0U)
        {
            s_cause = EMBR_HAL_RESET_POWER;
        }
        else if ((flags & RCC_CSR_SFTRSTF) != 0U)
        {
            s_cause = EMBR_HAL_RESET_SOFTWARE;
        }
        else if ((flags & RCC_CSR_PINRSTF) != 0U)
        {
            s_cause = EMBR_HAL_RESET_PIN;
        }
        SET_BIT(RCC->CSR, RCC_CSR_RMVF);
        s_bCaused = true;
    }
    return s_cause;
}

_Noreturn void
embrHalSystemReset
(
    void
)
{
    NVIC_SystemReset();
}

size_t
embrHalSystemUniqueId
(
    uint8_t *pOut,
    size_t   len
)
{
    if (pOut == NULL)
    {
        return 0U;
    }
    const size_t count = (len < UNIQUE_ID_BYTES) ? len : UNIQUE_ID_BYTES;
    (void)memcpy(pOut, (const void *)UID_BASE, count);
    return count;
}
