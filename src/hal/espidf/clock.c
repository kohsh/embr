/**
 * @file clock.c
 * @brief The microsecond clock and the timers' alarm on ESP-IDF's `esp_timer`, whose count goes
 *        on in light sleep, and whose alarms end one. Its callback comes in the interrupt
 *        (`CONFIG_ESP_TIMER_SUPPORTS_ISR_DISPATCH_METHOD`, among Embr's defaults).
 */

/* ==== Application Includes ================================================ */
#include "../irq/chip.h"
#include "../irq/sleep_hold.h"

/* ==== System Includes ===================================================== */
#include <esp_timer.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Static Variables ==================================================== */

static esp_timer_handle_t s_timer   = NULL;
static int64_t            s_startUs = 0;

/* ==== Forward Declarations ================================================ */

static uint64_t s_nowUs(void);
static void     s_setAlarm(uint64_t dueUs);
static void     s_onAlarm(void *pCtx);
static void     s_pause(void);
static void     s_resume(uint64_t us);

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
    const esp_timer_create_args_t args = {
        .callback        = s_onAlarm,
        .dispatch_method = ESP_TIMER_ISR,
        .name            = "embr_clock",
    };
    if (esp_timer_create(&args, &s_timer) != ESP_OK)
    {
        s_timer = NULL;
        return false;
    }
    s_startUs         = esp_timer_get_time();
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
    return s_timer == NULL ? 0U : (uint64_t)(esp_timer_get_time() - s_startUs);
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
    const uint64_t now = s_nowUs();
    (void)esp_timer_stop(s_timer); // Fails if it doesn't run, which is as well
    (void)esp_timer_start_once(s_timer, dueUs > now ? dueUs - now : 0U);
}

static void
s_onAlarm
(
    void *pCtx
)
{
    (void)pCtx;
    embrHalChipTimersDue();
}

static void
s_pause
(
    void
)
{
    // ESP-IDF puts esp_timer right after a sleep.
}

static void
s_resume
(
    uint64_t us
)
{
    (void)us;
}
