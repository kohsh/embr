/**
 * @file main.c
 * @brief Blinks the board's LED ten times a second, and checks that the tick
 *        keeps the time it says.
 */

/* ==== Library Includes ==================================================== */
#include <embr/example/example.h>
#include <embr/hal/system.h>

/* ==== Constants =========================================================== */

#define BLINK_COUNT   10U
#define HALF_CYCLE_MS 50U

/* ==== Function Implementations ============================================ */

int
main
(
    void
)
{
    embrExampleInit("blink");
    embrExampleLedInit();

    const uint32_t start = embrHalSystemGetTickMs();
    for (uint32_t i = 0U; i < BLINK_COUNT; ++i)
    {
        embrExampleLedSet(true);
        embrHalSystemDelayMs(HALF_CYCLE_MS);
        embrExampleLedSet(false);
        embrHalSystemDelayMs(HALF_CYCLE_MS);
    }
    const uint32_t elapsed = embrHalSystemGetTickMs() - start;

    // A delay may take a tick longer than asked, never less.
    const uint32_t expected = 2U * BLINK_COUNT * HALF_CYCLE_MS;
    embrExamplePrintValue("milliseconds", elapsed);
    embrExampleRequire(elapsed >= expected, "the delays were too short");
    embrExampleRequire(
        elapsed <= expected + (4U * BLINK_COUNT), "the delays were too long"
    );
    embrExamplePass();
}
