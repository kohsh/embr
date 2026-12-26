/**
 * @file spi_nor.c
 * @ingroup embr_drv_spi_nor
 * @brief Portable 25-series SPI NOR flash driver implementation (zero globals).
 */

/* ==== Application Includes ================================================ */
#include <embr/drv/spi_nor/spi_nor.h>
#include <embr/hal/system.h>

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Defines ============================================================= */

#define SPI_NOR_CMD_PP     (0x02U)
#define SPI_NOR_CMD_READ   (0x03U)
#define SPI_NOR_CMD_RDSR1  (0x05U)
#define SPI_NOR_CMD_WREN   (0x06U)
#define SPI_NOR_CMD_SE_4K  (0x20U)
#define SPI_NOR_CMD_RDID   (0x9FU)
#define SPI_NOR_CMD_BE_64K (0xD8U)

#define SPI_NOR_SR1_WIP (0x01U)
#define SPI_NOR_SR1_WEL (0x02U)

/** @brief Minimum capacity code: 2^12 = 4 KB (one sector). */
#define SPI_NOR_CAP_MIN (0x0CU)
/** @brief Maximum capacity code for 24-bit addressing: 2^24 = 16 MB. */
#define SPI_NOR_CAP_MAX (0x18U)

#define SPI_NOR_DEFAULT_TRANSFER_TIMEOUT_MS (100U)
#define SPI_NOR_DEFAULT_PROGRAM_TIMEOUT_MS  (50U)
#define SPI_NOR_DEFAULT_ERASE_TIMEOUT_MS    (5000U)

/* ==== Forward Declarations ================================================ */

static inline void s_csLow(const embrDrvSpiNor_t *pDev);
static inline void s_csHigh(const embrDrvSpiNor_t *pDev);
static bool
s_contains(const embrDrvSpiNor_t *pDev, uint32_t offset, uint32_t len);
static embrHalStatus_t s_readSr1(const embrDrvSpiNor_t *pDev, uint8_t *pSr1);
static embrHalStatus_t s_writeEnable(const embrDrvSpiNor_t *pDev);
static embrHalStatus_t
s_waitReady(const embrDrvSpiNor_t *pDev, uint32_t timeoutMs);
static embrHalStatus_t
s_eraseUnit(const embrDrvSpiNor_t *pDev, uint8_t cmd, uint32_t offset);

/* ==== Public Function Implementations ===================================== */

embrHalStatus_t
embrDrvSpiNorInit
(
    embrDrvSpiNor_t             *pDev,
    const embrDrvSpiNorConfig_t *pCfg
)
{
    if (pDev == NULL || pCfg == NULL || pCfg->spi.pOps == NULL ||
        pCfg->spi.pOps->transfer == NULL || pCfg->cs.pOps == NULL ||
        pCfg->cs.pOps->write == NULL)
    {
        return EMBR_HAL_INVALID;
    }

    memset(pDev, 0, sizeof(*pDev));
    pDev->spi               = pCfg->spi;
    pDev->cs                = pCfg->cs;
    pDev->transferTimeoutMs = (pCfg->transferTimeoutMs != 0U)
                                  ? pCfg->transferTimeoutMs
                                  : SPI_NOR_DEFAULT_TRANSFER_TIMEOUT_MS;
    pDev->programTimeoutMs  = (pCfg->programTimeoutMs != 0U)
                                  ? pCfg->programTimeoutMs
                                  : SPI_NOR_DEFAULT_PROGRAM_TIMEOUT_MS;
    pDev->eraseTimeoutMs    = (pCfg->eraseTimeoutMs != 0U)
                                  ? pCfg->eraseTimeoutMs
                                  : SPI_NOR_DEFAULT_ERASE_TIMEOUT_MS;

    s_csHigh(pDev);

    // Reject a chip that is already mid-operation before reading JEDEC ID.
    uint8_t               sr1  = 0U;
    const embrHalStatus_t srSt = s_readSr1(pDev, &sr1);
    if (srSt != EMBR_HAL_OK)
    {
        return srSt;
    }
    if ((sr1 & SPI_NOR_SR1_WIP) != 0U)
    {
        return EMBR_HAL_BUSY;
    }

    const uint8_t tx[4] = {SPI_NOR_CMD_RDID, 0xFFU, 0xFFU, 0xFFU};
    uint8_t       rx[4] = {0U};
    s_csLow(pDev);
    const embrHalStatus_t st =
        embrHalSpiTransfer(&pDev->spi, tx, rx, 4U, pDev->transferTimeoutMs);
    s_csHigh(pDev);
    if (st != EMBR_HAL_OK)
    {
        return st;
    }

    const uint8_t mfr = rx[1];
    const uint8_t typ = rx[2];
    const uint8_t cap = rx[3];
    if (mfr == 0x00U || mfr == 0xFFU || cap < SPI_NOR_CAP_MIN ||
        cap > SPI_NOR_CAP_MAX)
    {
        return EMBR_HAL_ERROR;
    }

    pDev->info.manufacturer = mfr;
    pDev->info.memoryType   = typ;
    pDev->info.capacityCode = cap;
    pDev->info.sizeBytes    = (uint32_t)(1UL << cap);
    pDev->info.pageBytes    = EMBR_DRV_SPI_NOR_PAGE_BYTES;
    pDev->info.sectorBytes  = EMBR_DRV_SPI_NOR_SECTOR_BYTES;
    pDev->info.blockBytes   = EMBR_DRV_SPI_NOR_BLOCK_BYTES;
    pDev->bInitialized      = true;
    return EMBR_HAL_OK;
}

embrHalStatus_t
embrDrvSpiNorGetInfo
(
    const embrDrvSpiNor_t *pDev,
    embrDrvSpiNorInfo_t   *pInfo
)
{
    if (pDev == NULL || !pDev->bInitialized || pInfo == NULL)
    {
        return EMBR_HAL_INVALID;
    }
    *pInfo = pDev->info;
    return EMBR_HAL_OK;
}

embrHalStatus_t
embrDrvSpiNorReadStatus
(
    const embrDrvSpiNor_t *pDev,
    uint8_t               *pStatus
)
{
    if (pDev == NULL || !pDev->bInitialized || pStatus == NULL)
    {
        return EMBR_HAL_INVALID;
    }
    return s_readSr1(pDev, pStatus);
}

embrHalStatus_t
embrDrvSpiNorRead
(
    const embrDrvSpiNor_t *pDev,
    uint32_t               offset,
    void                  *pOut,
    uint32_t               len
)
{
    if (!s_contains(pDev, offset, len) || pOut == NULL)
    {
        return EMBR_HAL_INVALID;
    }
    if (len == 0U)
    {
        return EMBR_HAL_OK;
    }

    uint8_t               sr1  = 0U;
    const embrHalStatus_t srSt = s_readSr1(pDev, &sr1);
    if (srSt != EMBR_HAL_OK)
    {
        return srSt;
    }
    if ((sr1 & SPI_NOR_SR1_WIP) != 0U)
    {
        return EMBR_HAL_BUSY;
    }

    const uint8_t hdr[4] = {
        SPI_NOR_CMD_READ,
        (uint8_t)((offset >> 16U) & 0xFFU),
        (uint8_t)((offset >> 8U) & 0xFFU),
        (uint8_t)(offset & 0xFFU),
    };

    s_csLow(pDev);
    embrHalStatus_t st =
        embrHalSpiTransfer(&pDev->spi, hdr, NULL, 4U, pDev->transferTimeoutMs);
    // In pieces, so that the timeout doesn't have to fit the length.
    uint8_t *pBytes = (uint8_t *)pOut;
    while (st == EMBR_HAL_OK && len > 0U)
    {
        const uint32_t piece = (len < EMBR_DRV_SPI_NOR_PAGE_BYTES)
                                   ? len
                                   : EMBR_DRV_SPI_NOR_PAGE_BYTES;
        st                   = embrHalSpiTransfer(
            &pDev->spi, NULL, pBytes, piece, pDev->transferTimeoutMs
        );
        pBytes += piece;
        len    -= piece;
    }
    s_csHigh(pDev);
    return st;
}

embrHalStatus_t
embrDrvSpiNorProgram
(
    const embrDrvSpiNor_t *pDev,
    uint32_t               offset,
    const void            *pData,
    uint32_t               len
)
{
    if (!s_contains(pDev, offset, len) || pData == NULL)
    {
        return EMBR_HAL_INVALID;
    }
    if (len == 0U)
    {
        return EMBR_HAL_OK;
    }

    const uint8_t *pBytes = (const uint8_t *)pData;
    uint32_t       at     = offset;
    uint32_t       rem    = len;
    while (rem > 0U)
    {
        // Split at 256-byte page boundaries to prevent hardware page wrap.
        const uint32_t pageRem =
            EMBR_DRV_SPI_NOR_PAGE_BYTES - (at % EMBR_DRV_SPI_NOR_PAGE_BYTES);
        const uint32_t chunk = (rem < pageRem) ? rem : pageRem;

        embrHalStatus_t st = s_writeEnable(pDev);
        if (st != EMBR_HAL_OK)
        {
            return st;
        }

        const uint8_t hdr[4] = {
            SPI_NOR_CMD_PP,
            (uint8_t)((at >> 16U) & 0xFFU),
            (uint8_t)((at >> 8U) & 0xFFU),
            (uint8_t)(at & 0xFFU),
        };
        s_csLow(pDev);
        st = embrHalSpiTransfer(
            &pDev->spi, hdr, NULL, 4U, pDev->transferTimeoutMs
        );
        if (st == EMBR_HAL_OK)
        {
            st = embrHalSpiTransfer(
                &pDev->spi, pBytes, NULL, chunk, pDev->transferTimeoutMs
            );
        }
        s_csHigh(pDev);
        if (st != EMBR_HAL_OK)
        {
            return st;
        }

        st = s_waitReady(pDev, pDev->programTimeoutMs);
        if (st != EMBR_HAL_OK)
        {
            return st;
        }

        at     += chunk;
        pBytes += chunk;
        rem    -= chunk;
    }
    return EMBR_HAL_OK;
}

embrHalStatus_t
embrDrvSpiNorEraseSector
(
    const embrDrvSpiNor_t *pDev,
    uint32_t               offset
)
{
    if (!s_contains(pDev, offset, EMBR_DRV_SPI_NOR_SECTOR_BYTES) ||
        (offset % EMBR_DRV_SPI_NOR_SECTOR_BYTES) != 0U)
    {
        return EMBR_HAL_INVALID;
    }
    return s_eraseUnit(pDev, SPI_NOR_CMD_SE_4K, offset);
}

embrHalStatus_t
embrDrvSpiNorEraseBlock
(
    const embrDrvSpiNor_t *pDev,
    uint32_t               offset
)
{
    if (!s_contains(pDev, offset, EMBR_DRV_SPI_NOR_BLOCK_BYTES) ||
        (offset % EMBR_DRV_SPI_NOR_BLOCK_BYTES) != 0U)
    {
        return EMBR_HAL_INVALID;
    }
    return s_eraseUnit(pDev, SPI_NOR_CMD_BE_64K, offset);
}

embrHalStatus_t
embrDrvSpiNorErase
(
    const embrDrvSpiNor_t *pDev,
    uint32_t               offset,
    uint32_t               len
)
{
    if (!s_contains(pDev, offset, len) ||
        (offset % EMBR_DRV_SPI_NOR_SECTOR_BYTES) != 0U ||
        (len % EMBR_DRV_SPI_NOR_SECTOR_BYTES) != 0U)
    {
        return EMBR_HAL_INVALID;
    }
    if (len == 0U)
    {
        return EMBR_HAL_OK;
    }

    uint32_t at  = offset;
    uint32_t rem = len;
    while (rem > 0U)
    {
        const bool     bBlock = (at % EMBR_DRV_SPI_NOR_BLOCK_BYTES) == 0U &&
                                rem >= EMBR_DRV_SPI_NOR_BLOCK_BYTES;
        const uint8_t  cmd    = bBlock ? SPI_NOR_CMD_BE_64K : SPI_NOR_CMD_SE_4K;
        const uint32_t step   = bBlock ? EMBR_DRV_SPI_NOR_BLOCK_BYTES
                                       : EMBR_DRV_SPI_NOR_SECTOR_BYTES;
        const embrHalStatus_t st = s_eraseUnit(pDev, cmd, at);
        if (st != EMBR_HAL_OK)
        {
            return st;
        }
        at  += step;
        rem -= step;
    }
    return EMBR_HAL_OK;
}

/* ==== Static Function Implementations ===================================== */

static inline void
s_csLow
(
    const embrDrvSpiNor_t *pDev
)
{
    embrHalGpioWrite(&pDev->cs, false);
}

static inline void
s_csHigh
(
    const embrDrvSpiNor_t *pDev
)
{
    embrHalGpioWrite(&pDev->cs, true);
}

static bool
s_contains
(
    const embrDrvSpiNor_t *pDev,
    uint32_t               offset,
    uint32_t               len
)
{
    return pDev != NULL && pDev->bInitialized &&
           offset <= pDev->info.sizeBytes &&
           len <= (pDev->info.sizeBytes - offset);
}

static embrHalStatus_t
s_readSr1
(
    const embrDrvSpiNor_t *pDev,
    uint8_t               *pSr1
)
{
    const uint8_t tx[2] = {SPI_NOR_CMD_RDSR1, 0xFFU};
    uint8_t       rx[2] = {0U};
    s_csLow(pDev);
    const embrHalStatus_t st =
        embrHalSpiTransfer(&pDev->spi, tx, rx, 2U, pDev->transferTimeoutMs);
    s_csHigh(pDev);
    if (st != EMBR_HAL_OK)
    {
        return st;
    }
    *pSr1 = rx[1];
    return EMBR_HAL_OK;
}

static embrHalStatus_t
s_writeEnable
(
    const embrDrvSpiNor_t *pDev
)
{
    uint8_t         sr1 = 0U;
    embrHalStatus_t st  = s_readSr1(pDev, &sr1);
    if (st != EMBR_HAL_OK)
    {
        return st;
    }
    if ((sr1 & SPI_NOR_SR1_WIP) != 0U)
    {
        return EMBR_HAL_BUSY;
    }

    const uint8_t cmd = SPI_NOR_CMD_WREN;
    s_csLow(pDev);
    st =
        embrHalSpiTransfer(&pDev->spi, &cmd, NULL, 1U, pDev->transferTimeoutMs);
    s_csHigh(pDev);
    if (st != EMBR_HAL_OK)
    {
        return st;
    }

    st = s_readSr1(pDev, &sr1);
    if (st != EMBR_HAL_OK)
    {
        return st;
    }
    if ((sr1 & SPI_NOR_SR1_WEL) == 0U)
    {
        return EMBR_HAL_ERROR;
    }
    return EMBR_HAL_OK;
}

static embrHalStatus_t
s_waitReady
(
    const embrDrvSpiNor_t *pDev,
    uint32_t               timeoutMs
)
{
    const uint32_t startMs = embrHalSystemGetTickMs();
    for (;;)
    {
        // Before the read, so that the last one is made after the time is over.
        const bool bLast = (embrHalSystemGetTickMs() - startMs) > timeoutMs;
        uint8_t    sr1   = 0U;
        const embrHalStatus_t st = s_readSr1(pDev, &sr1);
        if (st != EMBR_HAL_OK)
        {
            return st;
        }
        if ((sr1 & SPI_NOR_SR1_WIP) == 0U)
        {
            // A completed write/erase clears WEL; if WEL stayed set, the chip
            // rejected/ignored the operation (e.g. write-protected block).
            return (sr1 & SPI_NOR_SR1_WEL) != 0U ? EMBR_HAL_ERROR : EMBR_HAL_OK;
        }
        if (bLast)
        {
            return EMBR_HAL_TIMEOUT;
        }
    }
}

static embrHalStatus_t
s_eraseUnit
(
    const embrDrvSpiNor_t *pDev,
    uint8_t                cmd,
    uint32_t               offset
)
{
    embrHalStatus_t st = s_writeEnable(pDev);
    if (st != EMBR_HAL_OK)
    {
        return st;
    }

    const uint8_t hdr[4] = {
        cmd,
        (uint8_t)((offset >> 16U) & 0xFFU),
        (uint8_t)((offset >> 8U) & 0xFFU),
        (uint8_t)(offset & 0xFFU),
    };
    s_csLow(pDev);
    st = embrHalSpiTransfer(&pDev->spi, hdr, NULL, 4U, pDev->transferTimeoutMs);
    s_csHigh(pDev);
    if (st != EMBR_HAL_OK)
    {
        return st;
    }

    return s_waitReady(pDev, pDev->eraseTimeoutMs);
}
