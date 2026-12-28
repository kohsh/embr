/**
 * @file flash.c
 * @brief The RP2350's flash: a QSPI chip, erased by 4 KB and programmed by 256 bytes, while no code may run from it.
 */

/* ==== Library Includes ==================================================== */
#include <embr/hal/flash.h>
#include <hardware/flash.h>
#include <hardware/regs/addressmap.h>
#include <pico/error.h>
#include <pico/flash.h>

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Constants =========================================================== */

/** @brief The board's flash chip (the Pico SDK's board header). */
#define CHIP_FLASH_BYTES ((uint32_t)PICO_FLASH_SIZE_BYTES)
/** @brief How long the other core may take to get out of the flash. */
#define OTHER_CORE_TIMEOUT_MS 100U

/* ==== Internal Types ====================================================== */

/** @brief What s_change() does: programs one page, or erases without one. */
typedef struct change
{
    uint32_t       offset;
    uint32_t       len;
    const uint8_t *pPage;
} change_t;

/* ==== Forward Declarations ================================================ */

static void s_getInfo(void *pCtx, embrHalFlashInfo_t *pInfo);
static void
s_getSector(void *pCtx, uint32_t offset, embrHalFlashSector_t *pSector);
static embrHalStatus_t
s_read(void *pCtx, uint32_t offset, void *pOut, uint32_t len);
static embrHalStatus_t
s_program(void *pCtx, uint32_t offset, const void *pData, uint32_t len);
static embrHalStatus_t
s_eraseSector(void *pCtx, const embrHalFlashSector_t *pSector);
static void            s_change(void *pArg);
static embrHalStatus_t s_changeSafely(change_t *pChange);

/* ==== Static Constants ==================================================== */

static const embrHalFlashOps_t kOps = {
    .getInfo     = s_getInfo,
    .getSector   = s_getSector,
    .read        = s_read,
    .program     = s_program,
    .eraseSector = s_eraseSector,
};

/* ==== Function Implementations ============================================ */

bool
embrHalFlashCreate
(
    embrHalFlashObj_t          *pObj,
    const embrHalFlashConfig_t *pCfg
)
{
    return embrHalFlashBind(pObj, pCfg, &kOps, NULL);
}

/* ==== Static Function Implementations ===================================== */

static void
s_getInfo
(
    void               *pCtx,
    embrHalFlashInfo_t *pInfo
)
{
    (void)pCtx;
    pInfo->sizeBytes    = CHIP_FLASH_BYTES;
    pInfo->programBytes = FLASH_PAGE_SIZE;
}

static void
s_getSector
(
    void                 *pCtx,
    uint32_t              offset,
    embrHalFlashSector_t *pSector
)
{
    (void)pCtx;
    pSector->sizeBytes = FLASH_SECTOR_SIZE;
    pSector->offset    = offset - (offset % FLASH_SECTOR_SIZE);
}

static embrHalStatus_t
s_read
(
    void    *pCtx,
    uint32_t offset,
    void    *pOut,
    uint32_t len
)
{
    (void)pCtx;
    (void)memcpy(pOut, (const void *)(XIP_BASE + offset), len);
    return EMBR_HAL_OK;
}

static embrHalStatus_t
s_program
(
    void       *pCtx,
    uint32_t    offset,
    const void *pData,
    uint32_t    len
)
{
    (void)pCtx;
    const uint8_t *pBytes = (const uint8_t *)pData;
    for (uint32_t at = 0U; at < len; at += FLASH_PAGE_SIZE)
    {
        // The data may be in the flash itself, which can't be read meanwhile.
        uint8_t page[FLASH_PAGE_SIZE];
        (void)memcpy(page, &pBytes[at], sizeof page);
        change_t change = {
            .offset = offset + at, .len = sizeof page, .pPage = page};
        const embrHalStatus_t status = s_changeSafely(&change);
        if (status != EMBR_HAL_OK)
        {
            return status;
        }
        if (memcmp((const void *)(XIP_BASE + offset + at), page, sizeof page) !=
            0)
        {
            return EMBR_HAL_ERROR; // The chip reports nothing by itself
        }
    }
    return EMBR_HAL_OK;
}

static embrHalStatus_t
s_eraseSector
(
    void                       *pCtx,
    const embrHalFlashSector_t *pSector
)
{
    (void)pCtx;
    change_t change = {
        .offset = pSector->offset, .len = pSector->sizeBytes, .pPage = NULL};
    const embrHalStatus_t status = s_changeSafely(&change);
    if (status != EMBR_HAL_OK)
    {
        return status;
    }
    const uint32_t *pWords = (const uint32_t *)(XIP_BASE + pSector->offset);
    for (uint32_t i = 0U; i < (pSector->sizeBytes / sizeof *pWords); ++i)
    {
        if (pWords[i] != 0xFFFFFFFFUL)
        {
            return EMBR_HAL_ERROR;
        }
    }
    return EMBR_HAL_OK;
}

/** @brief With interrupts off, and the other core out of the flash. */
static void
s_change
(
    void *pArg
)
{
    const change_t *pChange = (const change_t *)pArg;
    if (pChange->pPage != NULL)
    {
        flash_range_program(pChange->offset, pChange->pPage, pChange->len);
    }
    else
    {
        flash_range_erase(pChange->offset, pChange->len);
    }
}

/** @brief The SDK knows who else runs: nobody, or what the OS has set up for two cores. */
static embrHalStatus_t
s_changeSafely
(
    change_t *pChange
)
{
    const int rc = flash_safe_execute(s_change, pChange, OTHER_CORE_TIMEOUT_MS);
    if (rc == PICO_OK)
    {
        return EMBR_HAL_OK;
    }
    return rc == PICO_ERROR_TIMEOUT ? EMBR_HAL_TIMEOUT : EMBR_HAL_ERROR;
}
