/**
 * @file flash.c
 * @brief The ESP32s' flash: a SPI chip, erased by 4 KB, through ESP-IDF, which parks the other core meanwhile.
 */

/* ==== Library Includes ==================================================== */
#include <embr/hal/flash.h>
#include <esp_flash.h>

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Constants =========================================================== */

#define SECTOR_BYTES  4096U
#define PROGRAM_BYTES 4U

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
    pInfo->sizeBytes = 0U; // If the chip doesn't answer, no region fits
    (void)esp_flash_get_size(esp_flash_default_chip, &pInfo->sizeBytes);
    pInfo->programBytes = PROGRAM_BYTES;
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
    pSector->sizeBytes = SECTOR_BYTES;
    pSector->offset    = offset - (offset % SECTOR_BYTES);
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
    return (esp_flash_read(esp_flash_default_chip, pOut, offset, len) == ESP_OK)
               ? EMBR_HAL_OK
               : EMBR_HAL_ERROR;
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
    return (esp_flash_write(esp_flash_default_chip, pData, offset, len) ==
            ESP_OK)
               ? EMBR_HAL_OK
               : EMBR_HAL_ERROR;
}

static embrHalStatus_t
s_eraseSector
(
    void                       *pCtx,
    const embrHalFlashSector_t *pSector
)
{
    (void)pCtx;
    return (esp_flash_erase_region(
                esp_flash_default_chip, pSector->offset, pSector->sizeBytes
            ) == ESP_OK)
               ? EMBR_HAL_OK
               : EMBR_HAL_ERROR;
}
