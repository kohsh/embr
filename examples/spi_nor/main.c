/**
 * @file main.c
 * @brief External 25-series SPI NOR flash example: identify JEDEC ID, erase
 *        4 KB sector and 64 KB block, program across 256-byte pages, read back,
 *        and verify invalid/unenabled operations are rejected.
 */

/* ==== Application Includes ================================================ */
#include "pins.h"

/* ==== Library Includes ==================================================== */
#include <embr/drv/spi_nor/spi_nor.h>
#include <embr/example/example.h>
#include <embr/hal/gpio.h>
#include <embr/hal/spi.h>
#include <embr/hal/system.h>

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Constants =========================================================== */

#define XPAGE_OFFSET (200U)
#define XPAGE_LEN    (600U)
#define BLOCK_OFFSET (65536U)

/* ==== Static Variables ==================================================== */

static embrHalSpiObj_t  s_spi;
static embrHalGpioObj_t s_cs;
static embrDrvSpiNor_t  s_nor;
static uint8_t          s_tx[XPAGE_LEN];
static uint8_t          s_rx[XPAGE_LEN];

/* ==== Forward Declarations ================================================ */

static uint32_t s_nowMs(void *pCtx);

/* ==== Function Implementations ============================================ */

int
main
(
    void
)
{
    embrExampleInit("spi_nor");

    static const embrHalSpiConfig_t kSpiCfg = {
        .spi     = EXAMPLE_NOR_SPI,
        .maxHz   = 8000000U,
        .mode    = EMBR_HAL_SPI_MODE_0,
        .pinSck  = EXAMPLE_NOR_PIN_SCK,
        .pinMosi = EXAMPLE_NOR_PIN_MOSI,
        .pinMiso = EXAMPLE_NOR_PIN_MISO,
        .bDma    = false,
        .irqPrio = 6U,
    };
    static const embrHalGpioConfig_t kCsCfg = {
        .pin          = EXAMPLE_NOR_PIN_CS,
        .mode         = EMBR_HAL_GPIO_MODE_OUTPUT_PP,
        .pull         = EMBR_HAL_GPIO_PULL_NONE,
        .speed        = EMBR_HAL_GPIO_SPEED_HIGH,
        .bInitialHigh = true,
    };
    embrExampleRequire(embrHalSpiCreate(&s_spi, &kSpiCfg), "spi create");
    embrExampleRequire(embrHalGpioCreate(&s_cs, &kCsCfg), "cs create");

    const embrDrvSpiNorConfig_t norCfg = {
        .spi               = s_spi.iface,
        .cs                = s_cs.iface,
        .nowMs             = s_nowMs,
        .pNowCtx           = NULL,
        .transferTimeoutMs = 500U,
        .programTimeoutMs  = 500U,
        .eraseTimeoutMs    = 5000U,
    };
    embrExampleRequire(
        embrDrvSpiNorInit(&s_nor, &norCfg) == EMBR_HAL_OK, "init"
    );

    embrDrvSpiNorInfo_t info;
    embrExampleRequire(
        embrDrvSpiNorGetInfo(&s_nor, &info) == EMBR_HAL_OK, "get info"
    );
    embrExamplePrintValue("jedec manufacturer", info.manufacturer);
    embrExamplePrintValue("flash bytes", info.sizeBytes);
    embrExampleRequire(
        info.manufacturer == 0xEFU && info.sizeBytes == (4U * 1024U * 1024U),
        "jedec id"
    );

    // 1. Erase 4 KB sector 0 and verify erased.
    embrExampleRequire(
        embrDrvSpiNorEraseSector(&s_nor, 0U) == EMBR_HAL_OK, "erase 4k"
    );
    memset(s_rx, 0, sizeof s_rx);
    embrExampleRequire(
        embrDrvSpiNorRead(&s_nor, XPAGE_OFFSET, s_rx, XPAGE_LEN) == EMBR_HAL_OK,
        "read erased"
    );
    for (uint32_t i = 0U; i < XPAGE_LEN; ++i)
    {
        embrExampleRequire(s_rx[i] == 0xFFU, "sector not erased");
    }

    // 2. Program 600 bytes starting at offset 200 (crosses 4 x 256-byte pages).
    for (uint32_t i = 0U; i < XPAGE_LEN; ++i)
    {
        s_tx[i] = (uint8_t)((i * 13U) ^ 0xA5U);
    }
    embrExampleRequire(
        embrDrvSpiNorProgram(&s_nor, XPAGE_OFFSET, s_tx, XPAGE_LEN) ==
            EMBR_HAL_OK,
        "program across pages"
    );
    memset(s_rx, 0, sizeof s_rx);
    embrExampleRequire(
        embrDrvSpiNorRead(&s_nor, XPAGE_OFFSET, s_rx, XPAGE_LEN) == EMBR_HAL_OK,
        "read back"
    );
    embrExampleRequire(memcmp(s_tx, s_rx, XPAGE_LEN) == 0, "data match");

    // Verify surrounding bytes stayed 0xFF (no page wrap).
    uint8_t guard = 0U;
    embrExampleRequire(
        embrDrvSpiNorRead(&s_nor, XPAGE_OFFSET - 1U, &guard, 1U) ==
                EMBR_HAL_OK &&
            guard == 0xFFU,
        "guard before"
    );
    embrExampleRequire(
        embrDrvSpiNorRead(&s_nor, XPAGE_OFFSET + XPAGE_LEN, &guard, 1U) ==
                EMBR_HAL_OK &&
            guard == 0xFFU,
        "guard after"
    );

    // 3. Program & erase a 64 KB block, then verify AND-only bit clearing.
    const uint8_t b1 = 0xF0U;
    const uint8_t b2 = 0x3CU;
    embrExampleRequire(
        embrDrvSpiNorEraseBlock(&s_nor, BLOCK_OFFSET) == EMBR_HAL_OK,
        "erase 64k"
    );
    embrExampleRequire(
        embrDrvSpiNorProgram(&s_nor, BLOCK_OFFSET, &b1, 1U) == EMBR_HAL_OK &&
            embrDrvSpiNorProgram(&s_nor, BLOCK_OFFSET, &b2, 1U) == EMBR_HAL_OK,
        "and-only program"
    );
    uint8_t got = 0U;
    embrExampleRequire(
        embrDrvSpiNorRead(&s_nor, BLOCK_OFFSET, &got, 1U) == EMBR_HAL_OK &&
            got == (uint8_t)(b1 & b2),
        "and-only bit clear"
    );

    // 4. Reject invalid ranges/alignments and verify raw write without WREN is rejected.
    embrExampleRequire(
        embrDrvSpiNorRead(&s_nor, info.sizeBytes, &got, 1U) == EMBR_HAL_INVALID,
        "reject read past end"
    );
    embrExampleRequire(
        embrDrvSpiNorProgram(&s_nor, info.sizeBytes - 2U, s_tx, 4U) ==
            EMBR_HAL_INVALID,
        "reject program past end"
    );
    embrExampleRequire(
        embrDrvSpiNorEraseSector(&s_nor, 1U) == EMBR_HAL_INVALID,
        "reject unaligned 4k"
    );
    embrExampleRequire(
        embrDrvSpiNorEraseBlock(&s_nor, 4096U) == EMBR_HAL_INVALID,
        "reject unaligned 64k"
    );

    // Raw Page Program without WREN must be refused by the flash chip.
    const uint8_t rawPp[5] = {0x02U, 0x01U, 0x00U, 0x01U, 0x00U};
    embrHalGpioWrite(&s_cs.iface, false);
    embrExampleRequire(
        embrHalSpiTransfer(&s_spi.iface, rawPp, NULL, 5U, 500U) == EMBR_HAL_OK,
        "raw pp transfer"
    );
    embrHalGpioWrite(&s_cs.iface, true);
    embrExampleRequire(
        embrDrvSpiNorRead(&s_nor, BLOCK_OFFSET + 1U, &got, 1U) == EMBR_HAL_OK &&
            got == 0xFFU,
        "write without wren ignored"
    );

    embrExamplePass();
}

/* ==== Static Function Implementations ===================================== */

static uint32_t
s_nowMs
(
    void *pCtx
)
{
    (void)pCtx;
    return embrHalSystemGetTickMs();
}
