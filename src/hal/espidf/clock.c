/**
 * @file clock.c
 * @brief The microsecond clock on one of the chip's general-purpose timers, which
 *        ESP-IDF picks. The tick has another one (timebase.c).
 */

/* ==== Application Includes ================================================ */
#include "../irq/chip.h"
#include "../irq/sleep_hold.h"
#include "intr.h"

/* ==== System Includes ===================================================== */
#include <driver/gptimer.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Constants =========================================================== */

#define CLOCK_HZ 1000000U

/* ==== Static Variables ==================================================== */

static gptimer_handle_t s_timer    = NULL;
static uint64_t         s_pausedAt = 0U;

/* ==== Forward Declarations ================================================ */

static uint64_t s_nowUs(void);
static void     s_setAlarm(uint64_t dueUs);
static bool     s_onAlarm(
    gptimer_handle_t                  timer,
    const gptimer_alarm_event_data_t *pEvent,
    void                             *pCtx
);
static void s_pause(void);
static void s_resume(uint64_t us);

/* ==== Constants the Shared Code Uses ====================================== */

const embrHalTimerPort_t embrHalChipTimerPort = {
    .irq =
        {
            .lock   = embrHalChipLock,
            .unlock = embrHalChipUnlock,
            .core   = embrHalChipCore,
        },
    .nowUs    = s_nowUs,
    .setAlarm = s_setAlarm,
};

/* ==== Static Constants ==================================================== */

static const embrHalSleepClock_t kSleepClock = {
    .nextTimerUs = embrHalChipTimersNextUs,
    .pause       = s_pause,
    .resume      = s_resume,
};

/* ==== Function Implementations ============================================ */

bool
embrHalClockStart
(
    const embrHalClockSource_t *pSource
)
{
    if (pSource == NULL || s_timer != NULL)
    {
        return false;
    }
    const gptimer_config_t config = {
        .clk_src       = GPTIMER_CLK_SRC_XTAL, // The same at every CPU speed
        .direction     = GPTIMER_COUNT_UP,
        .resolution_hz = CLOCK_HZ,
        .intr_priority = embrHalEspIdfIntrLevel(pSource->irqPrio),
    };
    const gptimer_event_callbacks_t callbacks = {.on_alarm = s_onAlarm};

    gptimer_handle_t timer = NULL;
    if (gptimer_new_timer(&config, &timer) != ESP_OK)
    {
        return false;
    }
    if (gptimer_register_event_callbacks(timer, &callbacks, NULL) != ESP_OK ||
        gptimer_enable(timer) != ESP_OK)
    {
        (void)gptimer_del_timer(timer);
        return false;
    }
    if (gptimer_start(timer) != ESP_OK)
    {
        (void)gptimer_disable(timer);
        (void)gptimer_del_timer(timer);
        return false;
    }
    s_timer           = timer;
    embrHalSleepClock = &kSleepClock;
    return true;
}

void
embrHalClockIrqHandler
(
    void
)
{
    // ESP-IDF's own handler calls s_onAlarm().
}

/* ==== Static Function Implementations ===================================== */

static uint64_t
s_nowUs
(
    void
)
{
    unsigned long long count = 0U;
    if (s_timer != NULL)
    {
        (void)gptimer_get_raw_count(s_timer, &count);
    }
    return count;
}

static void
s_setAlarm
(
    uint64_t dueUs
)
{
    if (s_timer == NULL)
    {
        return;
    }
    // The hardware also raises an alarm that is already past.
    const gptimer_alarm_config_t alarm = {.alarm_count = dueUs};
    (void)gptimer_set_alarm_action(s_timer, &alarm);
}

static bool
s_onAlarm
(
    gptimer_handle_t                  timer,
    const gptimer_alarm_event_data_t *pEvent,
    void                             *pCtx
)
{
    (void)timer;
    (void)pEvent;
    (void)pCtx;
    embrHalChipTimersDue();
    return false;
}

static void
s_pause
(
    void
)
{
    s_pausedAt = s_nowUs(); // It goes on for a while, until the chip sleeps
}

static void
s_resume
(
    uint64_t us
)
{
    (void)gptimer_set_raw_count(s_timer, s_pausedAt + us);
    embrHalChipTimersRearm();
}
