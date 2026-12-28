/**
 * @file hal.c
 * @ingroup embr_boot_port_espidf
 * @brief Embr Boot's platform (#embrBootHal_t) on ESP-IDF SPI flash, in its
 *        2nd-stage bootloader and in apps (bootloader_support's flash API
 *        serves both).
 */

/* ==== Library Includes ==================================================== */
#include <embr/boot/contract/mailbox.h>
#include <embr/boot/port/espidf/hal.h>
#include <embr/boot/port/espidf/platform.h>

/* ==== System Includes ===================================================== */
#include <bootloader_flash_priv.h>

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Compile-Time Checks ================================================= */

_Static_assert(EMBR_LITE_RESET_POWER == EMBR_BOOT_RESET_POWER, "reset bits");
_Static_assert(EMBR_LITE_RESET_PIN == EMBR_BOOT_RESET_PIN, "reset bits");
_Static_assert(
    EMBR_LITE_RESET_SOFTWARE == EMBR_BOOT_RESET_SOFTWARE,
    "reset bits"
);
_Static_assert(
    EMBR_LITE_RESET_WATCHDOG == EMBR_BOOT_RESET_WATCHDOG,
    "reset bits"
);
_Static_assert(EMBR_LITE_RESET_LOCKUP == EMBR_BOOT_RESET_LOCKUP, "reset bits");
_Static_assert(
    EMBR_LITE_OPT_PORTABLE_PROT == EMBR_BOOT_OPT_PORTABLE_PROT,
    "option bytes"
);
_Static_assert(
    EMBR_LITE_OPT_PORTABLE_BOR == EMBR_BOOT_OPT_PORTABLE_BOR,
    "option bytes"
);

/* ==== Private Macros ====================================================== */

#define ESP_FLASH_SECTOR_SIZE 4096UL
#define ESP_FLASH_WORD        4UL

/* ==== Private Variables =================================================== */

static const embrBootBsp_t *s_pBsp = NULL;
static embrBootHal_t        s_hal;
static embrBootEraseState_t s_eraseState = EMBR_BOOT_ERASE_DONE;

/* ==== Private Function Implementations ==================================== */

static bool
s_inRange
(
    uint32_t start,
    uint32_t size,
    uint32_t address,
    size_t   len
)
{
    return (address >= start) && (len <= size) &&
           ((address - start) <= (size - len));
}

/** @brief The state sector's entry in the layout, or NULL. */
static const embrBootSector_t *
s_stateSector
(
    const embrBootLayout_t *pLayout
)
{
    if (pLayout->stateSectorIndex == UINT32_MAX)
    {
        return NULL;
    }
    for (uint32_t i = 0U; i < pLayout->sectorCount; ++i)
    {
        if (pLayout->pSectors[i].index == pLayout->stateSectorIndex)
        {
            return &pLayout->pSectors[i];
        }
    }
    return NULL;
}

static bool
s_isStateOrSlot
(
    const embrBootLayout_t *pLayout,
    uint32_t                address,
    size_t                  len
)
{
    if (s_inRange(pLayout->slotAddress, pLayout->slotSize, address, len))
    {
        return true;
    }
    const embrBootSector_t *pState = s_stateSector(pLayout);
    return (pState != NULL) &&
           s_inRange(pState->address, pState->size, address, len);
}

static void
s_halFlashRead
(
    void    *pCtx,
    uint32_t address,
    uint8_t *pOut,
    size_t   len
)
{
    (void)pCtx;
    if (!embrLiteChipFlashRead(address, pOut, len))
    {
        (void)memset(pOut, 0, len);
    }
}

static bool
s_halFlashProgram
(
    void          *pCtx,
    uint32_t       address,
    const uint8_t *pData,
    size_t         len
)
{
    (void)pCtx;
    return embrBootPortFlashProgram(s_pBsp->pLayout, address, pData, len);
}

static bool
s_halFlashEraseStart
(
    void    *pCtx,
    uint32_t eraseUnitIndex
)
{
    (void)pCtx;
    return embrBootPortFlashEraseStart(s_pBsp->pLayout, eraseUnitIndex);
}

static embrBootEraseState_t
s_halFlashErasePoll
(
    void *pCtx
)
{
    (void)pCtx;
    return s_eraseState;
}

static uint32_t
s_halFlashCrc
(
    void    *pCtx,
    uint32_t address,
    uint32_t len
)
{
    (void)pCtx;
    return embrLiteChipCrc(address, len);
}

static uint32_t
s_halNowMs
(
    void *pCtx
)
{
    (void)pCtx;
    return embrLiteClockNowMs();
}

static void
s_halWatchdogKick
(
    void *pCtx
)
{
    (void)pCtx;
    embrLiteChipWatchdogKick();
}

static bool
s_halButtonDown
(
    void *pCtx
)
{
    (void)pCtx;
    return embrLiteButtonDown(&s_pBsp->button);
}

static void
s_halTransportWrite
(
    void          *pCtx,
    const uint8_t *pData,
    size_t         len
)
{
    (void)pCtx;
#if defined(BOOTLOADER_BUILD)
    (void)pData;
    (void)len;
#else
    (void)embrLiteUsbWrite(pData, len);
#endif
}

static uint32_t
s_halOptionBytes
(
    void *pCtx
)
{
    (void)pCtx;
    return embrLiteChipOptionBytes();
}

static uint32_t
s_halWakeMarkRead
(
    void *pCtx
)
{
    (void)pCtx;
    return embrLiteChipKeptWord();
}

static void
s_halWakeMarkWrite
(
    void    *pCtx,
    uint32_t mark
)
{
    (void)pCtx;
    embrLiteChipKeepWord(mark);
}

/* ==== Public Function Implementations ===================================== */

const embrBootHal_t *
embrBootPortHal
(
    const embrBootBsp_t      *pBsp,
    embrBootEspidfDisplayFn_t display
)
{
    s_pBsp = pBsp;
    s_hal  = (embrBootHal_t){
        .pCtx            = NULL,
        .flashRead       = s_halFlashRead,
        .flashProgram    = s_halFlashProgram,
        .flashEraseStart = s_halFlashEraseStart,
        .flashErasePoll  = s_halFlashErasePoll,
        .flashCrc        = s_halFlashCrc,
        .nowMs           = s_halNowMs,
        .watchdogKick    = s_halWatchdogKick,
        .buttonDown      = s_halButtonDown,
        .transportWrite  = s_halTransportWrite,
        .display         = display,
        .optionBytes     = s_halOptionBytes,
        .wakeMarkRead    = s_halWakeMarkRead,
        .wakeMarkWrite   = s_halWakeMarkWrite,
    };
    return &s_hal;
}

bool
embrBootPortFlashProgram
(
    const embrBootLayout_t *pLayout,
    uint32_t                address,
    const uint8_t          *pData,
    size_t                  len
)
{
    if ((pLayout == NULL) || (pData == NULL) || (len == 0U) ||
        ((address & (ESP_FLASH_WORD - 1U)) != 0U) ||
        ((len & (ESP_FLASH_WORD - 1U)) != 0U) ||
        !s_isStateOrSlot(pLayout, address, len))
    {
        return false;
    }
    /* bootloader_flash_write() takes a non-const buffer: stage through RAM
     * (pData may sit in flash-mapped rodata). */
    uint8_t buf[256];
    for (size_t off = 0U; off < len; off += sizeof buf)
    {
        const size_t n = ((len - off) > sizeof buf) ? sizeof buf : (len - off);
        (void)memcpy(buf, &pData[off], n);
        if (bootloader_flash_write(address + (uint32_t)off, buf, n, false) !=
            ESP_OK)
        {
            return false;
        }
    }
    return true;
}

bool
embrBootPortFlashEraseStart
(
    const embrBootLayout_t *pLayout,
    uint32_t                sectorIndex
)
{
    s_eraseState = EMBR_BOOT_ERASE_ERROR;
    if (pLayout == NULL)
    {
        return false;
    }
    const embrBootSector_t *pSector = NULL;
    const embrBootSector_t *pState  = s_stateSector(pLayout);
    if ((pState != NULL) && (sectorIndex == pLayout->stateSectorIndex))
    {
        pSector = pState;
    }
    else
    {
        for (uint32_t i = pLayout->slotFirstSector; i < pLayout->sectorCount;
             ++i)
        {
            if (pLayout->pSectors[i].index == sectorIndex)
            {
                pSector = &pLayout->pSectors[i];
                break;
            }
        }
    }
    if ((pSector == NULL) || (pSector->size != ESP_FLASH_SECTOR_SIZE) ||
        ((pSector->address % ESP_FLASH_SECTOR_SIZE) != 0U))
    {
        return false;
    }
    if (bootloader_flash_erase_sector(
            pSector->address / ESP_FLASH_SECTOR_SIZE
        ) != ESP_OK)
    {
        return false;
    }
    s_eraseState = EMBR_BOOT_ERASE_DONE;
    return true;
}
