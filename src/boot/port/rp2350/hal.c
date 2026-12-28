/**
 * @file hal.c
 * @ingroup embr_boot_port_rp2350
 * @brief Embr Boot's platform (#embrBootHal_t) on RP2350 with SRAM-resident
 *        (`__not_in_flash_func`) QSPI flash erase and page programming.
 */

/* ==== Library Includes ==================================================== */
#include <embr/boot/contract/mailbox.h>
#include <embr/boot/port/rp2350/hal.h>
#include <embr/boot/port/rp2350/platform.h>
#include <embr/hal/mmio.h>

/* ==== System Includes ===================================================== */
#include <hardware/flash.h>
#include <hardware/regs/addressmap.h>
#include <hardware/sync.h>
#include <pico/platform.h>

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
_Static_assert(
    EMBR_LITE_OPT_PORTABLE_PROT == EMBR_BOOT_OPT_PORTABLE_PROT,
    "option bytes"
);
_Static_assert(
    EMBR_LITE_OPT_PORTABLE_BOR == EMBR_BOOT_OPT_PORTABLE_BOR,
    "option bytes"
);

/* ==== Private Macros ====================================================== */

#define RP2350_FLASH_SIZE_BYTES (4UL * 1024UL * 1024UL)

/* ==== Private Variables =================================================== */

static const embrBootBsp_t *s_pBsp = NULL;
static embrBootHal_t        s_hal;
static embrBootEraseState_t s_eraseState = EMBR_BOOT_ERASE_DONE;

/* ==== Private Function Implementations ==================================== */

static bool __no_inline_not_in_flash_func(flashEraseSectorSram)(
    uint32_t flashOffset
)
{
    const uint32_t saved = save_and_disable_interrupts();
    flash_range_erase(flashOffset, FLASH_SECTOR_SIZE);
    restore_interrupts(saved);
    return true;
}

static bool __no_inline_not_in_flash_func(flashProgramPageSram)(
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
isAddressInStateOrSlot
(
    const embrBootLayout_t *pLayout,
    uint32_t                address,
    size_t                  len
)
{
    if ((address >= pLayout->slotAddress) && (len <= pLayout->slotSize) &&
        ((address - pLayout->slotAddress) <= (pLayout->slotSize - len)))
    {
        return true;
    }
    if (pLayout->stateSectorIndex != UINT32_MAX)
    {
        for (uint32_t i = 0U; i < pLayout->sectorCount; ++i)
        {
            if (pLayout->pSectors[i].index == pLayout->stateSectorIndex)
            {
                const uint32_t sAddr = pLayout->pSectors[i].address;
                const uint32_t sSize = pLayout->pSectors[i].size;
                if ((address >= sAddr) && (len <= sSize) &&
                    ((address - sAddr) <= (sSize - len)))
                {
                    return true;
                }
                break;
            }
        }
    }
    return false;
}

static void
halFlashRead
(
    void    *pCtx,
    uint32_t address,
    uint8_t *pOut,
    size_t   len
)
{
    (void)pCtx;
    embrHalMmioCopyRead(pOut, address, len);
}

static bool
halFlashProgram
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
halFlashEraseStart
(
    void    *pCtx,
    uint32_t eraseUnitIndex
)
{
    (void)pCtx;
    return embrBootPortFlashEraseStart(s_pBsp->pLayout, eraseUnitIndex);
}

static embrBootEraseState_t
halFlashErasePoll
(
    void *pCtx
)
{
    (void)pCtx;
    return s_eraseState;
}

static uint32_t
halFlashCrc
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
halNowMs
(
    void *pCtx
)
{
    (void)pCtx;
    return embrLiteClockNowMs();
}

static void
halWatchdogKick
(
    void *pCtx
)
{
    (void)pCtx;
    embrLiteChipWatchdogKick();
}

static bool
halButtonDown
(
    void *pCtx
)
{
    (void)pCtx;
    return embrLiteButtonDown(&s_pBsp->button);
}

static void
halTransportWrite
(
    void          *pCtx,
    const uint8_t *pData,
    size_t         len
)
{
    (void)pCtx;
    (void)embrLiteUsbWrite(pData, len);
}

static uint32_t
halOptionBytes
(
    void *pCtx
)
{
    (void)pCtx;
    return embrLiteChipOptionBytes();
}

static uint32_t
halWakeMarkRead
(
    void *pCtx
)
{
    (void)pCtx;
    return embrLiteChipKeptWord();
}

static void
halWakeMarkWrite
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
    embrBootRp2350DisplayFn_t display
)
{
    s_pBsp = pBsp;
    s_hal  = (embrBootHal_t){
        .pCtx            = NULL,
        .flashRead       = halFlashRead,
        .flashProgram    = halFlashProgram,
        .flashEraseStart = halFlashEraseStart,
        .flashErasePoll  = halFlashErasePoll,
        .flashCrc        = halFlashCrc,
        .nowMs           = halNowMs,
        .watchdogKick    = halWatchdogKick,
        .buttonDown      = halButtonDown,
        .transportWrite  = halTransportWrite,
        .display         = display,
        .optionBytes     = halOptionBytes,
        .wakeMarkRead    = halWakeMarkRead,
        .wakeMarkWrite   = halWakeMarkWrite,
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
        ((address & (FLASH_PAGE_SIZE - 1U)) != 0U) ||
        ((len & (FLASH_PAGE_SIZE - 1U)) != 0U) || (address < XIP_BASE))
    {
        return false;
    }
    if (!isAddressInStateOrSlot(pLayout, address, len))
    {
        return false;
    }
    const uint32_t flashOff = address - XIP_BASE;
    if ((flashOff >= RP2350_FLASH_SIZE_BYTES) ||
        (len > (RP2350_FLASH_SIZE_BYTES - flashOff)))
    {
        return false;
    }

    for (size_t off = 0U; off < len; off += FLASH_PAGE_SIZE)
    {
        if (!flashProgramPageSram(flashOff + (uint32_t)off, &pData[off]))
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
    if (pLayout == NULL)
    {
        s_eraseState = EMBR_BOOT_ERASE_ERROR;
        return false;
    }

    uint32_t sectorAddress = 0U;
    uint32_t sectorSize    = 0U;
    bool     bAllowed      = false;

    if ((pLayout->stateSectorIndex != UINT32_MAX) &&
        (sectorIndex == pLayout->stateSectorIndex))
    {
        for (uint32_t i = 0U; i < pLayout->sectorCount; ++i)
        {
            if (pLayout->pSectors[i].index == sectorIndex)
            {
                sectorAddress = pLayout->pSectors[i].address;
                sectorSize    = pLayout->pSectors[i].size;
                bAllowed      = true;
                break;
            }
        }
    }
    else
    {
        for (uint32_t i = pLayout->slotFirstSector; i < pLayout->sectorCount;
             ++i)
        {
            if (pLayout->pSectors[i].index == sectorIndex)
            {
                sectorAddress = pLayout->pSectors[i].address;
                sectorSize    = pLayout->pSectors[i].size;
                bAllowed      = true;
                break;
            }
        }
    }

    if (!bAllowed || (sectorSize != FLASH_SECTOR_SIZE) ||
        (sectorAddress < XIP_BASE))
    {
        s_eraseState = EMBR_BOOT_ERASE_ERROR;
        return false;
    }

    const uint32_t flashOff = sectorAddress - XIP_BASE;
    if ((flashOff + FLASH_SECTOR_SIZE) > RP2350_FLASH_SIZE_BYTES)
    {
        s_eraseState = EMBR_BOOT_ERASE_ERROR;
        return false;
    }

    (void)flashEraseSectorSram(flashOff);
    s_eraseState = EMBR_BOOT_ERASE_DONE;
    return true;
}
