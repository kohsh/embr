/**
 * @file spi_nor.h
 * @brief Portable 25-series SPI NOR flash driver (up to 16 MB, zero globals).
 *
 * Supports common 24-bit-addressed 25-series SPI NOR flashes (W25Q, MX25L,
 * GD25Q, IS25LP, N25Q): JEDEC ID identification and capacity decoding, full
 * reads, page-splitting writes across 256-byte pages, 4 KB sector erase,
 * 64 KB block erase, write-enable verification, and bounded busy polling.
 *
 * @defgroup embr_drv_spi_nor SPI NOR Flash Driver (C11)
 * @brief Portable 25-series SPI NOR flash driver (`embr::drv_spi_nor`).
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/gpio.h>
#include <embr/hal/spi.h>
#include <embr/hal/status.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/** @brief Program page size of 25-series SPI NOR flashes in bytes. @since drv_spi_nor 1.0.0 */
#define EMBR_DRV_SPI_NOR_PAGE_BYTES (256U)

/** @brief Smallest erasable sector size in bytes (4 KB). @since drv_spi_nor 1.0.0 */
#define EMBR_DRV_SPI_NOR_SECTOR_BYTES (4096U)

/** @brief Large erasable block size in bytes (64 KB). @since drv_spi_nor 1.0.0 */
#define EMBR_DRV_SPI_NOR_BLOCK_BYTES (65536U)

/** @brief Maximum supported flash size for 24-bit addressing (16 MB). @since drv_spi_nor 1.0.0 */
#define EMBR_DRV_SPI_NOR_MAX_BYTES (16U * 1024U * 1024U)

/* ==== Types =============================================================== */

/** @brief Millisecond clock callback used for busy-polling timeouts. @since drv_spi_nor 1.0.0 */
typedef uint32_t (*embrDrvSpiNorNowMsFn_t)(void *pCtx);

/** @brief Device geometry decoded from JEDEC ID (`0x9F`). @since drv_spi_nor 1.0.0 */
typedef struct embrDrvSpiNorInfo
{
    /** JEDEC manufacturer ID (e.g. `0xEF` Winbond, `0xC2` Macronix). */
    uint8_t manufacturer;
    /** JEDEC memory type byte. */
    uint8_t memoryType;
    /** JEDEC capacity exponent (`sizeBytes = 1U << capacityCode`). */
    uint8_t capacityCode;
    /** Total flash capacity in bytes (up to 16 MB). */
    uint32_t sizeBytes;
    /** Program page size in bytes (256). */
    uint32_t pageBytes;
    /** Sector erase size in bytes (4096). */
    uint32_t sectorBytes;
    /** Block erase size in bytes (65536). */
    uint32_t blockBytes;
} embrDrvSpiNorInfo_t;

/** @brief Configuration for one SPI NOR flash instance. @since drv_spi_nor 1.0.0 */
typedef struct embrDrvSpiNorConfig
{
    /** Bound SPI bus interface. */
    embrHalSpi_t spi;
    /** Bound active-low chip select GPIO. */
    embrHalGpio_t cs;
    /** Optional millisecond clock for busy-poll timeouts (NULL = poll-count fallback). */
    embrDrvSpiNorNowMsFn_t nowMs;
    /** Context passed to #nowMs. */
    void *pNowCtx;
    /** Per-transfer SPI timeout in ms (0 = default 100 ms). */
    uint32_t transferTimeoutMs;
    /** Page program busy-poll timeout in ms (0 = default 50 ms). */
    uint32_t programTimeoutMs;
    /** Sector/block erase busy-poll timeout in ms (0 = default 5000 ms). */
    uint32_t eraseTimeoutMs;
} embrDrvSpiNorConfig_t;

/** @brief Caller-owned SPI NOR flash device instance (zero globals). @since drv_spi_nor 1.0.0 */
typedef struct embrDrvSpiNor
{
    embrHalSpi_t           spi;
    embrHalGpio_t          cs;
    embrDrvSpiNorNowMsFn_t nowMs;
    void                  *pNowCtx;
    uint32_t               transferTimeoutMs;
    uint32_t               programTimeoutMs;
    uint32_t               eraseTimeoutMs;
    embrDrvSpiNorInfo_t    info;
    bool                   bInitialized;
} embrDrvSpiNor_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Probes the flash over SPI (`0x9F` JEDEC ID), decodes its capacity, and
 *        initializes @p pDev. From a task only.
 * @return #EMBR_HAL_OK, #EMBR_HAL_INVALID, #EMBR_HAL_ERROR (missing/invalid
 *         JEDEC ID or > 16 MB), #EMBR_HAL_TIMEOUT, or #EMBR_HAL_BUSY.
 * @since drv_spi_nor 1.0.0
 */
embrHalStatus_t
embrDrvSpiNorInit(embrDrvSpiNor_t *pDev, const embrDrvSpiNorConfig_t *pCfg);

/**
 * @brief Copies the probed JEDEC ID and geometry into @p pInfo. From a task.
 * @since drv_spi_nor 1.0.0
 */
embrHalStatus_t
embrDrvSpiNorGetInfo(const embrDrvSpiNor_t *pDev, embrDrvSpiNorInfo_t *pInfo);

/**
 * @brief Reads Status Register 1 (`0x05`) into @p pStatus. From a task only.
 * @since drv_spi_nor 1.0.0
 */
embrHalStatus_t
embrDrvSpiNorReadStatus(const embrDrvSpiNor_t *pDev, uint8_t *pStatus);

/**
 * @brief Reads @p len bytes starting at @p offset into @p pOut (`0x03`).
 *        From a task only.
 * @return #EMBR_HAL_OK, #EMBR_HAL_INVALID (out of range or NULL),
 *         #EMBR_HAL_BUSY, #EMBR_HAL_TIMEOUT, or #EMBR_HAL_ERROR.
 * @since drv_spi_nor 1.0.0
 */
embrHalStatus_t embrDrvSpiNorRead(
    const embrDrvSpiNor_t *pDev,
    uint32_t               offset,
    void                  *pOut,
    uint32_t               len
);

/**
 * @brief Programs @p len bytes starting at @p offset (`0x02`), splitting
 *        automatically across 256-byte page boundaries. From a task only.
 *
 * The target region must be erased beforehand (programming only clears bits).
 * Each page verifies `WEL` after `WREN` and polls `WIP` until completion.
 *
 * @return #EMBR_HAL_OK, #EMBR_HAL_INVALID, #EMBR_HAL_BUSY, #EMBR_HAL_TIMEOUT,
 *         or #EMBR_HAL_ERROR.
 * @since drv_spi_nor 1.0.0
 */
embrHalStatus_t embrDrvSpiNorProgram(
    const embrDrvSpiNor_t *pDev,
    uint32_t               offset,
    const void            *pData,
    uint32_t               len
);

/**
 * @brief Erases one 4 KB sector starting at @p offset (`0x20`). From a task
 *        only. @p offset must be 4 KB-aligned and inside the flash.
 * @since drv_spi_nor 1.0.0
 */
embrHalStatus_t
embrDrvSpiNorEraseSector(const embrDrvSpiNor_t *pDev, uint32_t offset);

/**
 * @brief Erases one 64 KB block starting at @p offset (`0xD8`). From a task
 *        only. @p offset must be 64 KB-aligned and fit inside the flash.
 * @since drv_spi_nor 1.0.0
 */
embrHalStatus_t
embrDrvSpiNorEraseBlock(const embrDrvSpiNor_t *pDev, uint32_t offset);

/**
 * @brief Erases @p len bytes starting at @p offset, using 64 KB block erases
 *        wherever aligned and 4 KB sector erases otherwise. From a task only.
 *
 * Both @p offset and @p len must be multiples of 4 KB and fit inside the flash;
 * nothing is erased if checks fail.
 *
 * @since drv_spi_nor 1.0.0
 */
embrHalStatus_t
embrDrvSpiNorErase(const embrDrvSpiNor_t *pDev, uint32_t offset, uint32_t len);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_drv_spi_nor */
