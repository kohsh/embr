/**
 * @file app_port.c
 * @ingroup embr_boot_app_stm32f4
 * @brief embrBootAppPort_t on the lite HAL's flash, watchdog and reset code.
 */

/* ==== Application Includes ================================================ */

#include <embr/boot/app/stm32f4/app_port.h>
#include <embr/lite/stm32f4/chip.h>
#include <embr/lite/stm32f4/flash.h>

/* ==== System Includes ===================================================== */

#include <stm32f4xx.h>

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
    if ((pData == NULL) || ((address & 3U) != 0U) || (len == 0U) ||
        ((len & 3U) != 0U))
    {
        return false;
    }
    for (size_t off = 0U; off < len; off += 4U)
    {
        const uint32_t word = (uint32_t)pData[off] |
                              ((uint32_t)pData[off + 1U] << 8U) |
                              ((uint32_t)pData[off + 2U] << 16U) |
                              ((uint32_t)pData[off + 3U] << 24U);
        if (!embrLiteFlashProgramWord((uint32_t)(address + off), word))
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
embrBootAppStm32f4Port
(
    void
)
{
    return &kPort;
}
