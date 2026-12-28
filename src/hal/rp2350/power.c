/**
 * @file power.c
 * @brief embrHalSleep() on the RP2350: `CLOCKS` is its DORMANT state, timed by the always-on
 *        timer.
 */

/* ==== Application Includes ================================================ */
#include "../irq/power.h"
#include "../irq/chip.h"
#include "../irq/sleep_hold.h"
#include "dormant.h"
#include "slow_clock.h"

/* ==== Library Includes ==================================================== */
#include <embr/hal/pin.h>
#include <hardware/gpio.h>
#include <hardware/powman.h>
#include <hardware/structs/watchdog.h>
#include <hardware/structs/xosc.h>
#include <hardware/sync.h>
#include <hardware/timer.h>
#include <hardware/uart.h>
#include <hardware/watchdog.h>
#if defined(__riscv)
#include <hardware/riscv.h>
#else
#include <hardware/structs/scb.h>
#endif

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Constants =========================================================== */

/** What comes after the crystal: the PLLs, and up to one tick of the slow clock. */
#define LATENCY_US 1600U
/** The crystal's start-up delay counts in these. */
#define XOSC_DELAY_UNIT 256U
/** Less than this on top isn't worth the way down and back. */
#define WORTH_US 4000U
/** After a measurement, in per mille; it drifts until the next one. */
#define ERROR_PERMILLE 15U

/* ==== Forward Declarations ================================================ */

// timebase.c
extern void embrRp2350TimebasePause(void);
extern void embrRp2350TimebaseResume(uint64_t us);

static bool
s_pinCanWake(const embrHalWakePin_t *pPin, embrHalSleepLevel_t level);
static bool s_limits(embrHalSleepLevel_t level, embrHalSleepLimits_t *pLimits);
static uint64_t s_mostUs(embrHalSleepLevel_t level);
static bool     s_prepare(const embrHalSleepConfig_t *pCfg);
static bool     s_isPinActive(const embrHalWakePin_t *pPin);
static void     s_stopCore(void);
static uint64_t
s_stopClocks(const embrHalSleepConfig_t *pCfg, uint64_t us, bool *pTimeUp);
static uint64_t s_nextTimerUs(void);
static void     s_kick(void);
static bool     s_turnOff(const embrHalSleepConfig_t *pCfg, uint64_t us);
static void     s_armPins(const embrHalSleepConfig_t *pCfg, bool bArmed);
static bool     s_isAnyActive(const embrHalSleepConfig_t *pCfg);
static bool     s_isInterruptPending(void);

/* ==== Constants the Shared Code Uses ====================================== */

const embrHalPowerPort_t embrHalChipPowerPort = {
    .pIrq        = &embrHalChipIrqPort,
    .pinCanWake  = s_pinCanWake,
    .limits      = s_limits,
    .mostUs      = s_mostUs,
    .prepare     = s_prepare,
    .isPinActive = s_isPinActive,
    .stopCore    = s_stopCore,
    .stopClocks  = s_stopClocks,
    .nextTimerUs = s_nextTimerUs,
    .kick        = s_kick,
    .turnOff     = s_turnOff,
};

/* ==== Static Function Implementations: The Port =========================== */

static bool
s_pinCanWake
(
    const embrHalWakePin_t *pPin,
    embrHalSleepLevel_t     level
)
{
    return level != EMBR_HAL_SLEEP_OFF && embrHalPinIsWired(pPin->pin) &&
           embrHalPinNumber(pPin->pin) < NUM_BANK0_GPIOS;
}

static bool
s_limits
(
    embrHalSleepLevel_t   level,
    embrHalSleepLimits_t *pLimits
)
{
    if (level == EMBR_HAL_SLEEP_CORE)
    {
        *pLimits = (embrHalSleepLimits_t){.latencyUs = 1U};
        return true;
    }
    if (level != EMBR_HAL_SLEEP_CLOCKS)
    {
        return false;
    }
    // As the SDK or the board has set it: a Pico 2's crystal gets 6 ms
    const uint32_t latencyUs =
        LATENCY_US + (xosc_hw->startup & XOSC_STARTUP_DELAY_BITS) *
                         XOSC_DELAY_UNIT / (XOSC_HZ / 1000000U);
    *pLimits = (embrHalSleepLimits_t){
        .leastUs            = latencyUs + WORTH_US,
        .latencyUs          = latencyUs,
        .clockErrorPermille = ERROR_PERMILLE,
    };
    return true;
}

/** @brief The watchdog stands still with the clocks. */
static uint64_t
s_mostUs
(
    embrHalSleepLevel_t level
)
{
    (void)level;
    return EMBR_HAL_POWER_NO_TIME;
}

static bool
s_prepare
(
    const embrHalSleepConfig_t *pCfg
)
{
    for (uint8_t i = 0U; i < pCfg->pinCount; ++i)
    {
        const uint32_t pin = embrHalPinNumber(pCfg->pPins[i].pin);
        gpio_set_function(pin, GPIO_FUNC_SIO);
        gpio_set_dir(pin, false);
        gpio_set_pulls(
            pin, pCfg->pPins[i].pull == EMBR_HAL_GPIO_PULL_UP,
            pCfg->pPins[i].pull == EMBR_HAL_GPIO_PULL_DOWN
        );
    }
    return pCfg->deepest == EMBR_HAL_SLEEP_CORE || embrHalRp2350SlowStart();
}

static bool
s_isPinActive
(
    const embrHalWakePin_t *pPin
)
{
    return gpio_get(embrHalPinNumber(pPin->pin)) == pPin->bHigh;
}

static void
s_stopCore
(
    void
)
{
    __dsb();
    __wfi();
}

static uint64_t
s_stopClocks
(
    const embrHalSleepConfig_t *pCfg,
    uint64_t                    us,
    bool                       *pTimeUp
)
{
    *pTimeUp               = false;
    const uint64_t enterUs = time_us_64();
    for (uint32_t i = 0U; i < NUM_UARTS; ++i)
    {
        if (uart_is_enabled(uart_get_instance(i)))
        {
            uart_tx_wait_blocking(
                uart_get_instance(i)
            ); // A cut byte is a wrong one
        }
    }

    embrRp2350TimebasePause();
    if (embrHalSleepClock != NULL)
    {
        embrHalSleepClock->pause();
    }

    // From one edge of the slow clock to another, or each sleep would be up to a
    // millisecond off.
    uint64_t       startUs = 0U;
    const uint64_t start   = embrHalRp2350SlowEdge(&startUs);
    const uint64_t spentUs = startUs - enterUs;
    if (us != EMBR_HAL_POWER_NO_TIME)
    {
        const uint64_t ticks =
            embrHalRp2350SlowFromUs(us > spentUs ? us - spentUs : 0U);
        powman_timer_enable_alarm_at_ms(start + (ticks != 0U ? ticks : 1U));
    }
    s_armPins(pCfg, true);
    // The state ends for a pin or the timer, but not for an interrupt that waits already. And
    // an alarm that has gone off doesn't go off again.
    if (s_nextTimerUs() != 0U && !s_isInterruptPending() &&
        !s_isAnyActive(pCfg) &&
        (powman_hw->timer & POWMAN_TIMER_ALARM_BITS) == 0U)
    {
        embrHalRp2350Dormant();
    }
    *pTimeUp = us != EMBR_HAL_POWER_NO_TIME &&
               (powman_hw->timer & POWMAN_TIMER_ALARM_BITS) != 0U;
    s_armPins(pCfg, false);
    powman_timer_disable_alarm();
    powman_clear_bits(&powman_hw->timer, POWMAN_TIMER_ALARM_BITS);

    uint64_t       endUs  = 0U;
    const uint64_t end    = embrHalRp2350SlowEdge(&endUs);
    const uint64_t slowUs = embrHalRp2350SlowToUs(end - start);
    const uint64_t awakeUs =
        endUs - startUs; // The chip's own timer stood still
    const uint64_t missed = slowUs > awakeUs ? slowUs - awakeUs : 0U;
    if (embrHalSleepClock != NULL)
    {
        embrHalSleepClock->resume(missed);
    }
    embrRp2350TimebaseResume(missed);
    return spentUs + awakeUs + missed;
}

static uint64_t
s_nextTimerUs
(
    void
)
{
    return embrHalSleepClock != NULL ? embrHalSleepClock->nextTimerUs()
                                     : EMBR_HAL_POWER_NO_TIME;
}

static void
s_kick
(
    void
)
{
    if ((watchdog_hw->ctrl & WATCHDOG_CTRL_ENABLE_BITS) != 0U)
    {
        watchdog_update();
    }
}

/** @brief The power states without the core are still to come; s_limits() says so. */
static bool
s_turnOff
(
    const embrHalSleepConfig_t *pCfg,
    uint64_t                    us
)
{
    (void)pCfg;
    (void)us;
    return false;
}

/* ==== Static Function Implementations: What Wakes ========================= */

/** @brief By level: an edge just before would be over. */
static void
s_armPins
(
    const embrHalSleepConfig_t *pCfg,
    bool                        bArmed
)
{
    for (uint8_t i = 0U; i < pCfg->pinCount; ++i)
    {
        gpio_set_dormant_irq_enabled(
            embrHalPinNumber(pCfg->pPins[i].pin),
            pCfg->pPins[i].bHigh ? GPIO_IRQ_LEVEL_HIGH : GPIO_IRQ_LEVEL_LOW,
            bArmed
        );
    }
}

static bool
s_isAnyActive
(
    const embrHalSleepConfig_t *pCfg
)
{
    for (uint8_t i = 0U; i < pCfg->pinCount; ++i)
    {
        if (s_isPinActive(&pCfg->pPins[i]))
        {
            return true;
        }
    }
    return false;
}

/** @brief Of those that are on, whether or not the core takes them now. */
static bool
s_isInterruptPending
(
    void
)
{
#if defined(__riscv)
    return (riscv_read_csr(mip) & riscv_read_csr(mie)) != 0U;
#else
    return (scb_hw->icsr & M33_ICSR_VECTPENDING_BITS) != 0U;
#endif
}
