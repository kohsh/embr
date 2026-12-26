/**
 * @file stm32_flash.c
 * @brief The STM32F4's flash: four sectors of 16 KB, one of 64 KB and the rest of 128 KB.
 */

/* ==== System Includes ===================================================== */
#include <stm32f4xx_hal.h>

/* ==== Library Includes ==================================================== */
#include <embr/hal/flash.h>

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Constants =========================================================== */

/** @brief The size the factory wrote down, in KB. */
#define CHIP_FLASH_KB ((uint32_t)*(const volatile uint16_t *)FLASHSIZE_BASE)
/** @brief The same in bytes; the STM32F411xE's if it says nothing. */
#define CHIP_FLASH_BYTES                                                       \
    (((CHIP_FLASH_KB == 0U) || (CHIP_FLASH_KB == 0xFFFFU))                     \
         ? (512U * 1024U)                                                      \
         : (CHIP_FLASH_KB * 1024U))

#define PROGRAM_BYTES 4U
#define SMALL_SECTOR  0x4000U  /**< Sectors 0 to 3. */
#define MEDIUM_SECTOR 0x10000U /**< Sector 4, which also starts here. */
#define LARGE_SECTOR  0x20000U /**< Sectors 5 on. */
#define FLASH_ERRORS                                                           \
    (FLASH_FLAG_OPERR | FLASH_FLAG_WRPERR | FLASH_FLAG_PGAERR |                \
     FLASH_FLAG_PGPERR | FLASH_FLAG_PGSERR)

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
static void s_forgetCached(void);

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
    pSector->sizeBytes = (offset < MEDIUM_SECTOR)  ? SMALL_SECTOR
                         : (offset < LARGE_SECTOR) ? MEDIUM_SECTOR
                                                   : LARGE_SECTOR;
    pSector->offset    = offset - (offset % pSector->sizeBytes);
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
    (void)memcpy(pOut, (const void *)(FLASH_BASE + offset), len);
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
    if (HAL_FLASH_Unlock() != HAL_OK)
    {
        return EMBR_HAL_ERROR;
    }
    __HAL_FLASH_CLEAR_FLAG(FLASH_ERRORS);
    HAL_StatusTypeDef status = HAL_OK;
    for (uint32_t at = 0U; at < len && status == HAL_OK; at += PROGRAM_BYTES)
    {
        uint32_t unit = 0U; // The data may not be aligned
        (void)memcpy(&unit, &pBytes[at], sizeof unit);
        status = HAL_FLASH_Program(
            FLASH_TYPEPROGRAM_WORD, FLASH_BASE + offset + at, unit
        );
    }
    (void)HAL_FLASH_Lock();
    s_forgetCached();
    return (status == HAL_OK) ? EMBR_HAL_OK : EMBR_HAL_ERROR;
}

static embrHalStatus_t
s_eraseSector
(
    void                       *pCtx,
    const embrHalFlashSector_t *pSector
)
{
    (void)pCtx;
    // Sectors 0 to 3, 4, and 5 on.
    uint32_t number = pSector->offset / SMALL_SECTOR;
    if (pSector->offset >= MEDIUM_SECTOR)
    {
        number = 4U + (pSector->offset / LARGE_SECTOR);
    }
    FLASH_EraseInitTypeDef erase = {
        .TypeErase    = FLASH_TYPEERASE_SECTORS,
        .Sector       = number,
        .NbSectors    = 1U,
        .VoltageRange = FLASH_VOLTAGE_RANGE_3, // 2.7 to 3.6 V: words at a time
    };
    uint32_t failed = 0U;
    if (HAL_FLASH_Unlock() != HAL_OK)
    {
        return EMBR_HAL_ERROR;
    }
    __HAL_FLASH_CLEAR_FLAG(FLASH_ERRORS);
    const HAL_StatusTypeDef status = HAL_FLASHEx_Erase(&erase, &failed);
    (void)HAL_FLASH_Lock();
    s_forgetCached();
    return (status == HAL_OK) ? EMBR_HAL_OK : EMBR_HAL_ERROR;
}

/** @brief Empties the caches, which may hold what was there before. */
static void
s_forgetCached
(
    void
)
{
    __HAL_FLASH_INSTRUCTION_CACHE_DISABLE();
    __HAL_FLASH_DATA_CACHE_DISABLE();
    __HAL_FLASH_INSTRUCTION_CACHE_RESET();
    __HAL_FLASH_DATA_CACHE_RESET();
    __HAL_FLASH_INSTRUCTION_CACHE_ENABLE();
    __HAL_FLASH_DATA_CACHE_ENABLE();
}
