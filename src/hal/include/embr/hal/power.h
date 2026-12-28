/**
 * @file power.h
 * @brief Sleeping deeper than embrHalSleepUntil(): with the clocks stopped, or the chip off.
 *
 * The program says how deep it may go, for how long, and what may wake it. What it says is
 * the same on every chip; which of the chip's modes that is, the HAL decides.
 *
 * How much current a level saves hasn't been measured on any chip.
 * @addtogroup embr_hal
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/gpio.h>
#include <embr/hal/pin.h>
#include <embr/hal/sleep.h>
#include <embr/hal/status.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/** @brief Its time was over. @since hal 3.1.0 */
#define EMBR_HAL_WAKE_TIME (1UL << 0U)
/** @brief One of its pins: `embrHalSleepResult_t::pins` says which. @since hal 3.1.0 */
#define EMBR_HAL_WAKE_PIN (1UL << 1U)
/** @brief Any other interrupt, also a timer of `timer.h` that was due. @since hal 3.1.0 */
#define EMBR_HAL_WAKE_IRQ (1UL << 2U)
/** @brief `embrHalSleepConfig_t::isOver` said true. @since hal 3.2.0 */
#define EMBR_HAL_WAKE_OVER (1UL << 3U)

/** @brief Most pins that may wake one sleep. @since hal 3.1.0 */
#define EMBR_HAL_SLEEP_MAX_PINS (16U)

/* ==== Types =============================================================== */

/** @brief How much stops. @since hal 3.1.0 */
typedef enum embrHalSleepLevel
{
    /** The core. Everything else goes on, and any interrupt wakes it. */
    EMBR_HAL_SLEEP_CORE = 0,
    /** The fast clocks too. RAM, pins and settings stay, and the program goes on. */
    EMBR_HAL_SLEEP_CLOCKS,
    /** Nearly everything. The program starts from the beginning. */
    EMBR_HAL_SLEEP_OFF,
} embrHalSleepLevel_t;

/**
 * @brief A pin that ends a sleep.
 *
 * A pin that a peripheral receives on stays with it, at #EMBR_HAL_SLEEP_CLOCKS. So a UART's RX
 * pin wakes the chip by the first bit of a byte, with `bHigh` false. A UART that receives keeps
 * the clocks: call embrHalUartStopReceive() before the sleep and embrHalUartStartReceive()
 * after it. The byte that wakes is lost or wrong, as is what follows it within
 * embrHalSleepLimits_t::latencyUs, so the other end sends one byte, waits, and then says what it
 * has to say. The line may be high again by the time the program runs: the sleep then ends with
 * #EMBR_HAL_WAKE_IRQ.
 *
 * @since hal 3.1.0
 */
typedef struct embrHalWakePin
{
    embrHalPin_t      pin;
    embrHalGpioPull_t pull;
    /** The level that wakes. A pin that has it already wakes at once. */
    bool bHigh;
} embrHalWakePin_t;

/** @brief One sleep. @since hal 3.1.0 */
typedef struct embrHalSleepConfig
{
    /** Never deeper than this, but less deep if something needs its clock. */
    embrHalSleepLevel_t deepest;
    /**
     * Goes on after this time at the latest; 0: only when something else wakes it. Deeper
     * than #EMBR_HAL_SLEEP_CORE it is counted by a slow clock, which may be a little off:
     * embrHalSleepGetLimits() says how much.
     */
    uint32_t                wakeAfterMs;
    const embrHalWakePin_t *pPins;
    uint8_t                 pinCount;
    /** The longest wake-up that will do, in microseconds; 0: any. */
    uint32_t maxLatencyUs;
    /** Backend-specific settings, or NULL. */
    const void *pBackend;
    /**
     * Whether what the program waits for has happened, or NULL. Asked with this core's
     * interrupts off, right before anything stops. Without it, an interrupt between the
     * program's own look and embrHalSleep() is only noticed when something else ends the
     * sleep. @since hal 3.2.0
     */
    embrHalSleepIsOverFn_t isOver;
    /** Handed to `isOver`. @since hal 3.2.0 */
    void *pCtx;
} embrHalSleepConfig_t;

/** @brief How a sleep went. @since hal 3.1.0 */
typedef struct embrHalSleepResult
{
    /** How deep it really was. */
    embrHalSleepLevel_t level;
    /** `EMBR_HAL_WAKE_*`, one or more. */
    uint32_t wokenBy;
    /** Bit n: `pPins[n]` has its level. */
    uint32_t pins;
    /** How long, by the clock that went on meanwhile. */
    uint32_t sleptMs;
} embrHalSleepResult_t;

/** @brief What a chip can do at a level. @since hal 3.1.0 */
typedef struct embrHalSleepLimits
{
    /** Shorter isn't worth it: then it stays at a level above. */
    uint32_t leastUs;
    /** From the wake-up to the program, at worst. */
    uint32_t latencyUs;
    /** How wrong its clock may be, in parts per thousand, as it is set up now. */
    uint32_t clockErrorPermille;
} embrHalSleepLimits_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Sleeps once. From the program without an OS, with interrupts on.
 *
 * Transfers, and whatever else needs a clock, keep the chip at #EMBR_HAL_SLEEP_CORE; there it
 * returns after the first interrupt. So call it in a loop until what the program waits for has
 * happened, and give it that question as `isOver`, too. A running embrHalTimer_t wakes it
 * in time, and `embrHalClockUs()` and the tick count the sleep.
 *
 * @param pCfg    How deep, how long, and what wakes it.
 * @param pResult How it went, or NULL. Not at #EMBR_HAL_SLEEP_OFF, which doesn't return.
 * @return #EMBR_HAL_OK, or what embrHalSleepCheck() says.
 * @since hal 3.1.0
 */
embrHalStatus_t
embrHalSleep(const embrHalSleepConfig_t *pCfg, embrHalSleepResult_t *pResult);

/**
 * @brief How the sleep at #EMBR_HAL_SLEEP_OFF ended that this start of the program follows.
 *
 * The program has begun anew, with nothing but what `embr/hal/retained.h` kept.
 *
 * @param pCfg    As it was for that sleep, to tell its pins apart; NULL: only `wokenBy`.
 * @param pResult Its `sleptMs` is 0: nobody has counted.
 * @return False if the reset was another one.
 * @since hal 3.2.0
 */
bool embrHalSleepLastWake(
    const embrHalSleepConfig_t *pCfg,
    embrHalSleepResult_t       *pResult
);

/**
 * @brief Whether embrHalSleep() would take @p pCfg, without sleeping.
 * @return #EMBR_HAL_INVALID if nothing would wake it, or a pin can't at that level;
 *         #EMBR_HAL_UNSUPPORTED if the chip hasn't got the level.
 * @since hal 3.1.0
 */
embrHalStatus_t embrHalSleepCheck(const embrHalSleepConfig_t *pCfg);

/** @brief What the chip can do at @p level; false if nothing. @since hal 3.1.0 */
bool
embrHalSleepGetLimits(embrHalSleepLevel_t level, embrHalSleepLimits_t *pLimits);

/**
 * @brief How deep a sleep could be right now: what nobody has a reason against.
 * @return #EMBR_HAL_SLEEP_CORE while something needs its clock, else #EMBR_HAL_SLEEP_CLOCKS
 *         or, if the program hasn't objected to that, #EMBR_HAL_SLEEP_OFF.
 * @since hal 3.2.0
 */
embrHalSleepLevel_t embrHalSleepDeepest(void);

/**
 * @brief One more reason not to sleep deeper than @p level, for what the HAL can't know.
 *        Counted. From anywhere.
 * @since hal 3.1.0
 */
void embrHalSleepAllowAtMost(embrHalSleepLevel_t level);

/** @brief Takes one embrHalSleepAllowAtMost() back. @since hal 3.1.0 */
void embrHalSleepRelease(embrHalSleepLevel_t level);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_hal */
