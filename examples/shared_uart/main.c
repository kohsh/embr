/**
 * @file main.c
 * @brief Four FreeRTOS tasks print on one UART, in an EMBR_HAL_THREAD_SAFE
 *        build. Their lines come out whole, in any order: whoever comes second
 *        sleeps until the line before is out.
 */

/* ==== Library Includes ==================================================== */
#include <embr/example/example.h>
#include <embr/hal/atomic.h>
#include <embr/hal/system.h>
#include <embr/os/legacy.h>

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Constants =========================================================== */

#define TASK_COUNT  4U
#define LINE_COUNT  10U
#define LINE_LENGTH 1000U // Long enough to be interrupted on every board
#define STACK_WORDS 512U
#define PRIORITY    2U
#define ALL_TASKS   ((1UL << TASK_COUNT) - 1U)

/* ==== Static Variables ==================================================== */

static embrOs_t          s_os;
static volatile uint32_t s_ready = 0U; /**< A bit per task that has started. */
static volatile uint32_t s_done  = 0U; /**< A bit per task that has finished. */

/* ==== Forward Declarations ================================================ */

static void s_printTask(void *pArg);
static void s_watchTask(void *pArg);

/* ==== Function Implementations ============================================ */

int
main
(
    void
)
{
    static const embrOsConfig_t kOs = {
        .preSchedNowMs   = embrHalSystemGetTickMs,
        .preSchedDelayMs = embrHalSystemDelayMs,
    };

    embrExampleInit("shared_uart");
    s_os     = embrOsCreate(&kOs);
    bool bOk = true;
    for (uintptr_t id = 0U; id < TASK_COUNT; ++id)
    {
        bOk = bOk &&
              embrOsTaskCreate(
                  &s_os, s_printTask, "print", STACK_WORDS, (void *)id, PRIORITY
              ) != NULL;
    }
    bOk = bOk && embrOsTaskCreate(
                     &s_os, s_watchTask, "watch", STACK_WORDS, NULL, PRIORITY
                 ) != NULL;
    embrExampleRequire(bOk, "no memory for the tasks");
    embrOsStartScheduler(&s_os);
    for (;;) // ESP-IDF's scheduler runs already, and this is one of its tasks
    {
        embrOsDelayMs(&s_os, 1000U);
    }
}

/* ==== Static Function Implementations ===================================== */

/** @brief Prints lines of one letter, `aaa...`, `bbb...`, by the task's number. */
static void
s_printTask
(
    void *pArg
)
{
    const uint32_t id = (uint32_t)(uintptr_t)pArg;
    static uint8_t s_lines[TASK_COUNT][LINE_LENGTH + 2U];
    uint8_t       *line = s_lines[id];
    memset(line, (int)('a' + id), LINE_LENGTH);
    line[LINE_LENGTH]      = '\r';
    line[LINE_LENGTH + 1U] = '\n';
    // All at once, or the first is done before the next one starts.
    (void)embrHalAtomicFetchOrU32(&s_ready, 1UL << id);
    while (embrHalAtomicLoadU32Acq(&s_ready) != ALL_TASKS)
    {
        embrOsDelayMs(&s_os, 1U);
    }
    for (uint32_t i = 0U; i < LINE_COUNT; ++i)
    {
        embrExampleBoardConsoleWrite(line, (uint16_t)sizeof s_lines[id]);
    }
    (void)embrHalAtomicFetchOrU32(&s_done, 1UL << id);
    for (;;)
    {
        embrOsDelayMs(&s_os, 1000U);
    }
}

/** @brief Waits for the others, then ends the example. */
static void
s_watchTask
(
    void *pArg
)
{
    (void)pArg;
    while (embrHalAtomicLoadU32Acq(&s_done) != ALL_TASKS)
    {
        embrOsDelayMs(&s_os, 10U);
    }
    embrExamplePass();
}
