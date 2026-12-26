/**
 * @file main.c
 * @brief Exercises the DAC: immediate full-scale writes, a timer-paced DMA
 *        1 kHz sine wave (32 samples at 32 kHz), cancellation, and chaining a
 *        one-shot transfer from the completion callback.
 */

/* ==== Application Includes ================================================ */
#include "pins.h"

/* ==== Library Includes ==================================================== */
#include <embr/example/example.h>
#include <embr/hal/atomic.h>
#include <embr/hal/dac.h>
#include <embr/hal/system.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

/* ==== Constants =========================================================== */

#define DAC_IRQ_PRIO    (5U)
#define SINE_SAMPLES    (32U)
#define SINE_RATE_HZ    (32000U) /**< 32 samples * 1000 Hz = 1 kHz sine. */
#define SINE_CYCLES     (5U)
#define WAIT_TIMEOUT_MS (500U)

/** @brief 32-point full-scale (0..65535) 1 kHz sine wave lookup table. */
static const uint16_t kSine32[SINE_SAMPLES] = {
    32768U, 39160U, 45307U, 50972U, 55938U, 60013U, 63041U, 64905U,
    65535U, 64905U, 63041U, 60013U, 55938U, 50972U, 45307U, 39160U,
    32768U, 26375U, 20228U, 14563U, 9597U,  5522U,  2494U,  630U,
    0U,     630U,   2494U,  5522U,  9597U,  14563U, 20228U, 26375U,
};

static const uint16_t kChainA[4] = {16384U, 32768U, 49152U, 65535U};
static const uint16_t kChainB[4] = {49152U, 32768U, 16384U, 0U};

/* ==== Static Variables ==================================================== */

static embrHalDacObj_t   s_dac;
static volatile uint32_t s_doneCount   = 0U;
static volatile uint32_t s_chainRemain = 0U;
static volatile uint32_t s_chainOk     = 0U;

/* ==== Forward Declarations ================================================ */

static void s_onDone(void *pCtx);
void        DAC_DMA_IRQ_HANDLER(void);

/* ==== Function Implementations ============================================ */

int
main
(
    void
)
{
    embrExampleInit("dac");

    const embrHalDacConfig_t cfg = {
        .pin      = DAC_PIN,
        .irqPrio  = DAC_IRQ_PRIO,
        .pBackend = NULL,
        .doneCb   = s_onDone,
        .pDoneCtx = NULL,
    };
    embrExampleRequire(embrHalDacCreate(&s_dac, &cfg), "dac create");
    const embrHalDac_t *pDac = &s_dac.iface;

    // Immediate full-scale writes: 0, mid-scale, full-scale.
    embrExampleRequire(
        embrHalDacWrite(pDac, 0x0000U) == EMBR_HAL_OK, "write 0"
    );
    embrExampleRequire(
        embrHalDacWrite(pDac, 0x8000U) == EMBR_HAL_OK, "write mid"
    );
    embrExampleRequire(
        embrHalDacWrite(pDac, EMBR_HAL_DAC_FULL_SCALE) == EMBR_HAL_OK,
        "write full"
    );

    // Continuous 1 kHz sine wave via TIM7-paced DMA.
    embrHalAtomicStoreU32Rel(&s_doneCount, 0U);
    embrExampleRequire(
        embrHalDacStart(pDac, kSine32, SINE_SAMPLES, SINE_RATE_HZ, true) ==
            EMBR_HAL_OK,
        "sine start"
    );
    embrExampleRequire(
        embrHalDacWrite(pDac, 0U) == EMBR_HAL_BUSY,
        "write succeeded while DMA active"
    );

    const uint32_t startMs = embrHalSystemGetTickMs();
    while (embrHalAtomicLoadU32Acq(&s_doneCount) < SINE_CYCLES)
    {
        embrExampleRequire(
            (embrHalSystemGetTickMs() - startMs) < WAIT_TIMEOUT_MS,
            "sine DMA timed out"
        );
    }

    embrHalDacCancel(pDac);
    const uint32_t afterCancel = embrHalAtomicLoadU32Acq(&s_doneCount);
    embrHalSystemDelayMs(3U);
    embrExampleRequire(
        embrHalAtomicLoadU32Acq(&s_doneCount) == afterCancel,
        "doneCb ran after cancel"
    );
    embrExamplePrintValue("sine cycles", afterCancel);

    // One-shot transfer chaining the next buffer from inside doneCb.
    embrHalAtomicStoreU32Rel(&s_doneCount, 0U);
    embrHalAtomicStoreU32Rel(&s_chainRemain, 1U);
    embrHalAtomicStoreU32Rel(&s_chainOk, 0U);
    embrExampleRequire(
        embrHalDacStart(pDac, kChainA, 4U, SINE_RATE_HZ, false) == EMBR_HAL_OK,
        "chain start"
    );
    const uint32_t chainMs = embrHalSystemGetTickMs();
    while (embrHalAtomicLoadU32Acq(&s_doneCount) < 2U)
    {
        embrExampleRequire(
            (embrHalSystemGetTickMs() - chainMs) < WAIT_TIMEOUT_MS,
            "chained transfer timed out"
        );
    }
    embrExampleRequire(
        embrHalAtomicLoadU32Acq(&s_chainOk) == 1U, "chain from doneCb failed"
    );

    // Immediate write works again once one-shot completes.
    embrExampleRequire(
        embrHalDacWrite(pDac, 0x8000U) == EMBR_HAL_OK, "post-chain write"
    );
    embrExamplePass();
}

void
DAC_DMA_IRQ_HANDLER
(
    void
)
{
    embrHalDacDmaIrqHandler(&s_dac);
}

/* ==== Static Function Implementations ===================================== */

static void
s_onDone
(
    void *pCtx
)
{
    (void)pCtx;
    const uint32_t count = embrHalAtomicLoadU32Acq(&s_doneCount) + 1U;
    embrHalAtomicStoreU32Rel(&s_doneCount, count);
    if (embrHalAtomicLoadU32Acq(&s_chainRemain) > 0U)
    {
        embrHalAtomicStoreU32Rel(&s_chainRemain, 0U);
        if (embrHalDacStart(&s_dac.iface, kChainB, 4U, SINE_RATE_HZ, false) ==
            EMBR_HAL_OK)
        {
            embrHalAtomicStoreU32Rel(&s_chainOk, 1U);
        }
    }
}
