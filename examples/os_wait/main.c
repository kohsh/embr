/**
 * @file main.c
 * @brief FreeRTOS OS-aware SPI waiting example: while a higher-priority task
 *        sleeps inside embrOsHalSpiTransfer() for a long DMA transfer, a
 *        lower-priority counter task runs and gets most of the CPU time.
 */

/* ==== Application Includes ================================================ */
#include "pins.h"

/* ==== Library Includes ==================================================== */
#include <embr/example/example.h>
#include <embr/hal/atomic.h>
#include <embr/hal/gpio.h>
#include <embr/hal/spi.h>
#include <embr/hal/system.h>
#include <embr/os/os.h>
#include <embr/os_hal/waiter.h>

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Constants =========================================================== */

#define TASKS 2U
/** @brief 12480 bytes at <= 1 MHz takes ~100..150 ms across all six boards. */
#define XFER_BYTES  (12480U)
#define SHORT_BYTES (64U)
#define SPI_MAX_HZ  (1000000U)
#define SPI_IRQ_PRIO                                                           \
    (6U) /**< >= FreeRTOS configMAX_SYSCALL_INTERRUPT_PRIORITY (5). */
#define STACK_BYTES                                                            \
    4096U /**< ESP-IDF prints from the task, which takes 2 KB alone. */
#define COUNTER_PRIORITY (1U)
#define WAITER_PRIORITY  (2U)
#define BASELINE_MS      (100U)

/* ==== Static Variables ==================================================== */

static embrOsTaskObj_t         s_tasks[TASKS];
static EMBR_OS_ALIGNED uint8_t s_stacks[TASKS][STACK_BYTES];
static embrOsHalWaiter_t       s_waiter;
static embrHalSpiObj_t         s_spi;
static embrHalGpioObj_t        s_cs;
static uint8_t                 s_tx[XFER_BYTES];
static EMBR_HAL_DMA_BUFFER(s_rx, XFER_BYTES);
static volatile uint32_t s_counting = 0U;
static volatile uint32_t s_count    = 0U;

/* ==== Forward Declarations ================================================ */

static bool s_start(
    uint32_t          index,
    const char       *pName,
    embrOsTaskEntry_t entry,
    void             *pArg,
    uint8_t           priority
);
static void s_counterTask(void *pArg);
static void s_waiterTask(void *pArg);

/* ==== Function Implementations ============================================ */

int
main
(
    void
)
{
    embrExampleInit("os_wait");

    const bool bOk =
        s_start(0U, "count", s_counterTask, NULL, COUNTER_PRIORITY) &&
        s_start(1U, "wait", s_waiterTask, NULL, WAITER_PRIORITY);
    embrExampleRequire(bOk, "no tasks");

    embrExampleRequire(embrOsKernelRun() == EMBR_OS_OK, "no kernel");
    return 0; // Where it ran already, on ESP-IDF
}

/* ==== Static Function Implementations ===================================== */

static void
s_counterTask
(
    void *pArg
)
{
    (void)pArg;
    for (;;)
    {
        if (embrHalAtomicLoadU32Acq(&s_counting) != 0U)
        {
            const uint32_t n = embrHalAtomicLoadU32Acq(&s_count) + 1U;
            embrHalAtomicStoreU32Rel(&s_count, n);
        }
        else
        {
            (void)embrOsSleepMs(2U);
        }
    }
}

static void
s_waiterTask
(
    void *pArg
)
{
    (void)pArg;

    static const embrHalGpioConfig_t kCsCfg = {
        .pin          = EXAMPLE_WAIT_PIN_CS,
        .mode         = EMBR_HAL_GPIO_MODE_OUTPUT_PP,
        .pull         = EMBR_HAL_GPIO_PULL_NONE,
        .speed        = EMBR_HAL_GPIO_SPEED_HIGH,
        .bInitialHigh = true,
    };
    embrExampleRequire(embrHalGpioCreate(&s_cs, &kCsCfg), "cs create");
    embrExampleRequire(embrOsHalWaiterInit(&s_waiter), "waiter init");

    const embrHalSpiConfig_t spiCfg = {
        .spi      = EXAMPLE_WAIT_SPI,
        .maxHz    = SPI_MAX_HZ,
        .mode     = EMBR_HAL_SPI_MODE_0,
        .pinSck   = EXAMPLE_WAIT_PIN_SCK,
        .pinMosi  = EXAMPLE_WAIT_PIN_MOSI,
        .pinMiso  = EXAMPLE_WAIT_PIN_MISO,
        .bDma     = true,
        .irqPrio  = SPI_IRQ_PRIO,
        .pBackend = EXAMPLE_WAIT_BACKEND,
        .doneCb   = embrOsHalWaiterDone,
        .pDoneCtx = &s_waiter,
    };
    s_pIrqSpi = &s_spi;
    embrExampleRequire(embrHalSpiCreate(&s_spi, &spiCfg), "spi create");

    for (uint32_t i = 0U; i < XFER_BYTES; ++i)
    {
        s_tx[i] = (uint8_t)((i * 7U) ^ 0x3CU);
    }

    // 1. Calibrate how fast the lower-priority counter runs when we sleep.
    embrHalAtomicStoreU32Rel(&s_count, 0U);
    embrHalAtomicStoreU32Rel(&s_counting, 1U);
    // Let counter task wake out of its 2 ms idle sleep before starting window.
    (void)embrOsSleepMs(5U);
    embrHalAtomicStoreU32Rel(&s_count, 0U);
    const uint64_t baseStart = embrOsNowMs64();
    (void)embrOsSleepMs(BASELINE_MS);
    const uint32_t baseMs    = (uint32_t)(embrOsNowMs64() - baseStart);
    const uint32_t baseCount = embrHalAtomicLoadU32Acq(&s_count);
    embrHalAtomicStoreU32Rel(&s_counting, 0U);

    embrExamplePrintValue("base ms", baseMs);
    embrExamplePrintValue("base count", baseCount);
    embrExampleRequire(baseMs > 0U && baseCount > 0U, "counter did not run");

    // 2. Run a long SPI DMA transfer via embrOsHalSpiTransfer() while counter runs.
    memset(s_rx, 0, sizeof s_rx);
    embrHalAtomicStoreU32Rel(&s_count, 0U);
    embrHalAtomicStoreU32Rel(&s_counting, 1U);
    (void)embrOsSleepMs(5U);
    embrHalAtomicStoreU32Rel(&s_count, 0U);

    const uint64_t xferStart = embrOsNowMs64();
    embrHalGpioWrite(&s_cs.iface, false);
    const embrHalStatus_t st = embrOsHalSpiTransfer(
        &s_waiter, &s_spi.iface, s_tx, s_rx, XFER_BYTES, 5000U
    );
    embrHalGpioWrite(&s_cs.iface, true);
    const uint32_t xferMs    = (uint32_t)(embrOsNowMs64() - xferStart);
    const uint32_t xferCount = embrHalAtomicLoadU32Acq(&s_count);
    embrHalAtomicStoreU32Rel(&s_counting, 0U);

    embrExamplePrintValue("xfer ms", xferMs);
    embrExamplePrintValue("xfer count", xferCount);
    embrExampleRequire(st == EMBR_HAL_OK, "os spi transfer failed");
    embrExampleRequire(memcmp(s_tx, s_rx, XFER_BYTES) == 0, "xfer data match");
    embrExampleRequire(xferMs >= 50U, "transfer completed too fast");

    // Counter task must receive at least 70% of the CPU time during the wait.
    const uint64_t lhs = (uint64_t)xferCount * (uint64_t)baseMs * 10ULL;
    const uint64_t rhs = (uint64_t)baseCount * (uint64_t)xferMs * 7ULL;
    embrExampleRequire(lhs >= rhs, "counter task starved while waiting");

    // 3. Timeout cancels the transfer, and a follow-up transfer still succeeds.
    embrHalGpioWrite(&s_cs.iface, false);
    const embrHalStatus_t toSt = embrOsHalSpiTransfer(
        &s_waiter, &s_spi.iface, s_tx, s_rx, XFER_BYTES, 5U
    );
    embrHalGpioWrite(&s_cs.iface, true);
    embrExampleRequire(toSt == EMBR_HAL_TIMEOUT, "expected timeout");

    memset(s_rx, 0, SHORT_BYTES);
    embrHalGpioWrite(&s_cs.iface, false);
    const embrHalStatus_t afterSt = embrOsHalSpiTransfer(
        &s_waiter, &s_spi.iface, s_tx, s_rx, SHORT_BYTES, 1000U
    );
    embrHalGpioWrite(&s_cs.iface, true);
    embrExampleRequire(afterSt == EMBR_HAL_OK, "post-timeout transfer");
    embrExampleRequire(
        memcmp(s_tx, s_rx, SHORT_BYTES) == 0, "post-timeout data"
    );

    embrExamplePass();
}

/** @brief Starts one of the tasks above. */
static bool
s_start
(
    uint32_t          index,
    const char       *pName,
    embrOsTaskEntry_t entry,
    void             *pArg,
    uint8_t           priority
)
{
    const embrOsTaskConfig_t config = {
        .pName = pName, .entry = entry, .pArg = pArg, .priority = priority};
    return embrOsTaskStart(
               &s_tasks[index], &config, s_stacks[index], STACK_BYTES
           ) == EMBR_OS_OK;
}
