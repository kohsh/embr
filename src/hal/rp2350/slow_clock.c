/**
 * @file slow_clock.c
 * @brief The always-on timer as a slow clock. Its oscillator is up to 20 % off (RP2350
 *        datasheet, 8.4.1), so what a tick lasts is measured.
 */

/* ==== Application Includes ================================================ */
#include "slow_clock.h"

/* ==== Library Includes ==================================================== */
#include <hardware/powman.h>
#include <hardware/timer.h>

/* ==== Constants =========================================================== */

#define MEASURE_TICKS 16U
#define MEASURE_AGAIN                                                          \
    300000000ULL  /**< In us: it drifts with the temperature. */
#define SHIFT 16U /**< The binary places of s_tickUs. */

/* ==== Static Variables ==================================================== */

static uint64_t s_tickUs     = 0U;
static uint64_t s_measuredUs = 0U;

/* ==== Function Implementations ============================================ */

bool
embrHalRp2350SlowStart
(
    void
)
{
    if (s_tickUs != 0U && (time_us_64() - s_measuredUs) < MEASURE_AGAIN)
    {
        return true;
    }
    if ((powman_hw->timer & POWMAN_TIMER_USING_LPOSC_BITS) == 0U)
    {
        // It goes on from where it is, if the program uses it as a calendar.
        powman_timer_set_1khz_tick_source_lposc();
        powman_timer_start();
    }
    uint64_t       startUs = 0U;
    uint64_t       endUs   = 0U;
    const uint64_t start   = embrHalRp2350SlowEdge(&startUs);
    while (powman_timer_get_ms() < start + MEASURE_TICKS - 1U)
    {
    }
    const uint64_t end = embrHalRp2350SlowEdge(&endUs);
    s_tickUs           = ((endUs - startUs) << SHIFT) / (end - start);
    s_measuredUs       = endUs;
    return s_tickUs != 0U;
}

uint64_t
embrHalRp2350SlowEdge
(
    uint64_t *pUs
)
{
    const uint64_t before = powman_timer_get_ms();
    uint64_t       now    = before;
    while (now == before)
    {
        now = powman_timer_get_ms();
    }
    *pUs = time_us_64();
    return now;
}

uint64_t
embrHalRp2350SlowToUs
(
    uint64_t ticks
)
{
    return (ticks * s_tickUs) >> SHIFT;
}

uint64_t
embrHalRp2350SlowFromUs
(
    uint64_t us
)
{
    return (us << SHIFT) / s_tickUs;
}
