/**
 * @file main.c
 * @brief What `embr/os/os.h` promises (`src/os/contract/`), case by case on the real kernel.
 */

/* ==== Application Includes ================================================ */
#include <contract/contract.h>

/* ==== Library Includes ==================================================== */
#include <embr/example/example.h>
#include <embr/example/switch_count.h>
#include <embr/hal/atomic.h>
#include <embr/hal/timer.h>
#include <embr/os/os.h>

/* ==== Constants =========================================================== */

#define STACK_BYTES 4096U

/* ==== Global Variables ==================================================== */

volatile uint32_t embrExampleSwitches = 0U;

/* ==== Static Variables ==================================================== */

static embrOsTaskObj_t s_main;
static embrHalTimer_t  s_timer;
static void (*s_interrupt)(void *pCtx)   = NULL;
static void             *s_pInterruptCtx = NULL;
static volatile uint32_t s_done          = 0U;
static volatile uint32_t s_failures      = 0U;
EMBR_OS_STACK(s_mainStack, STACK_BYTES);

/* ==== Forward Declarations ================================================ */

static void s_run(void *pArg);
static void s_onTimer(void *pCtx);

/* ==== Function Implementations ============================================ */

int
main
(
    void
)
{
    embrExampleInit("os_parts");
    static const embrHalClockSource_t kSource = {.unit = 5U, .irqPrio = 6U};
    embrExampleRequire(embrHalClockStart(&kSource), "no clock");
    embrHalTimerInit(&s_timer, s_onTimer, NULL);
    static const embrOsTaskConfig_t kMain = {
        .pName = "main", .entry = s_run, .priority = EMBR_OS_PRIORITY_NORMAL};
    embrExampleRequire(
        embrOsTaskStart(&s_main, &kMain, s_mainStack, sizeof s_mainStack) ==
            EMBR_OS_OK,
        "no task"
    );
    embrExampleRequire(
        embrOsKernelRun() == EMBR_OS_OK, "the kernel didn't start"
    );
    return 0; // On ESP-IDF, where it ran already
}

void
embrOsContractFail
(
    const char *pFile,
    int         line,
    const char *pWhat
)
{
    embrExamplePrint(pWhat);
    embrExamplePrintValue(pFile, (uint32_t)line);
    s_failures = s_failures + 1U;
}

uint64_t
embrOsContractNowUs
(
    void
)
{
    return embrHalClockUs();
}

void
embrOsContractUntilWaiting
(
    uint32_t count
)
{
    (void)count;
    embrExampleRequire(embrOsSleepMs(20U) == EMBR_OS_OK, "no sleep");
}

void
embrOsContractInterrupt
(
    void (*fn)(void *pCtx),
    void *pCtx
)
{
    s_interrupt     = fn;
    s_pInterruptCtx = pCtx;
    embrHalAtomicStoreU32Rel(&s_done, 0U);
    embrExampleRequire(
        embrHalTimerStartOnce(&s_timer, 5U) == EMBR_HAL_OK, "no timer"
    );
    while (embrHalAtomicLoadU32Acq(&s_done) == 0U)
    {
    }
}

/* ==== Static Function Implementations ===================================== */

static void
s_run
(
    void *pArg
)
{
    (void)pArg;
    static const embrOsContractCase_t *(*const kParts[])(size_t *) = {
        embrOsContractTimeCases, embrOsContractTaskCases,
        embrOsContractMutexCases, embrOsContractObjectCases,
        embrOsContractLaterCases};
    uint32_t cases = 0U;
    for (size_t part = 0U; part < sizeof kParts / sizeof kParts[0]; ++part)
    {
        size_t                      count  = 0U;
        const embrOsContractCase_t *pCases = kParts[part](&count);
        for (size_t i = 0U; i < count; ++i)
        {
#if defined(ESP_PLATFORM) || (defined(EMBR_OS_CORES) && EMBR_OS_CORES > 1)
            if (pCases[i].bOneCore)
            {
                continue; // It has two
            }
#endif
            embrExamplePrint(pCases[i].pName);
            pCases[i].run();
            ++cases;
        }
    }
    embrExamplePrintValue("cases", cases);
    embrExampleRequire(s_failures == 0U, "a promise is broken");
#if defined(EMBR_OS_CPU_STATS) && !defined(ESP_PLATFORM)
    // embr.py --insight builds the kernel with switch_count.h.
    embrExamplePrintValue("switches", embrExampleSwitches);
    embrExampleRequire(embrExampleSwitches > cases, "the kernel isn't traced");
#endif
    embrExamplePass();
}

static void
s_onTimer
(
    void *pCtx
)
{
    (void)pCtx;
    s_interrupt(s_pInterruptCtx);
    embrHalAtomicStoreU32Rel(&s_done, 1U);
}
