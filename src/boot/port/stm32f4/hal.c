/**
 * @file hal.c
 * @ingroup embr_boot_port_stm32f4
 * @brief Embr Boot's platform on the lite HAL.
 */

/* ==== Library Includes ==================================================== */
#include <embr/boot/contract/mailbox.h>
#include <embr/boot/port/stm32f4/hal.h>
#include <embr/hal/mmio.h>
#include <embr/lite/stm32f4/button.h>
#include <embr/lite/stm32f4/chip.h>
#include <embr/lite/stm32f4/clock.h>
#include <embr/lite/stm32f4/flash.h>
#include <embr/lite/stm32f4/usb_cdc.h>

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Compile-Time Checks ================================================= */

/* The lite HAL reports what the contract and the protocol carry, bit for bit. */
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
    EMBR_LITE_OPT_WRP_MASK == EMBR_BOOT_OPT_WRP_MASK,
    "option bytes"
);
_Static_assert(
    EMBR_LITE_OPT_BOR_SHIFT == EMBR_BOOT_OPT_BOR_SHIFT,
    "option bytes"
);
_Static_assert(
    EMBR_LITE_OPT_BOR_MASK == EMBR_BOOT_OPT_BOR_MASK,
    "option bytes"
);
_Static_assert(
    EMBR_LITE_OPT_RDP_SHIFT == EMBR_BOOT_OPT_RDP_SHIFT,
    "option bytes"
);

/* ==== Private Variables =================================================== */

static const embrBootBsp_t *s_pBsp = NULL;
static embrBootHal_t        s_hal;

/* ==== Private Function Implementations ==================================== */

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
    switch (embrLiteFlashErasePoll())
    {
        case EMBR_LITE_ERASE_BUSY: return EMBR_BOOT_ERASE_BUSY;
        case EMBR_LITE_ERASE_DONE: return EMBR_BOOT_ERASE_DONE;
        default: return EMBR_BOOT_ERASE_ERROR;
    }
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
    const embrBootBsp_t    *pBsp,
    embrBootPortDisplayFn_t display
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
        ((address & 3U) != 0U) || ((len & 3U) != 0U))
    {
        return false;
    }
    if ((address < pLayout->slotAddress) || (len > pLayout->slotSize) ||
        ((address - pLayout->slotAddress) > (pLayout->slotSize - len)))
    {
        return false;
    }
    for (size_t off = 0U; off < len; off += 4U)
    {
        const uint32_t word = (uint32_t)pData[off] |
                              ((uint32_t)pData[off + 1U] << 8U) |
                              ((uint32_t)pData[off + 2U] << 16U) |
                              ((uint32_t)pData[off + 3U] << 24U);
        if (!embrLiteFlashProgramWord(address + (uint32_t)off, word))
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
    uint32_t                sectorNumber
)
{
    if ((pLayout == NULL) || (sectorNumber > UINT8_MAX))
    {
        return false;
    }
    bool bInSlot = false;
    for (uint32_t i = pLayout->slotFirstSector; i < pLayout->sectorCount; ++i)
    {
        bInSlot = bInSlot || (pLayout->pSectors[i].index == sectorNumber);
    }
    if (!bInSlot)
    {
        return false;
    }
    embrLiteFlashEraseStart((uint8_t)sectorNumber);
    return true;
}
