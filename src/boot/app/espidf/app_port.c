/**
 * @file app_port.c
 * @ingroup embr_boot_app_espidf
 * @brief #embrBootAppPort_t on ESP-IDF: bootloader_support flash, the RTC
 *        watchdog, esp_restart(), and fault recording on panics (the link
 *        wraps esp_panic_handler()).
 */

/* ==== Application Includes ================================================ */
#include <embr/boot/app/espidf/app_port.h>
#include <embr/boot/port/espidf/handoff.h>

/* ==== System Includes ===================================================== */
#include <bootloader_common.h>
#include <bootloader_flash_priv.h>
#include <esp_ota_ops.h>
#include <esp_private/panic_internal.h>
#include <esp_system.h>
#include <hal/wdt_hal.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Forward Declarations ================================================ */

void __real_esp_panic_handler(panic_info_t *pInfo);
void __wrap_esp_panic_handler(panic_info_t *pInfo);

/* ==== Private Variables =================================================== */

static embrBootInfoBlock_t s_infoBlock;

/* ==== Private Function Implementations ==================================== */

static bool
s_portProgram
(
    void          *pCtx,
    uintptr_t      address,
    const uint8_t *pData,
    size_t         len
)
{
    (void)pCtx;
    if ((pData == NULL) || (len == 0U) || ((address & 3U) != 0U) ||
        ((len & 3U) != 0U))
    {
        return false;
    }
    uint8_t buf[256];
    for (size_t off = 0U; off < len; off += sizeof buf)
    {
        const size_t n = ((len - off) > sizeof buf) ? sizeof buf : (len - off);
        (void)memcpy(buf, &pData[off], n);
        if (bootloader_flash_write((size_t)(address + off), buf, n, false) !=
            ESP_OK)
        {
            return false;
        }
    }
    return true;
}

static bool
s_portRead
(
    void     *pCtx,
    uintptr_t address,
    uint8_t  *pOut,
    size_t    len
)
{
    (void)pCtx;
    return bootloader_flash_read((size_t)address, pOut, len, false) == ESP_OK;
}

static void
s_portWatchdogKick
(
    void *pCtx
)
{
    (void)pCtx;
    wdt_hal_context_t rwdt = RWDT_HAL_CONTEXT_DEFAULT();
    wdt_hal_write_protect_disable(&rwdt);
    wdt_hal_feed(&rwdt);
    wdt_hal_write_protect_enable(&rwdt);
}

static void
s_portReset
(
    void *pCtx
)
{
    (void)pCtx;
    esp_restart();
}

static uintptr_t
s_portVectorTable
(
    void *pCtx
)
{
    (void)pCtx;
    const esp_partition_t *pRunning = esp_ota_get_running_partition();
    return (pRunning != NULL) ? (uintptr_t)pRunning->address : 0U;
}

/* ==== Private Constants =================================================== */

static const embrBootAppPort_t kPort = {
    .pfnProgram      = s_portProgram,
    .pfnRead         = s_portRead,
    .pfnWatchdogKick = s_portWatchdogKick,
    .pfnReset        = s_portReset,
    .pfnVectorTable  = s_portVectorTable,
    .pfnOnConfirm    = NULL,
    .pCtx            = NULL,
};

/* ==== Public Function Implementations ===================================== */

const embrBootAppPort_t *
embrBootAppEspidfPort
(
    void
)
{
    return &kPort;
}

embrBootMailbox_t *
embrBootAppEspidfMailbox
(
    void
)
{
    return &embrBootEspidfHandoff()->mailbox;
}

const embrBootInfoBlock_t *
embrBootAppEspidfInfoBlock
(
    uint32_t address
)
{
    if (bootloader_flash_read(
            address, &s_infoBlock, sizeof s_infoBlock, false
        ) != ESP_OK)
    {
        (void)memset(&s_infoBlock, 0, sizeof s_infoBlock);
    }
    return &s_infoBlock;
}

/**
 * @brief Records the panic in the mailbox (the bootloader counts crash
 *        loops), then lets ESP-IDF's panic handler run.
 */
void
__wrap_esp_panic_handler
(
    panic_info_t *pInfo
)
{
    embrBootMailbox_t *pMailbox = embrBootAppEspidfMailbox();
    if (!embrBootMailboxIsValid(pMailbox))
    {
        embrBootMailboxReset(pMailbox);
    }
    const uint32_t fault =
        (pInfo != NULL) ? (uint32_t)(uintptr_t)pInfo->addr : 0U;
    pMailbox->faultRecorded = 1U;
    pMailbox->lastFault     = (fault != 0U) ? fault : 1U;
    embrBootMailboxSeal(pMailbox);
    __real_esp_panic_handler(pInfo);
}
