/**
 * @file main.c
 * @brief Three voltages: read one by one, scanned together, and a thousand scans in the
 *        background. One pin is at 2.5 V, one rises slowly, one is at 0.3 V.
 */

/* ==== Application Includes ================================================ */
#include "pins.h"

/* ==== Library Includes ==================================================== */
#include <embr/example/example.h>
#include <embr/hal/atomic.h>
#include <embr/hal/dma.h>
#include <embr/hal/system.h>

/* ==== Constants =========================================================== */

#define PINS          3U
#define SCANS         1000U
#define SAMPLE_NS     5000U
#define HIGH_MV       2500U
#define LOW_MV        300U
#define ERROR_MV      15U /**< More than any of these twins' rounding. */
#define SHORT_SCANS   10U
#define SHORT_BATCHES 20U

/* ==== Global Variables ==================================================== */

embrHalAdcObj_t g_exampleAdc;

/* ==== Static Variables ==================================================== */

static EMBR_HAL_DMA_BUFFER(s_values, SCANS * PINS * sizeof(uint16_t));
static volatile uint32_t s_done   = 0U; /**< Calls of s_onDone(). */
static volatile uint32_t s_failed = 0U;
static volatile uint32_t s_again  = 0U; /**< Batches that s_onDone() starts. */

/* ==== Forward Declarations ================================================ */

static void               s_open(const void *pBackend);
static void               s_refusals(void);
static void               s_oneByOne(void);
static void               s_batch(void);
static void               s_chain(void);
static void               s_cancel(void);
static void               s_waitDone(uint32_t count);
static bool               s_isAbout(uint16_t value, uint32_t millivolts);
static volatile uint16_t *s_pValues(void);
static void               s_onDone(void *pCtx, embrHalStatus_t status);

/* ==== Function Implementations ============================================ */

int
main
(
    void
)
{
    embrExampleInit("adc");
    s_refusals();
    s_open(EXAMPLE_ADC_BACKEND);
    s_oneByOne();
    s_batch();
    s_chain();
    s_cancel();
#ifdef EXAMPLE_ADC_DMA_HANDLER
    s_open(NULL); // The same without DMA: an interrupt for each value
    s_batch();
    s_chain();
    s_cancel();
#endif
    embrExamplePass();
}

/* ==== Static Function Implementations ===================================== */

static void
s_open
(
    const void *pBackend
)
{
    static const embrHalPin_t kPins[PINS] = {
        EXAMPLE_ADC_PIN_HIGH, EXAMPLE_ADC_PIN_RISING, EXAMPLE_ADC_PIN_LOW};
    const embrHalAdcConfig_t config = {
        .unit     = EXAMPLE_ADC_UNIT,
        .pPins    = kPins,
        .pinCount = PINS,
        .sampleNs = SAMPLE_NS,
        .irqPrio  = 5U,
        .doneCb   = s_onDone,
        .pBackend = pBackend,
    };
    embrExampleRequire(embrHalAdcCreate(&g_exampleAdc, &config), "no ADC");
}

/** @brief A pin without an ADC, and a unit that the chip hasn't got. */
static void
s_refusals
(
    void
)
{
    static const embrHalPin_t kNone  = EXAMPLE_ADC_PIN_NONE;
    static const embrHalPin_t kHigh  = EXAMPLE_ADC_PIN_HIGH;
    embrHalAdcConfig_t        config = {
        .unit = EXAMPLE_ADC_UNIT, .pPins = &kNone, .pinCount = 1U};
    embrExampleRequire(
        !embrHalAdcCreate(&g_exampleAdc, &config), "a pin without an ADC"
    );
    config.pPins = &kHigh;
    config.unit  = 9U;
    embrExampleRequire(
        !embrHalAdcCreate(&g_exampleAdc, &config), "a unit that isn't there"
    );
}

static void
s_oneByOne
(
    void
)
{
    const embrHalAdc_t *pAdc = &g_exampleAdc.iface;
    uint16_t            high = 0U;
    uint16_t            low  = 0U;
    embrExampleRequire(
        embrHalAdcRead(pAdc, 0U, &high, 10U) == EMBR_HAL_OK &&
            embrHalAdcRead(pAdc, 2U, &low, 10U) == EMBR_HAL_OK,
        "it doesn't read"
    );
    embrExamplePrintValue("high, mV", embrHalAdcToMillivolts(pAdc, high));
    embrExamplePrintValue("low, mV", embrHalAdcToMillivolts(pAdc, low));
    embrExampleRequire(
        s_isAbout(high, HIGH_MV) && s_isAbout(low, LOW_MV), "wrong voltages"
    );

    uint16_t first[PINS] = {0U};
    uint16_t then[PINS]  = {0U};
    embrExampleRequire(
        embrHalAdcScan(pAdc, first, 10U) == EMBR_HAL_OK, "it doesn't scan"
    );
    embrHalSystemDelayMs(50U);
    embrExampleRequire(
        embrHalAdcScan(pAdc, then, 10U) == EMBR_HAL_OK, "it doesn't scan again"
    );
    embrExampleRequire(
        s_isAbout(first[0], HIGH_MV) && s_isAbout(first[2], LOW_MV) &&
            s_isAbout(then[0], HIGH_MV) && s_isAbout(then[2], LOW_MV),
        "a scan in the wrong order"
    );
    embrExampleRequire(then[1] > first[1], "the slow one doesn't rise");
}

/** @brief Every value in its place, none twice, none lost, and evenly spaced. */
static void
s_batch
(
    void
)
{
    const embrHalAdc_t *pAdc = &g_exampleAdc.iface;
    embrHalAtomicStoreU32Rel(&s_done, 0U);
    const uint32_t start = embrHalSystemGetTickMs();
    embrExampleRequire(
        embrHalAdcStart(pAdc, (uint16_t *)(void *)s_values, SCANS) ==
            EMBR_HAL_OK,
        "the batch doesn't start"
    );
    uint16_t one = 0U;
    embrExampleRequire(
        embrHalAdcStart(pAdc, (uint16_t *)(void *)s_values, 1U) ==
                EMBR_HAL_BUSY &&
            embrHalAdcRead(pAdc, 0U, &one, 1U) == EMBR_HAL_BUSY,
        "two at once"
    );
    s_waitDone(1U);
    const uint32_t tookMs = embrHalSystemGetTickMs() - start;
    embrExamplePrintValue("a batch, ms", tookMs);
    embrExampleRequire(
        tookMs + 1U >= (SCANS * PINS * SAMPLE_NS) / 1000000U,
        "it sampled for too short a time"
    );

    const volatile uint16_t *pValues = s_pValues();
    for (uint32_t i = 0U; i < SCANS; ++i)
    {
        const volatile uint16_t *pScan = &pValues[i * PINS];
        embrExampleRequire(
            s_isAbout(pScan[0], HIGH_MV) && s_isAbout(pScan[2], LOW_MV),
            "a value in the wrong place"
        );
        embrExampleRequire(
            i == 0U || pScan[1] >= pScan[1 - (int32_t)PINS],
            "a value out of order"
        );
    }
    const uint32_t first  = pValues[1];
    const uint32_t middle = pValues[((SCANS / 2U) * PINS) + 1U];
    const uint32_t last   = pValues[((SCANS - 1U) * PINS) + 1U];
    const uint32_t half   = (last - first) / 2U;
    const uint32_t error  = 32U; // Two of the converter's steps
    embrExampleRequire(last > first, "the slow one doesn't rise");
    embrExampleRequire(
        middle + error >= first + half && middle <= first + half + error,
        "the values aren't evenly spaced"
    );
}

/** @brief The callback starts the next batch. */
static void
s_chain
(
    void
)
{
    embrHalAtomicStoreU32Rel(&s_done, 0U);
    embrHalAtomicStoreU32Rel(&s_again, SHORT_BATCHES - 1U);
    embrExampleRequire(
        embrHalAdcStart(
            &g_exampleAdc.iface, (uint16_t *)(void *)s_values, SHORT_SCANS
        ) == EMBR_HAL_OK,
        "the chain doesn't start"
    );
    s_waitDone(SHORT_BATCHES);
    embrExampleRequire(
        s_isAbout(s_pValues()[0], HIGH_MV) && s_isAbout(s_pValues()[2], LOW_MV),
        "the chain's values are wrong"
    );
    embrExamplePrint("20 batches, each started by the one before");
}

static void
s_cancel
(
    void
)
{
    const embrHalAdc_t *pAdc = &g_exampleAdc.iface;
    embrHalAtomicStoreU32Rel(&s_done, 0U);
    embrExampleRequire(
        embrHalAdcStart(pAdc, (uint16_t *)(void *)s_values, SCANS) ==
            EMBR_HAL_OK,
        "it doesn't start"
    );
    embrHalSystemDelayMs(2U);
    embrHalAdcCancel(pAdc);
    const uint16_t untouched         = 0x1234U;
    s_pValues()[(SCANS * PINS) - 1U] = untouched;
    embrHalSystemDelayMs(100U);
    embrExampleRequire(
        embrHalAtomicLoadU32Acq(&s_done) == 0U &&
            s_pValues()[(SCANS * PINS) - 1U] == untouched,
        "it went on after a cancel"
    );
    uint16_t high = 0U;
    embrExampleRequire(
        embrHalAdcRead(pAdc, 0U, &high, 10U) == EMBR_HAL_OK &&
            s_isAbout(high, HIGH_MV),
        "it doesn't read after a cancel"
    );
    embrExamplePrint("cancelled");
}

static void
s_waitDone
(
    uint32_t count
)
{
    const uint32_t start = embrHalSystemGetTickMs();
    while (embrHalAtomicLoadU32Acq(&s_done) < count)
    {
        embrExampleRequire(
            embrHalAtomicLoadU32Acq(&s_failed) == 0U, "a batch failed"
        );
        embrExampleRequire(
            embrHalSystemGetTickMs() - start < 500U, "a batch never ends"
        );
    }
}

static bool
s_isAbout
(
    uint16_t value,
    uint32_t millivolts
)
{
    const uint32_t is = embrHalAdcToMillivolts(&g_exampleAdc.iface, value);
    return is + ERROR_MV >= millivolts && is <= millivolts + ERROR_MV;
}

/** @brief The buffer, which an interrupt or the DMA fills. */
static volatile uint16_t *
s_pValues
(
    void
)
{
    return (volatile uint16_t *)(void *)s_values;
}

static void
s_onDone
(
    void           *pCtx,
    embrHalStatus_t status
)
{
    (void)pCtx;
    if (status != EMBR_HAL_OK)
    {
        embrHalAtomicStoreU32Rel(&s_failed, 1U);
        return;
    }
    const uint32_t again = embrHalAtomicLoadU32Acq(&s_again);
    if (again != 0U)
    {
        embrHalAtomicStoreU32Rel(&s_again, again - 1U);
        if (embrHalAdcStart(
                &g_exampleAdc.iface, (uint16_t *)(void *)s_values, SHORT_SCANS
            ) != EMBR_HAL_OK)
        {
            embrHalAtomicStoreU32Rel(&s_failed, 1U);
        }
    }
    embrHalAtomicStoreU32Rel(&s_done, embrHalAtomicLoadU32Acq(&s_done) + 1U);
}
