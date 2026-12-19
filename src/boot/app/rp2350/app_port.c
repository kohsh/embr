/**
 * @file app_port.c
 * @ingroup embr_boot_app_rp2350
 * @brief embrBootAppPort_t on RP2350 `hardware_flash`
 *        (`__no_inline_not_in_flash_func`) and `hardware_watchdog`.
 */

/* ==== Application Includes ================================================ */

#include <embr/boot/app/rp2350/app_port.h>

/* ==== System Includes ===================================================== */

#include <hardware/flash.h>
#include <hardware/regs/addressmap.h>
#include <hardware/sync.h>
#include <hardware/watchdog.h>
#include <pico/platform.h>

/* ==== Standard Library Includes =========================================== */

#include <stddef.h>
#include <string.h>

/* ==== Linker Symbols ====================================================== */

extern char __flash_binary_start[];

/* ==== Private Macros ====================================================== */

#define RP2350_FLASH_SIZE_BYTES (4UL * 1024UL * 1024UL)

/* ==== Private Function Implementations ==================================== */

static bool __no_inline_not_in_flash_func(portProgramSram)(
    uint32_t       flashOffset,
    const uint8_t *pPage
)
{
    uint8_t pageBuf[FLASH_PAGE_SIZE];
    for (size_t i = 0U; i < FLASH_PAGE_SIZE; ++i)
    {
        pageBuf[i] = pPage[i];
    }
    const uint32_t saved = save_and_disable_interrupts();
    flash_range_program(flashOffset, pageBuf, FLASH_PAGE_SIZE);
    restore_interrupts(saved);
    return true;
}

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
    if ((pData == NULL) || ((address & (FLASH_PAGE_SIZE - 1U)) != 0U) ||
        (len == 0U) || ((len & (FLASH_PAGE_SIZE - 1U)) != 0U) ||
        (address < (uintptr_t)XIP_BASE))
    {
        return false;
    }
    const uintptr_t flashOff = address - (uintptr_t)XIP_BASE;
    if ((flashOff >= RP2350_FLASH_SIZE_BYTES) ||
        (len > (RP2350_FLASH_SIZE_BYTES - flashOff)))
    {
        return false;
    }
    for (size_t off = 0U; off < len; off += FLASH_PAGE_SIZE)
    {
        if (!portProgramSram((uint32_t)(flashOff + off), &pData[off]))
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
    watchdog_update();
}

static void
portReset
(
    void *pCtx
)
{
    (void)pCtx;
    watchdog_reboot(0U, 0U, 0U);
    for (;;)
    {
        tight_loop_contents();
    }
}

static uintptr_t
portVectorTable
(
    void *pCtx
)
{
    (void)pCtx;
    return (uintptr_t)__flash_binary_start;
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
embrBootAppRp2350Port
(
    void
)
{
    return &kPort;
}
