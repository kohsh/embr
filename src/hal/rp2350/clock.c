/**
 * @file clock.c
 * @brief The microsecond clock on the RP2350's TIMER0, which has 64 bits. Alarm 1
 *        wakes the timers; alarm 0 is the tick's (timebase.c).
 */

/* ==== Application Includes ================================================ */
#include "../irq/chip.h"
#include "../irq/sleep_hold.h"

/* ==== Library Includes ==================================================== */
#include <hardware/irq.h>
#include <hardware/timer.h>

/* ==== Constants =========================================================== */

#define ALARM      1U
#define ALARM_MASK (1UL << ALARM)

/* ==== Static Variables ==================================================== */

static uint64_t s_startUs = 0U;

/* ==== Forward Declarations ================================================ */

static uint64_t s_nowUs(void);
static void     s_setAlarm(uint64_t dueUs);
static void     s_alarmIrq(void);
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
    if (pSource == NULL || hardware_alarm_is_claimed(ALARM))
    {
        return false;
    }
    hardware_alarm_claim(ALARM);
    s_startUs = time_us_64();
    irq_set_exclusive_handler(TIMER0_IRQ_1, s_alarmIrq);
    irq_set_priority(TIMER0_IRQ_1, (uint8_t)(pSource->irqPrio << 4U));
    hw_set_bits(&timer0_hw->inte, ALARM_MASK);
    irq_set_enabled(TIMER0_IRQ_1, true);
    embrHalSleepClock = &kSleepClock;
    return true;
}

void
embrHalClockIrqHandler
(
    void
)
{
    // The SDK's vector table calls s_alarmIrq() itself.
}

/* ==== Static Function Implementations ===================================== */

static uint64_t
s_nowUs
(
    void
)
{
    return time_us_64() - s_startUs;
}

static void
s_setAlarm
(
    uint64_t dueUs
)
{
    // Only the lower half: with more than an hour to go it comes early, which it may.
    timer0_hw->alarm[ALARM] = (uint32_t)(dueUs + s_startUs);
    if (s_nowUs() >= dueUs)
    {
        // The alarm fires when the clock gets there, and it has been.
        hw_set_bits(&timer0_hw->intf, ALARM_MASK);
    }
}

static void
s_alarmIrq
(
    void
)
{
    hw_clear_bits(&timer0_hw->intf, ALARM_MASK);
    timer0_hw->intr = ALARM_MASK;
    embrHalChipTimersDue();
}

static void
s_pause
(
    void
)
{
    // TIMER0 stops with the chip's clocks. An alarm that is still set, of a timer that has
    // been stopped, would wake the chip for nothing; s_resume() sets it if one runs.
    timer0_hw->armed = ALARM_MASK;
    timer0_hw->intr  = ALARM_MASK;
    irq_clear(TIMER0_IRQ_1);
}

static void
s_resume
(
    uint64_t us
)
{
    s_startUs -= us; // May well pass 0: the sums are right all the same
    embrHalChipTimersRearm();
}
