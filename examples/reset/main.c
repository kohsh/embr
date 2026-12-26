/**
 * @file main.c
 * @brief Restarts the chip by a call and by the watchdog, and checks each time that
 *        it says why it started. The last flash sector remembers how far it got.
 */

/* ==== Library Includes ==================================================== */
#include <embr/example/example.h>
#include <embr/hal/flash.h>
#include <embr/hal/system.h>
#include <embr/hal/watchdog.h>

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Constants =========================================================== */

#define STEP_BYTES  256U /**< A whole unit on every chip. */
#define WATCHDOG_MS 500U
#define KICKS       10U

/* ==== Static Variables ==================================================== */

static embrHalFlashObj_t s_flash;
static uint32_t          s_sectorBytes = 0U;

/* ==== Forward Declarations ================================================ */

static void     s_openLastSector(void);
static uint32_t s_stepsDone(void);
static void     s_markStep(uint32_t step);
static void     s_requireCause(embrHalResetCause_t cause, const char *pReason);
static void     s_kickThenStop(void);

/* ==== Function Implementations ============================================ */

int
main
(
    void
)
{
    embrExampleInit("reset");
    s_openLastSector();
    if (embrHalSystemResetCause() == EMBR_HAL_RESET_POWER)
    {
        // A new run, whatever an earlier one left.
        (void)embrHalFlashErase(&s_flash.iface, 0U, s_sectorBytes);
    }
    const uint32_t step = s_stepsDone();
    embrExamplePrintValue("step", step);

    uint8_t      id[16] = {0U};
    const size_t bytes  = embrHalSystemUniqueId(id, sizeof id);
    embrExamplePrintValue("bytes of the chip's number", (uint32_t)bytes);
    embrExampleRequire(bytes >= 6U, "the chip has no number");

    switch (step)
    {
        case 0U:
            s_requireCause(EMBR_HAL_RESET_POWER, "not from power-on");
            s_markStep(step);
            embrHalSystemReset();
        case 1U:
            s_requireCause(EMBR_HAL_RESET_SOFTWARE, "not from the reset call");
            s_markStep(step);
            s_kickThenStop();
            break;
        default:
            s_requireCause(EMBR_HAL_RESET_WATCHDOG, "not from the watchdog");
            embrExamplePass();
    }
    return 0;
}

/* ==== Static Function Implementations ===================================== */

static void
s_openLastSector
(
    void
)
{
    const embrHalFlashConfig_t all = {0};
    embrHalFlashInfo_t         info;
    embrHalFlashSector_t       last;
    embrExampleRequire(embrHalFlashCreate(&s_flash, &all), "no flash");
    (void)embrHalFlashGetInfo(&s_flash.iface, &info);
    (void)embrHalFlashGetSector(&s_flash.iface, info.sizeBytes - 1U, &last);
    const embrHalFlashConfig_t region = {
        .start     = last.offset,
        .sizeBytes = last.sizeBytes,
    };
    embrExampleRequire(embrHalFlashCreate(&s_flash, &region), "no region");
    s_sectorBytes = last.sizeBytes;
}

/** @brief How many units at the sector's start aren't empty. */
static uint32_t
s_stepsDone
(
    void
)
{
    uint32_t steps = 0U;
    uint8_t  first = 0U;
    while (embrHalFlashRead(&s_flash.iface, steps * STEP_BYTES, &first, 1U) ==
               EMBR_HAL_OK &&
           first == 0U)
    {
        ++steps;
    }
    return steps;
}

static void
s_markStep
(
    uint32_t step
)
{
    static const uint8_t kDone[STEP_BYTES] = {0U};
    embrExampleRequire(
        embrHalFlashProgram(
            &s_flash.iface, step * STEP_BYTES, kDone, sizeof kDone
        ) == EMBR_HAL_OK,
        "couldn't note the step"
    );
}

static void
s_requireCause
(
    embrHalResetCause_t cause,
    const char         *pReason
)
{
    embrExamplePrintValue("reset cause", (uint32_t)embrHalSystemResetCause());
    embrExampleRequire(embrHalSystemResetCause() == cause, pReason);
}

/** @brief Keeps the watchdog quiet for several times its limit, then doesn't. */
static void
s_kickThenStop
(
    void
)
{
    embrExampleRequire(
        embrHalWatchdogStart(0U) == EMBR_HAL_INVALID &&
            embrHalWatchdogStart(embrHalWatchdogMaxMs() + 1U) ==
                EMBR_HAL_INVALID,
        "took a wrong time"
    );
    embrExampleRequire(
        embrHalWatchdogStart(WATCHDOG_MS) == EMBR_HAL_OK, "no watchdog"
    );
    for (uint32_t i = 0U; i < KICKS; ++i)
    {
        embrHalSystemDelayMs(WATCHDOG_MS / 2U);
        embrHalWatchdogKick();
    }
    embrExamplePrint("kicked for five limits, now waiting");
    embrHalSystemDelayMs(WATCHDOG_MS * 4U);
    embrExampleRequire(false, "the watchdog didn't bite");
}
