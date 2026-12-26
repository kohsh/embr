/**
 * @file main.c
 * @brief Bidirectional SPI example: all four modes, blocking and DMA full
 *        duplex, NULL directions, 70016-byte split DMA transfer, cancellation,
 *        and a 100-transfer chain started from the completion callback.
 */

/* ==== Application Includes ================================================ */
#include "pins.h"

/* ==== Library Includes ==================================================== */
#include <embr/example/example.h>
#include <embr/hal/atomic.h>
#include <embr/hal/gpio.h>
#include <embr/hal/spi.h>
#include <embr/hal/system.h>

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Constants =========================================================== */

#define SMALL_LEN    (64U)
#define BIG_LEN      (70016U)
#define CHAIN_COUNT  (100U)
#define CHAIN_LEN    (64U)
#define SPI_FAST_HZ  (8000000U)
#define SPI_SLOW_HZ  (1000000U)
#define SPI_IRQ_PRIO (6U)

/* ==== Static Variables ==================================================== */

static embrHalSpiObj_t  s_spi;
static embrHalGpioObj_t s_cs;
static uint8_t          s_smallTx[SMALL_LEN];
static EMBR_HAL_DMA_BUFFER(s_smallRx, SMALL_LEN);
static EMBR_HAL_DMA_BUFFER(s_bigRx, BIG_LEN);

#if EXAMPLE_SPI_TX_IN_RAM
static uint8_t              s_bigTx[BIG_LEN];
static const uint8_t *const s_pBigTx = s_bigTx;
#else
// Keep the 70 KB TX pattern in flash so STM32 128 KB SRAM holds s_bigRx easily.
#define PAT16(b)                                                               \
    (uint8_t)(((b) + 0U) ^ 0x5AU), (uint8_t)(((b) + 1U) ^ 0x5AU),              \
        (uint8_t)(((b) + 2U) ^ 0x5AU), (uint8_t)(((b) + 3U) ^ 0x5AU),          \
        (uint8_t)(((b) + 4U) ^ 0x5AU), (uint8_t)(((b) + 5U) ^ 0x5AU),          \
        (uint8_t)(((b) + 6U) ^ 0x5AU), (uint8_t)(((b) + 7U) ^ 0x5AU),          \
        (uint8_t)(((b) + 8U) ^ 0x5AU), (uint8_t)(((b) + 9U) ^ 0x5AU),          \
        (uint8_t)(((b) + 10U) ^ 0x5AU), (uint8_t)(((b) + 11U) ^ 0x5AU),        \
        (uint8_t)(((b) + 12U) ^ 0x5AU), (uint8_t)(((b) + 13U) ^ 0x5AU),        \
        (uint8_t)(((b) + 14U) ^ 0x5AU), (uint8_t)(((b) + 15U) ^ 0x5AU)
#define PAT64(b)                                                               \
    PAT16((b) + 0U), PAT16((b) + 16U), PAT16((b) + 32U), PAT16((b) + 48U)
#define PAT256(b)                                                              \
    PAT64((b) + 0U), PAT64((b) + 64U), PAT64((b) + 128U), PAT64((b) + 192U)
#define PAT1024(b)                                                             \
    PAT256((b) + 0U), PAT256((b) + 256U), PAT256((b) + 512U), PAT256((b) + 768U)
#define PAT4096(b)                                                             \
    PAT1024((b) + 0U), PAT1024((b) + 1024U), PAT1024((b) + 2048U),             \
        PAT1024((b) + 3072U)
#define PAT16384(b)                                                            \
    PAT4096((b) + 0U), PAT4096((b) + 4096U), PAT4096((b) + 8192U),             \
        PAT4096((b) + 12288U)

static const uint8_t s_bigTx[BIG_LEN] = {
    PAT16384(0U),    PAT16384(16384U), PAT16384(32768U), PAT16384(49152U),
    PAT4096(65536U), PAT256(69632U),   PAT64(69888U),    PAT16(69952U),
    PAT16(69968U),   PAT16(69984U),    PAT16(70000U),
};
static const uint8_t *const s_pBigTx = s_bigTx;
#endif

static volatile uint32_t s_doneCount  = 0U;
static volatile uint32_t s_doneStatus = 0U;
static volatile uint32_t s_legacyDone = 0U;

// State for the 100-transfer callback chain.
static volatile uint32_t s_chainActive = 0U;
static volatile uint32_t s_chainIndex  = 0U;
static volatile uint32_t s_chainError  = 0U;
static uint8_t           s_chainTx[CHAIN_LEN];
static EMBR_HAL_DMA_BUFFER(s_chainRx, CHAIN_LEN);

/* ==== Forward Declarations ================================================ */

static void s_doneCb(void *pCtx, embrHalStatus_t status);
static void s_legacyTxCpltCb(void *pCtx);
static void s_openSpi(embrHalSpiMode_t mode, uint32_t maxHz, bool bDma);
static bool s_waitDone(uint32_t expected, uint32_t timeoutMs);

/* ==== Function Implementations ============================================ */

int
main
(
    void
)
{
    embrExampleInit("spi");

    static const embrHalGpioConfig_t kCsCfg = {
        .pin          = EXAMPLE_SPI_PIN_CS,
        .mode         = EMBR_HAL_GPIO_MODE_OUTPUT_PP,
        .pull         = EMBR_HAL_GPIO_PULL_NONE,
        .speed        = EMBR_HAL_GPIO_SPEED_HIGH,
        .bInitialHigh = true,
    };
    embrExampleRequire(embrHalGpioCreate(&s_cs, &kCsCfg), "cs create");

#if EXAMPLE_SPI_TX_IN_RAM
    for (uint32_t i = 0U; i < BIG_LEN; ++i)
    {
        s_bigTx[i] = (uint8_t)((i & 0xFFU) ^ 0x5AU);
    }
#endif
    for (uint32_t i = 0U; i < SMALL_LEN; ++i)
    {
        s_smallTx[i] = (uint8_t)(0x10U + i);
    }

    // 1. All four SPI modes (blocking) + verify DMA returns UNSUPPORTED without bDma.
    for (uint32_t m = 0U; m <= 3U; ++m)
    {
        s_openSpi((embrHalSpiMode_t)m, SPI_FAST_HZ, false);
        memset(s_smallRx, 0, sizeof s_smallRx);
        embrHalGpioWrite(&s_cs.iface, false);
        const embrHalStatus_t st = embrHalSpiTransfer(
            &s_spi.iface, s_smallTx, s_smallRx, SMALL_LEN, 1000U
        );
        embrHalGpioWrite(&s_cs.iface, true);
        embrExampleRequire(st == EMBR_HAL_OK, "blocking mode transfer");
        embrExampleRequire(
            memcmp(s_smallTx, s_smallRx, SMALL_LEN) == 0, "mode loopback match"
        );
        if (m == 0U)
        {
            embrExampleRequire(
                embrHalSpiStart(
                    &s_spi.iface, s_smallTx, s_smallRx, SMALL_LEN
                ) == EMBR_HAL_UNSUPPORTED,
                "start without dma"
            );
        }
    }
    embrExamplePrint("all 4 modes ok");

    // 2. NULL directions (blocking).
    s_openSpi(EMBR_HAL_SPI_MODE_0, SPI_FAST_HZ, true);
    memset(s_smallRx, 0, sizeof s_smallRx);
    embrHalGpioWrite(&s_cs.iface, false);
    embrExampleRequire(
        embrHalSpiTransfer(&s_spi.iface, NULL, s_smallRx, SMALL_LEN, 1000U) ==
            EMBR_HAL_OK,
        "blocking null tx"
    );
    embrHalGpioWrite(&s_cs.iface, true);
    for (uint32_t i = 0U; i < SMALL_LEN; ++i)
    {
        embrExampleRequire(s_smallRx[i] == 0xFFU, "blocking null tx 0xFF");
    }

    embrHalGpioWrite(&s_cs.iface, false);
    embrExampleRequire(
        embrHalSpiTransfer(&s_spi.iface, s_smallTx, NULL, SMALL_LEN, 1000U) ==
            EMBR_HAL_OK,
        "blocking null rx"
    );
    embrHalGpioWrite(&s_cs.iface, true);

    embrHalGpioWrite(&s_cs.iface, false);
    embrExampleRequire(
        embrHalSpiTransfer(&s_spi.iface, NULL, NULL, 16U, 1000U) == EMBR_HAL_OK,
        "blocking both null"
    );
    embrHalGpioWrite(&s_cs.iface, true);

    // 3. DMA NULL directions.
    memset(s_smallRx, 0, sizeof s_smallRx);
    embrHalAtomicStoreU32Rel(&s_doneCount, 0U);
    embrHalGpioWrite(&s_cs.iface, false);
    embrExampleRequire(
        embrHalSpiStart(&s_spi.iface, NULL, s_smallRx, SMALL_LEN) ==
            EMBR_HAL_OK,
        "dma null tx start"
    );
    embrExampleRequire(s_waitDone(1U, 2000U), "dma null tx wait");
    for (uint32_t i = 0U; i < SMALL_LEN; ++i)
    {
        embrExampleRequire(s_smallRx[i] == 0xFFU, "dma null tx 0xFF");
    }

    embrHalAtomicStoreU32Rel(&s_doneCount, 0U);
    embrHalGpioWrite(&s_cs.iface, false);
    embrExampleRequire(
        embrHalSpiStart(&s_spi.iface, s_smallTx, NULL, SMALL_LEN) ==
            EMBR_HAL_OK,
        "dma null rx start"
    );
    embrExampleRequire(s_waitDone(1U, 2000U), "dma null rx wait");
    embrExamplePrint("null directions ok");

    // 4. 70016-byte full-duplex DMA transfer (split across chunks in ISR).
    memset(s_bigRx, 0, sizeof s_bigRx);
    embrHalAtomicStoreU32Rel(&s_doneCount, 0U);
    embrHalGpioWrite(&s_cs.iface, false);
    embrExampleRequire(
        embrHalSpiStart(&s_spi.iface, s_pBigTx, s_bigRx, BIG_LEN) ==
            EMBR_HAL_OK,
        "70016 start"
    );
    embrExampleRequire(
        embrHalSpiStart(&s_spi.iface, s_smallTx, s_smallRx, SMALL_LEN) ==
            EMBR_HAL_BUSY,
        "busy during 70016"
    );
    embrExampleRequire(s_waitDone(1U, 5000U), "70016 wait");
    embrExampleRequire(
        (embrHalStatus_t)embrHalAtomicLoadU32Acq(&s_doneStatus) == EMBR_HAL_OK,
        "70016 status"
    );
    embrExampleRequire(
        memcmp(s_pBigTx, s_bigRx, BIG_LEN) == 0, "70016 data match"
    );
    embrExamplePrint("70016 bytes dma ok");

    // 5. Cancel an in-flight slow DMA transfer; callback must not run after.
    s_openSpi(EMBR_HAL_SPI_MODE_0, SPI_SLOW_HZ, true);
    embrHalAtomicStoreU32Rel(&s_doneCount, 0U);
    embrHalGpioWrite(&s_cs.iface, false);
    embrExampleRequire(
        embrHalSpiStart(&s_spi.iface, s_pBigTx, s_bigRx, BIG_LEN) ==
            EMBR_HAL_OK,
        "cancel target start"
    );
    embrHalSystemDelayMs(5U);
    embrExampleRequire(
        embrHalAtomicLoadU32Acq(&s_doneCount) == 0U, "finished before cancel"
    );
    embrHalSpiCancel(&s_spi.iface);
    embrHalGpioWrite(&s_cs.iface, true);
    embrHalSystemDelayMs(15U);
    embrExampleRequire(
        embrHalAtomicLoadU32Acq(&s_doneCount) == 0U, "callback ran after cancel"
    );

    // Bus must be usable immediately after cancel.
    s_openSpi(EMBR_HAL_SPI_MODE_0, SPI_FAST_HZ, true);
    memset(s_smallRx, 0, sizeof s_smallRx);
    embrHalAtomicStoreU32Rel(&s_doneCount, 0U);
    embrHalGpioWrite(&s_cs.iface, false);
    embrExampleRequire(
        embrHalSpiStart(&s_spi.iface, s_smallTx, s_smallRx, SMALL_LEN) ==
            EMBR_HAL_OK,
        "post-cancel start"
    );
    embrExampleRequire(s_waitDone(1U, 2000U), "post-cancel wait");
    embrExampleRequire(
        memcmp(s_smallTx, s_smallRx, SMALL_LEN) == 0, "post-cancel data"
    );
    embrExamplePrint("cancel ok");

    // 6. Chain of 100 transfers started from inside doneCb.
    embrHalAtomicStoreU32Rel(&s_doneCount, 0U);
    embrHalAtomicStoreU32Rel(&s_chainIndex, 0U);
    embrHalAtomicStoreU32Rel(&s_chainError, 0U);
    embrHalAtomicStoreU32Rel(&s_chainActive, 1U);
    memset(s_chainTx, 0x01, sizeof s_chainTx);
    memset(s_chainRx, 0, sizeof s_chainRx);
    embrHalGpioWrite(&s_cs.iface, false);
    embrExampleRequire(
        embrHalSpiStart(&s_spi.iface, s_chainTx, s_chainRx, CHAIN_LEN) ==
            EMBR_HAL_OK,
        "chain start 0"
    );
    embrExampleRequire(s_waitDone(CHAIN_COUNT, 5000U), "chain wait");
    embrHalAtomicStoreU32Rel(&s_chainActive, 0U);
    embrExampleRequire(
        embrHalAtomicLoadU32Acq(&s_chainError) == 0U, "chain callback error"
    );
    embrExamplePrint("chain 100 ok");

    // 7. Legacy embrHalSpiTransmit() and embrHalSpiTransmitDma() compatibility.
    embrHalAtomicStoreU32Rel(&s_legacyDone, 0U);
    embrHalGpioWrite(&s_cs.iface, false);
    embrExampleRequire(
        embrHalSpiTransmit(&s_spi.iface, s_smallTx, SMALL_LEN, 1000U),
        "legacy transmit"
    );
    embrHalGpioWrite(&s_cs.iface, true);

    embrHalGpioWrite(&s_cs.iface, false);
    embrExampleRequire(
        embrHalSpiTransmitDma(&s_spi.iface, s_smallTx, SMALL_LEN),
        "legacy transmit dma"
    );
    const uint32_t t0 = embrHalSystemGetTickMs();
    while (embrHalAtomicLoadU32Acq(&s_legacyDone) == 0U)
    {
        embrExampleRequire(
            (embrHalSystemGetTickMs() - t0) < 2000U, "legacy dma timeout"
        );
    }
    embrExamplePrint("legacy ok");

    embrExamplePass();
}

/* ==== Static Function Implementations ===================================== */

static void
s_doneCb
(
    void           *pCtx,
    embrHalStatus_t status
)
{
    (void)pCtx;
    // Raise CS right inside the completion callback once the last bit has left.
    embrHalGpioWrite(&s_cs.iface, true);
    embrHalAtomicStoreU32Rel(&s_doneStatus, (uint32_t)status);

    if (embrHalAtomicLoadU32Acq(&s_chainActive) != 0U)
    {
        const uint32_t idx = embrHalAtomicLoadU32Acq(&s_chainIndex);
        if (status != EMBR_HAL_OK ||
            memcmp(s_chainTx, s_chainRx, CHAIN_LEN) != 0)
        {
            embrHalAtomicStoreU32Rel(&s_chainError, 1U);
        }
        const uint32_t next = idx + 1U;
        embrHalAtomicStoreU32Rel(&s_chainIndex, next);
        embrHalAtomicStoreU32Rel(&s_doneCount, next);
        if (next < CHAIN_COUNT && embrHalAtomicLoadU32Acq(&s_chainError) == 0U)
        {
            memset(s_chainTx, (int)((next + 1U) & 0xFFU), CHAIN_LEN);
            memset(s_chainRx, 0, CHAIN_LEN);
            embrHalGpioWrite(&s_cs.iface, false);
            if (embrHalSpiStart(
                    &s_spi.iface, s_chainTx, s_chainRx, CHAIN_LEN
                ) != EMBR_HAL_OK)
            {
                embrHalGpioWrite(&s_cs.iface, true);
                embrHalAtomicStoreU32Rel(&s_chainError, 2U);
            }
        }
        return;
    }

    const uint32_t count = embrHalAtomicLoadU32Acq(&s_doneCount) + 1U;
    embrHalAtomicStoreU32Rel(&s_doneCount, count);
}

static void
s_legacyTxCpltCb
(
    void *pCtx
)
{
    (void)pCtx;
    embrHalGpioWrite(&s_cs.iface, true);
    embrHalAtomicStoreU32Rel(&s_legacyDone, 1U);
}

static void
s_openSpi
(
    embrHalSpiMode_t mode,
    uint32_t         maxHz,
    bool             bDma
)
{
    const embrHalSpiConfig_t cfg = {
        .spi        = EXAMPLE_SPI_ID,
        .maxHz      = maxHz,
        .mode       = mode,
        .pinSck     = EXAMPLE_SPI_PIN_SCK,
        .pinMosi    = EXAMPLE_SPI_PIN_MOSI,
        .pinMiso    = EXAMPLE_SPI_PIN_MISO,
        .bDma       = bDma,
        .irqPrio    = SPI_IRQ_PRIO,
        .pBackend   = EXAMPLE_SPI_BACKEND,
        .txCpltCb   = s_legacyTxCpltCb,
        .pTxCpltCtx = NULL,
        .doneCb     = s_doneCb,
        .pDoneCtx   = NULL,
    };
    s_pIrqSpi = &s_spi;
    embrExampleRequire(embrHalSpiCreate(&s_spi, &cfg), "spi create");
}

static bool
s_waitDone
(
    uint32_t expected,
    uint32_t timeoutMs
)
{
    const uint32_t start = embrHalSystemGetTickMs();
    while (embrHalAtomicLoadU32Acq(&s_doneCount) < expected)
    {
        if ((embrHalSystemGetTickMs() - start) >= timeoutMs)
        {
            return false;
        }
    }
    return true;
}
