/**
 * @file app.c
 * @brief Three tasks: one measures, one averages and reports, one blinks.
 *
 * No heap: every object, and every stack, is a variable. Nothing here knows the chip; what
 * does is in board/.
 */

#include "app.h"
#include "board/board.h"

#include <embr/os/os.h>

#include <stdio.h>

#define MEASURE_EVERY_MS 100U
#define PER_REPORT       10U
#define BLINK_EVERY_MS   500U
#define STACK_BYTES      2048U

/** @brief What the first task tells the second. */
typedef struct reading
{
    uint32_t number;
    uint32_t celsius;
} reading_t;

static embrOsTaskObj_t      s_measure;
static embrOsTaskObj_t      s_report;
static embrOsTaskObj_t      s_blink;
static embrOsQueueObj_t     s_readings;
static embrOsSemaphore_t    s_reported;
static reading_t            s_queued[4];
EMBR_OS_STACK(s_measureStack, STACK_BYTES);
EMBR_OS_STACK(s_reportStack, STACK_BYTES);
EMBR_OS_STACK(s_blinkStack, STACK_BYTES);

/** @brief Put your sensor here. This one swings between 20 and 29 degrees. */
static uint32_t
readSensor(uint32_t number)
{
    return 20U + (number % 10U);
}

static void
measure(void *pArg)
{
    (void)pArg;
    uint64_t next = embrOsNowMs64();
    for (uint32_t number = 0U;; ++number)
    {
        const reading_t reading = {number, readSensor(number)};
        // Full only if the other task is stuck: then this reading is lost, not the pace.
        if (embrOsQueueSend(&s_readings, &reading, EMBR_OS_NO_WAIT) != EMBR_OS_OK)
        {
            boardPrint("a reading is lost\r\n");
        }
        // From the last turn, not from now, so that it doesn't drift.
        (void)embrOsSleepUntilNext(&next, MEASURE_EVERY_MS);
    }
}

static void
report(void *pArg)
{
    (void)pArg;
    uint32_t  sum   = 0U;
    uint32_t  count = 0U;
    reading_t reading;
    while (embrOsQueueReceive(&s_readings, &reading, EMBR_OS_WAIT_FOREVER) == EMBR_OS_OK)
    {
        sum += reading.celsius;
        if (++count == PER_REPORT)
        {
            char line[48];
            (void)snprintf(
                line, sizeof line, "%lu: average %lu degrees\r\n",
                (unsigned long)reading.number, (unsigned long)(sum / count)
            );
            boardPrint(line);
            sum   = 0U;
            count = 0U;
            (void)embrOsSemaphoreGive(&s_reported);
        }
    }
}

static void
blink(void *pArg)
{
    (void)pArg;
    for (bool bOn = true;; bOn = !bOn)
    {
        boardLed(bOn);
        (void)embrOsSleepMs(BLINK_EVERY_MS);
    }
}

/** @brief Nothing here can fail but for a mistake in this file. */
static void
require(embrOsStatus_t status)
{
    if (status != EMBR_OS_OK)
    {
        boardPrint("the program can't start\r\n");
        for (;;)
        {
        }
    }
}

void
appStart(void)
{
    static const embrOsTaskConfig_t kMeasure = {
        .pName = "measure", .entry = measure, .priority = EMBR_OS_PRIORITY_HIGH};
    static const embrOsTaskConfig_t kReport = {
        .pName = "report", .entry = report, .priority = EMBR_OS_PRIORITY_NORMAL};
    static const embrOsTaskConfig_t kBlink = {
        .pName = "blink", .entry = blink, .priority = EMBR_OS_PRIORITY_LOW};
    require(embrOsQueueInit(&s_readings, s_queued, sizeof s_queued[0], 4U));
    require(embrOsSemaphoreInit(&s_reported, 0U, 1000U));
    require(embrOsTaskStart(&s_measure, &kMeasure, s_measureStack, sizeof s_measureStack));
    require(embrOsTaskStart(&s_report, &kReport, s_reportStack, sizeof s_reportStack));
    require(embrOsTaskStart(&s_blink, &kBlink, s_blinkStack, sizeof s_blinkStack));
}

void
appWaitForReports(uint32_t count)
{
    while (count > 0U && embrOsSemaphoreTake(&s_reported, EMBR_OS_WAIT_FOREVER) == EMBR_OS_OK)
    {
        --count;
    }
}
