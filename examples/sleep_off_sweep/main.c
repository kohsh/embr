/**
 * @file main.c
 * @brief A pin rises at any instruction on the way to being off, and also while the chip is off:
 *        it always ends the sleep, or keeps it from beginning.
 */

/* ==== Library Includes ==================================================== */
#include <embr/example/example.h>
#include <embr/example/loop_pins.h>
#include <embr/hal/gpio.h>
#include <embr/hal/power.h>
#include <embr/hal/retained.h>
#include <embr/hal/system.h>

/* ==== Constants =========================================================== */

#define ROUNDS 6000U
#define ENOUGH                                                                 \
    20U /**< So many of them while it was off: the way there is over. */
#define BACKUP_MS 100U /**< Ends a round whose pin was missed. */

/* ==== Type Definitions ==================================================== */

/** @brief Kept from start to start. */
typedef struct counts
{
    uint32_t rounds;
    uint32_t before; /**< The pin was faster: it stayed on. */
    uint32_t off;
} counts_t;

/* ==== Function Implementations ============================================ */

int
main
(
    void
)
{
    static const embrHalWakePin_t kPin = {
        .pin   = EMBR_EXAMPLE_PIN_WAKE,
        .pull  = EMBR_HAL_GPIO_PULL_DOWN,
        .bHigh = true,
    };
    static const embrHalSleepConfig_t kMeasure = {
        .deepest = EMBR_HAL_SLEEP_CLOCKS, .wakeAfterMs = 1U};
    static const embrHalSleepConfig_t kOff = {
        .deepest     = EMBR_HAL_SLEEP_OFF,
        .wakeAfterMs = BACKUP_MS,
        .pPins       = &kPin,
        .pinCount    = 1U,
    };
    static const embrHalGpioConfig_t kWindow = {
        .pin = EMBR_EXAMPLE_PIN_OUT, .mode = EMBR_HAL_GPIO_MODE_OUTPUT_PP};

    counts_t             counts = {0};
    embrHalSleepResult_t result = {0};
    if (embrHalSystemResetCause() == EMBR_HAL_RESET_WAKE)
    {
        (void)embrHalSleepLastWake(&kOff, &result);
        const bool bKept = embrHalRetainedLoad(&counts, sizeof counts);
        if (!bKept || result.pins != 1U)
        {
            embrExampleInit("sleep_off_sweep");
            embrExamplePrintValue("round", counts.rounds);
            embrExampleRequire(bKept, "nothing was kept");
            embrExampleRequire(false, "it missed the pin");
        }
        ++counts.off;
    }
    else
    {
        embrExampleInit("sleep_off_sweep");
    }

    embrExampleRequire(embrExampleBoardStart(), "no clock");
    static embrHalGpioObj_t s_window;
    embrExampleRequire(embrHalGpioCreate(&s_window, &kWindow), "no window pin");
    (void)embrHalSleep(&kMeasure, NULL); // Its slow clock, which takes long
    while (counts.rounds < ROUNDS && counts.off < ENOUGH)
    {
        ++counts.rounds;
        (void)embrHalRetainedSave(&counts, sizeof counts);
        embrHalGpioWrite(&s_window.iface, true);
        const embrHalStatus_t status = embrHalSleep(&kOff, &result);
        embrHalGpioWrite(&s_window.iface, false);
        embrExampleRequire(status == EMBR_HAL_OK, "it couldn't");
        embrExampleRequire(result.pins == 1U, "it woke without the pin");
        ++counts.before;
    }
    embrExampleInit("sleep_off_sweep");
    embrExamplePrintValue("rounds", counts.rounds);
    embrExamplePrintValue("the pin was faster", counts.before);
    embrExamplePrintValue("it was off already", counts.off);
    embrExampleRequire(counts.before != 0U && counts.off >= ENOUGH, "not both");
    embrExamplePass();
}
