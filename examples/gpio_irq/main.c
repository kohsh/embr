/**
 * @file main.c
 * @brief Pin interrupts. Needs a wire between the two pins of `loop_pins.h`: the
 *        program changes one and counts what the other reports.
 */

/* ==== Library Includes ==================================================== */
#include <embr/example/example.h>
#include <embr/example/loop_pins.h>
#include <embr/hal/atomic.h>
#include <embr/hal/gpio_irq.h>

/* ==== Constants =========================================================== */

#define PULSES 10U

/* ==== Static Variables ==================================================== */

static embrHalGpioObj_t  s_out;
static embrHalGpioObj_t  s_in;
static volatile uint32_t s_calls = 0U;
static volatile uint32_t s_highs = 0U; /**< Calls that found the pin high. */

/* ==== Forward Declarations ================================================ */

static void     s_onChange(void *pCtx);
static void     s_onChangeOnce(void *pCtx);
static uint32_t s_callsOf(embrHalGpioEdge_t edge);
static void     s_pulse(uint32_t times);

/* ==== Function Implementations ============================================ */

int
main
(
    void
)
{
    embrExampleInit("gpio_irq");
    static const embrHalGpioConfig_t kOut = {
        .pin = EMBR_EXAMPLE_PIN_OUT, .mode = EMBR_HAL_GPIO_MODE_OUTPUT_PP};
    static const embrHalGpioConfig_t kIn = {.pin  = EMBR_EXAMPLE_PIN_IN,
                                            .mode = EMBR_HAL_GPIO_MODE_INPUT};
    embrExampleRequire(embrHalGpioCreate(&s_out, &kOut), "no output");
    embrExampleRequire(embrHalGpioCreate(&s_in, &kIn), "no input");
    embrHalGpioWrite(&s_out.iface, true);
    embrExampleRequire(
        embrHalGpioRead(&s_in.iface), "no wire between the pins"
    );
    embrHalGpioWrite(&s_out.iface, false);
    embrExampleRequire(
        !embrHalGpioRead(&s_in.iface), "no wire between the pins"
    );

    embrExampleRequire(
        s_callsOf(EMBR_HAL_GPIO_EDGE_RISING) == PULSES, "rising edges"
    );
    embrExampleRequire(s_highs == PULSES, "a rising edge that isn't high");
    embrExampleRequire(
        s_callsOf(EMBR_HAL_GPIO_EDGE_FALLING) == PULSES, "falling edges"
    );
    embrExampleRequire(s_highs == 0U, "a falling edge that isn't low");
    embrExampleRequire(
        s_callsOf(EMBR_HAL_GPIO_EDGE_BOTH) == 2U * PULSES, "both edges"
    );

    // Disabled, nothing calls; nor does what happened meanwhile, once enabled again.
    s_calls = 0U;
    s_pulse(PULSES);
    const embrHalGpioIrqConfig_t once = {
        .edge     = EMBR_HAL_GPIO_EDGE_BOTH,
        .irqPrio  = 5U,
        .callback = s_onChangeOnce,
        .pCtx     = &s_in,
    };
    embrExampleRequire(
        embrHalGpioIrqEnable(&s_in, &once) == EMBR_HAL_OK, "not enabled again"
    );
    embrExampleRequire(
        embrHalAtomicLoadU32Acq(&s_calls) == 0U, "an old change"
    );
    embrExampleRequire(
        embrHalGpioIrqEnable(&s_in, &once) == EMBR_HAL_BUSY, "enabled twice"
    );
#ifdef EMBR_EXAMPLE_PIN_SAME_LINE
    embrHalGpioObj_t                 other;
    static const embrHalGpioConfig_t kOther = {
        .pin = EMBR_EXAMPLE_PIN_SAME_LINE, .mode = EMBR_HAL_GPIO_MODE_INPUT};
    embrExampleRequire(embrHalGpioCreate(&other, &kOther), "no other pin");
    embrExampleRequire(
        embrHalGpioIrqEnable(&other, &once) == EMBR_HAL_BUSY,
        "one line, two pins"
    );
    embrHalGpioIrqDisable(&other); // Isn't the owner: changes nothing
#endif
    // The callback disables its own pin.
    s_pulse(PULSES);
    embrExampleRequire(embrHalAtomicLoadU32Acq(&s_calls) == 1U, "called again");
    embrExamplePass();
}

/* ==== Static Function Implementations ===================================== */

static void
s_onChange
(
    void *pCtx
)
{
    const embrHalGpioObj_t *pPin = (const embrHalGpioObj_t *)pCtx;
    if (embrHalGpioRead(&pPin->iface))
    {
        s_highs = s_highs + 1U;
    }
    embrHalAtomicStoreU32Rel(&s_calls, embrHalAtomicLoadU32Acq(&s_calls) + 1U);
}

static void
s_onChangeOnce
(
    void *pCtx
)
{
    embrHalGpioIrqDisable((embrHalGpioObj_t *)pCtx);
    embrHalAtomicStoreU32Rel(&s_calls, embrHalAtomicLoadU32Acq(&s_calls) + 1U);
}

/** @brief How often @p edge calls back in PULSES pulses. */
static uint32_t
s_callsOf
(
    embrHalGpioEdge_t edge
)
{
    const embrHalGpioIrqConfig_t config = {
        .edge = edge, .irqPrio = 5U, .callback = s_onChange, .pCtx = &s_in};
    s_calls = 0U;
    s_highs = 0U;
    embrExampleRequire(
        embrHalGpioIrqEnable(&s_in, &config) == EMBR_HAL_OK, "not enabled"
    );
    s_pulse(PULSES);
    embrHalGpioIrqDisable(&s_in);
    const uint32_t calls = embrHalAtomicLoadU32Acq(&s_calls);
    embrExamplePrintValue("calls", calls);
    return calls;
}

/** @brief High and low again, each until an interrupt has had time to run. */
static void
s_pulse
(
    uint32_t times
)
{
    for (uint32_t i = 0U; i < 2U * times; ++i)
    {
        embrHalGpioWrite(&s_out.iface, (i % 2U) == 0U);
        for (volatile uint32_t wait = 0U; wait < 200U; wait = wait + 1U)
        {
        }
    }
}
