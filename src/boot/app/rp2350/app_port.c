/**
 * @file app_port.c
 * @ingroup embr_boot_app_rp2350
 * @brief embrBootAppPort_t on RP2350 `hardware_flash`
 *        (by `flash_safe_execute()`) and `hardware_watchdog`.
 */

/* ==== Application Includes ================================================ */

#include <embr/boot/app/rp2350/app_port.h>

/* ==== System Includes ===================================================== */

#include <hardware/flash.h>
#include <hardware/regs/addressmap.h>
#include <hardware/watchdog.h>
#include <pico/error.h>
#include <pico/flash.h>
#include <pico/platform.h>

/* ==== Standard Library Includes =========================================== */

#include <stddef.h>
#include <string.h>

/* ==== Linker Symbols ====================================================== */

extern char __flash_binary_start[];

/* ==== Private Macros ====================================================== */

#define RP2350_FLASH_SIZE_BYTES (4UL * 1024UL * 1024UL)

/* How long the other core may take to get out of the flash. */
#define RP2350_OTHER_CORE_TIMEOUT_MS 100U

/* Where the bootloader leaves the watchdog timeout it armed, and its
 * complement (src/boot/port/rp2350/platform.c). */
#define RP2350_WDG_TIMEOUT_SCRATCH       1U
#define RP2350_WDG_TIMEOUT_CHECK_SCRATCH 2U

/* ==== Private Variables =================================================== */

static bool s_bWatchdogArmed = false;

/* ==== Private Function Implementations ==================================== */

/** @brief A page, and where it goes. */
typedef struct pageWrite
{
    uint32_t flashOffset;
    uint8_t  data[FLASH_PAGE_SIZE];
} pageWrite_t;

/** @brief With interrupts off, and the other core out of the flash. */
static void
portWritePage
(
    void *pArg
)
{
    const pageWrite_t *pWrite = (const pageWrite_t *)pArg;
    flash_range_program(pWrite->flashOffset, pWrite->data, FLASH_PAGE_SIZE);
}

static bool
portProgramPage
(
    uint32_t       flashOffset,
    const uint8_t *pPage
)
{
    /* A copy: the data may be in the flash itself. */
    pageWrite_t write = {.flashOffset = flashOffset};
    (void)memcpy(write.data, pPage, FLASH_PAGE_SIZE);
    return flash_safe_execute(
               portWritePage, &write, RP2350_OTHER_CORE_TIMEOUT_MS
           ) == PICO_OK;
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
        if (!portProgramPage((uint32_t)(flashOff + off), &pData[off]))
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
    /* watchdog_update() reloads the value watchdog_enable() computed in this
     * image, which is none until the app arms it: re-arm once with the
     * bootloader's timeout, so each feed reloads the full period. */
    if (!s_bWatchdogArmed)
    {
        s_bWatchdogArmed = true;
        const uint32_t timeoutMs =
            watchdog_hw->scratch[RP2350_WDG_TIMEOUT_SCRATCH];
        const uint32_t check =
            watchdog_hw->scratch[RP2350_WDG_TIMEOUT_CHECK_SCRATCH];
        if ((timeoutMs != 0U) && (check == ~timeoutMs))
        {
            watchdog_enable(timeoutMs, true);
            return;
        }
    }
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
