/**
 * @file flash.h
 * @brief The chip's program flash, for data that must survive: settings, logs, an
 *        update.
 *
 * An object covers one region of the flash, and every offset counts from the
 * region's start: whatever goes wrong, nothing outside it is touched. Flash is
 * erased a sector at a time, to all ones, and then programmed once in units of
 * embrHalFlashInfo_t::programBytes.
 *
 * Every call blocks. The CPU can't run code from the flash while it is erased or
 * programmed: on STM32 it stalls, on the RP2350 interrupts are held off. An erase
 * takes from about 20 ms to 2 s (the STM32F4's 128 KB sectors). On the RP2350,
 * the other core must not run from flash meanwhile.
 *
 * @addtogroup embr_hal
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/lock.h>
#include <embr/hal/status.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/** @brief What the chip's flash is like. @since hal 3.0.0 */
typedef struct embrHalFlashInfo
{
    /** All of it, whatever region an object has. */
    uint32_t sizeBytes;
    /** What embrHalFlashProgram() writes at once; offsets and lengths are multiples. */
    uint32_t programBytes;
} embrHalFlashInfo_t;

/** @brief One sector: the least that can be erased. @since hal 3.0.0 */
typedef struct embrHalFlashSector
{
    uint32_t offset;
    uint32_t sizeBytes;
} embrHalFlashSector_t;

/**
 * @brief A backend's operations. Offsets here count from the start of the flash,
 *        and are already checked.
 * @since hal 3.0.0
 */
typedef struct embrHalFlashOps
{
    void (*getInfo)(void *pCtx, embrHalFlashInfo_t *pInfo);
    /** The sector that holds @p offset. */
    void (*getSector)(
        void                 *pCtx,
        uint32_t              offset,
        embrHalFlashSector_t *pSector
    );
    embrHalStatus_t (*read)(
        void    *pCtx,
        uint32_t offset,
        void    *pOut,
        uint32_t len
    );
    embrHalStatus_t (*program)(
        void       *pCtx,
        uint32_t    offset,
        const void *pData,
        uint32_t    len
    );
    /** Erases one sector. */
    embrHalStatus_t (*eraseSector)(
        void                       *pCtx,
        const embrHalFlashSector_t *pSector
    );
} embrHalFlashOps_t;

/** @brief A region of the flash. @since hal 3.0.0 */
typedef struct embrHalFlash
{
    /** Operations vtable. */
    const embrHalFlashOps_t *pOps;
    /** Concrete HAL instance pointer. */
    void *pCtx;
    /** The region's start, from the start of the flash. */
    uint32_t start;
    uint32_t sizeBytes;
    EMBR_HAL_LOCK_MEMBER
} embrHalFlash_t;

/** @brief Caller-owned flash object. @since hal 3.0.0 */
typedef struct embrHalFlashObj
{
    /** Bound polymorphic interface. */
    embrHalFlash_t iface;
    EMBR_HAL_LOCK_STORAGE
} embrHalFlashObj_t;

/** @brief The region an object may use. @since hal 3.0.0 */
typedef struct embrHalFlashConfig
{
    /** Its start, counted from the start of the flash; where a sector starts. */
    uint32_t start;
    /** Its size: whole sectors. 0 is everything from `start` on. */
    uint32_t sizeBytes;
} embrHalFlashConfig_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Factory initializing @p pObj in-place via the active
 *        `EMBR_HAL_BACKEND`.
 * @return False if the region doesn't fit the flash or its sectors.
 * @since hal 3.0.0
 */
bool
embrHalFlashCreate(embrHalFlashObj_t *pObj, const embrHalFlashConfig_t *pCfg);

/** @brief What the flash is like. @since hal 3.0.0 */
static inline embrHalStatus_t
embrHalFlashGetInfo(
    const embrHalFlash_t *pFlash,
    embrHalFlashInfo_t   *pInfo
)
{
    if (pFlash == NULL || pFlash->pOps == NULL || pInfo == NULL)
    {
        return EMBR_HAL_INVALID;
    }
    pFlash->pOps->getInfo(pFlash->pCtx, pInfo);
    return EMBR_HAL_OK;
}

/** @brief True if @p len bytes at @p offset are inside the region. @since hal 3.0.0 */
static inline bool
embrHalFlashContains(
    const embrHalFlash_t *pFlash,
    uint32_t              offset,
    uint32_t              len
)
{
    return pFlash != NULL && pFlash->pOps != NULL &&
           offset <= pFlash->sizeBytes && len <= (pFlash->sizeBytes - offset);
}

/** @brief The sector that holds @p offset. @since hal 3.0.0 */
static inline embrHalStatus_t
embrHalFlashGetSector(
    const embrHalFlash_t *pFlash,
    uint32_t              offset,
    embrHalFlashSector_t *pSector
)
{
    if (!embrHalFlashContains(pFlash, offset, 1U) || pSector == NULL)
    {
        return EMBR_HAL_INVALID;
    }
    pFlash->pOps->getSector(pFlash->pCtx, pFlash->start + offset, pSector);
    pSector->offset -= pFlash->start;
    return EMBR_HAL_OK;
}

/** @brief Copies @p len bytes at @p offset to @p pOut. @since hal 3.0.0 */
static inline embrHalStatus_t
embrHalFlashRead(
    const embrHalFlash_t *pFlash,
    uint32_t              offset,
    void                 *pOut,
    uint32_t              len
)
{
    if (!embrHalFlashContains(pFlash, offset, len) || pOut == NULL)
    {
        return EMBR_HAL_INVALID;
    }
    if (!EMBR_HAL_LOCK_TAKE(pFlash, EMBR_HAL_WAIT_FOREVER))
    {
        return EMBR_HAL_BUSY;
    }
    const embrHalStatus_t status =
        pFlash->pOps->read(pFlash->pCtx, pFlash->start + offset, pOut, len);
    EMBR_HAL_LOCK_GIVE(pFlash);
    return status;
}

/**
 * @brief Writes @p len bytes to @p offset, both multiples of
 *        embrHalFlashInfo_t::programBytes. Erase the sector first, and write each
 *        unit once.
 * @return #EMBR_HAL_ERROR if the hardware refused, e.g. a protected sector.
 * @since hal 3.0.0
 */
static inline embrHalStatus_t
embrHalFlashProgram(
    const embrHalFlash_t *pFlash,
    uint32_t              offset,
    const void           *pData,
    uint32_t              len
)
{
    embrHalFlashInfo_t info;
    if (!embrHalFlashContains(pFlash, offset, len) || pData == NULL ||
        embrHalFlashGetInfo(pFlash, &info) != EMBR_HAL_OK ||
        (offset % info.programBytes) != 0U || (len % info.programBytes) != 0U)
    {
        return EMBR_HAL_INVALID;
    }
    if (len == 0U)
    {
        return EMBR_HAL_OK;
    }
    if (!EMBR_HAL_LOCK_TAKE(pFlash, EMBR_HAL_WAIT_FOREVER))
    {
        return EMBR_HAL_BUSY;
    }
    const embrHalStatus_t status =
        pFlash->pOps->program(pFlash->pCtx, pFlash->start + offset, pData, len);
    EMBR_HAL_LOCK_GIVE(pFlash);
    return status;
}

/**
 * @brief Erases the sectors from @p offset on, @p len bytes in all. Both must be
 *        where sectors begin and end; nothing is erased otherwise.
 * @since hal 3.0.0
 */
static inline embrHalStatus_t
embrHalFlashErase(
    const embrHalFlash_t *pFlash,
    uint32_t              offset,
    uint32_t              len
)
{
    if (!embrHalFlashContains(pFlash, offset, len))
    {
        return EMBR_HAL_INVALID;
    }
    if (len == 0U)
    {
        return EMBR_HAL_OK;
    }
    embrHalFlashSector_t first;
    embrHalFlashSector_t last;
    const uint32_t       start = pFlash->start + offset;
    const uint32_t       end   = start + len;
    pFlash->pOps->getSector(pFlash->pCtx, start, &first);
    pFlash->pOps->getSector(pFlash->pCtx, end - 1U, &last);
    if (first.offset != start || (last.offset + last.sizeBytes) != end)
    {
        return EMBR_HAL_INVALID;
    }
    if (!EMBR_HAL_LOCK_TAKE(pFlash, EMBR_HAL_WAIT_FOREVER))
    {
        return EMBR_HAL_BUSY;
    }
    embrHalStatus_t status = EMBR_HAL_OK;
    for (uint32_t at = start; at < end && status == EMBR_HAL_OK;)
    {
        embrHalFlashSector_t sector;
        pFlash->pOps->getSector(pFlash->pCtx, at, &sector);
        status = pFlash->pOps->eraseSector(pFlash->pCtx, &sector);
        at     = sector.offset + sector.sizeBytes;
    }
    EMBR_HAL_LOCK_GIVE(pFlash);
    return status;
}

/**
 * @brief For a backend's `Create()`: checks the region and binds @p pObj to it.
 * @since hal 3.0.0
 */
static inline bool
embrHalFlashBind(
    embrHalFlashObj_t          *pObj,
    const embrHalFlashConfig_t *pCfg,
    const embrHalFlashOps_t    *pOps,
    void                       *pCtx
)
{
    if (pObj == NULL || pCfg == NULL)
    {
        return false;
    }
    embrHalFlashInfo_t info;
    pOps->getInfo(pCtx, &info);
    if (pCfg->start >= info.sizeBytes ||
        pCfg->sizeBytes > (info.sizeBytes - pCfg->start))
    {
        return false;
    }
    const uint32_t       size = (pCfg->sizeBytes != 0U)
                                    ? pCfg->sizeBytes
                                    : (info.sizeBytes - pCfg->start);
    embrHalFlashSector_t first;
    embrHalFlashSector_t last;
    pOps->getSector(pCtx, pCfg->start, &first);
    pOps->getSector(pCtx, pCfg->start + size - 1U, &last);
    if (first.offset != pCfg->start ||
        (last.offset + last.sizeBytes) != (pCfg->start + size))
    {
        return false;
    }
    pObj->iface.pOps      = pOps;
    pObj->iface.pCtx      = pCtx;
    pObj->iface.start     = pCfg->start;
    pObj->iface.sizeBytes = size;
    EMBR_HAL_LOCK_BIND(pObj);
    return true;
}

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_hal */
