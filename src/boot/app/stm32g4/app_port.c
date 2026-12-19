/**
 * @file app_port.c
 * @ingroup embr_boot_app_stm32g4
 * @brief embrBootAppPort_t on the STM32G4 lite HAL's double-word flash,
 *        watchdog and reset code.
 */

/* ==== Application Includes ================================================ */

#include <embr/boot/app/stm32g4/app_port.h>
#include <embr/lite/stm32g4/chip.h>
#include <embr/lite/stm32g4/flash.h>

/* ==== System Includes ===================================================== */

#include <stm32g4xx.h>

/* ==== Standard Library Includes =========================================== */

#include <stddef.h>

/* ==== Private Function Implementations ==================================== */

static bool
portProgram
(
    void          *pCtx,
    uintptr_t      address,
    const uint8_t *pData,
    size_t         len
)
{
    (void)pCtx;
    if ((pData == NULL) || ((address & 7U) != 0U) || (len == 0U) ||
        ((len & 7U) != 0U))
    {
        return false;
    }
    for (size_t off = 0U; off < len; off += 8U)
    {
        const uint64_t lo = (uint64_t)pData[off] |
                            ((uint64_t)pData[off + 1U] << 8U) |
                            ((uint64_t)pData[off + 2U] << 16U) |
                            ((uint64_t)pData[off + 3U] << 24U);
        const uint64_t hi = (uint64_t)pData[off + 4U] |
                            ((uint64_t)pData[off + 5U] << 8U) |
                            ((uint64_t)pData[off + 6U] << 16U) |
                            ((uint64_t)pData[off + 7U] << 24U);
        if (!embrLiteFlashProgramDoubleWord(
                (uint32_t)(address + off), lo | (hi << 32U)
            ))
        {
            return false;
        }
    }
    return true;
}

static void
portWatchdogKick
(
    void *pCtx
)
{
    (void)pCtx;
    embrLiteChipWatchdogKick();
}

static void
portReset
(
    void *pCtx
)
{
    (void)pCtx;
    embrLiteChipReset();
}

static uintptr_t
portVectorTable
(
    void *pCtx
)
{
    (void)pCtx;
    return (uintptr_t)SCB->VTOR;
}

/* ==== Private Variables =================================================== */

static const embrBootAppPort_t kPort = {
    .pfnProgram      = portProgram,
    .pfnRead         = NULL,
    .pfnWatchdogKick = portWatchdogKick,
    .pfnReset        = portReset,
    .pfnVectorTable  = portVectorTable,
    .pfnOnConfirm    = NULL,
    .pCtx            = NULL,
};

/* ==== Public Function Implementations ===================================== */

const embrBootAppPort_t *
embrBootAppStm32g4Port
(
    void
)
{
    return &kPort;
}
