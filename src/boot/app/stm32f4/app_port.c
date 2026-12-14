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
portProgramWord
(
    void     *pCtx,
    uintptr_t address,
    uint32_t  value
)
{
    (void)pCtx;
    return embrLiteFlashProgramWord((uint32_t)address, value);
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
    .pfnProgramWord  = portProgramWord,
    .pfnWatchdogKick = portWatchdogKick,
    .pfnReset        = portReset,
    .pfnVectorTable  = portVectorTable,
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
