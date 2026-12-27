/**
 * @file sweep.c
 * @brief An interrupt at every instruction of a piece of code.
 */

/* ==== Library Includes ==================================================== */
#include <embr/example/example.h>
#include <embr/example/loop_pins.h>
#include <embr/example/sweep.h>
#include <embr/hal/atomic.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Constants =========================================================== */

/** @brief Ends a sweep whose interrupt never gets past the code. */
#define MAX_ROUNDS 20000U

/* ==== Static Variables ==================================================== */

static embrHalGpioObj_t          s_window;
static embrHalGpioObj_t          s_pin;
static const embrExampleSweep_t *s_pSweep = NULL;
static volatile uint32_t         s_calls  = 0U;

/* ==== Forward Declarations ================================================ */

static void s_onPin(void *pCtx);

/* ==== Static Constants ==================================================== */

static const embrHalGpioIrqConfig_t s_config = {.edge =
                                                    EMBR_HAL_GPIO_EDGE_RISING,
                                                .irqPrio  = 5U,
                                                .callback = s_onPin};

/* ==== Function Implementations ============================================ */

void
embrExampleSweepInit
(
    void
)
{
    static const embrHalGpioConfig_t kWindow = {
        .pin = EMBR_EXAMPLE_PIN_OUT, .mode = EMBR_HAL_GPIO_MODE_OUTPUT_PP};
    static const embrHalGpioConfig_t kPin = {.pin  = EMBR_EXAMPLE_PIN_IN,
                                             .mode = EMBR_HAL_GPIO_MODE_INPUT};
    embrExampleRequire(embrHalGpioCreate(&s_window, &kWindow), "no window pin");
    embrExampleRequire(embrHalGpioCreate(&s_pin, &kPin), "no interrupt pin");
}

embrHalGpioObj_t *
embrExampleSweepPin
(
    void
)
{
    return &s_pin;
}

const embrHalGpioIrqConfig_t *
embrExampleSweepConfig
(
    void
)
{
    return &s_config;
}

embrExampleSweepResult_t
embrExampleSweepRun
(
    const embrExampleSweep_t *pSweep
)
{
    embrExampleSweepResult_t result = {0};
    s_pSweep                        = pSweep;
    embrExamplePrint(pSweep->pName);
    bool bInside = true;
    while (bInside && (pSweep->rounds == 0U || result.rounds < pSweep->rounds))
    {
        embrExampleRequire(result.rounds < MAX_ROUNDS, "the sweep doesn't end");
        if (pSweep->prepare != NULL)
        {
            pSweep->prepare();
        }
        embrHalAtomicStoreU32Rel(&s_calls, 0U);
        embrExampleRequire(
            embrHalGpioIrqEnable(&s_pin, &s_config) == EMBR_HAL_OK,
            "no interrupt"
        );

        embrHalGpioWrite(&s_window.iface, true);
        pSweep->run();
        embrHalGpioWrite(&s_window.iface, false);

        // Still high if it came before the window closed, whether or not the code
        // under test let the interrupt through.
        bInside = embrHalGpioRead(&s_pin.iface);
        embrHalGpioIrqDisable(&s_pin);
        const bool bCalled  = embrHalAtomicLoadU32Acq(&s_calls) != 0U;
        result.rounds      += bInside ? 1U : 0U;
        result.unsound     += pSweep->isSound(bCalled) ? 0U : 1U;
    }
    embrExamplePrintValue("  rounds", result.rounds);
    embrExamplePrintValue("  unsound", result.unsound);
    return result;
}

/* ==== Static Function Implementations ===================================== */

static void
s_onPin
(
    void *pCtx
)
{
    (void)pCtx;
    embrHalAtomicStoreU32Rel(&s_calls, embrHalAtomicLoadU32Acq(&s_calls) + 1U);
    s_pSweep->interrupt();
}
