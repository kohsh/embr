/**
 * @file stm32_flash.c
 * @brief The STM32G4's flash: pages of 2 KB in two banks, or of 4 KB in one, as the option bytes say.
 */

/* ==== System Includes ===================================================== */
#include <stm32g4xx_hal.h>

/* ==== Library Includes ==================================================== */
#include <embr/hal/flash.h>

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Constants =========================================================== */

/** @brief FLASH_SIZE reads what the factory wrote down; the STM32G474xE's if it is empty. */
#define CHIP_FLASH_BYTES ((FLASH_SIZE == 0U) ? (512U * 1024U) : FLASH_SIZE)

#define PROGRAM_BYTES 8U
#define FLASH_ERRORS  FLASH_FLAG_ALL_ERRORS

/* ==== Forward Declarations ================================================ */

static bool s_isDualBank(void);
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

/** @brief True if the flash is split into two banks. */
static bool
s_isDualBank
(
    void
)
{
    return READ_BIT(FLASH->OPTR, FLASH_OPTR_DBANK) != 0U;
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
    pSector->sizeBytes =
        s_isDualBank() ? FLASH_PAGE_SIZE : FLASH_PAGE_SIZE_128_BITS;
    pSector->offset = offset - (offset % pSector->sizeBytes);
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
        uint64_t unit = 0U; // The data may not be aligned
        (void)memcpy(&unit, &pBytes[at], sizeof unit);
        status = HAL_FLASH_Program(
            FLASH_TYPEPROGRAM_DOUBLEWORD, FLASH_BASE + offset + at, unit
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
    const uint32_t bankBytes = CHIP_FLASH_BYTES / 2U;
    const bool     bBank2    = s_isDualBank() && pSector->offset >= bankBytes;
    const uint32_t inBank    = pSector->offset - (bBank2 ? bankBytes : 0U);
    FLASH_EraseInitTypeDef erase = {
        .TypeErase = FLASH_TYPEERASE_PAGES,
        .Banks     = bBank2 ? FLASH_BANK_2 : FLASH_BANK_1,
        .Page      = inBank / pSector->sizeBytes,
        .NbPages   = 1U,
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
