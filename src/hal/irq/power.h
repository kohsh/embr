/**
 * @file irq/power.h
 * @brief What a chip provides for embrHalSleep(). The order of events is in `power.c`.
 */

#pragma once

/* ==== Application Includes ================================================ */
#include "irq_port.h"

/* ==== Library Includes ==================================================== */
#include <embr/hal/power.h>

/* ==== Constants =========================================================== */

/** @brief No time: only a pin or another interrupt ends it. */
#define EMBR_HAL_POWER_NO_TIME UINT64_MAX

/* ==== Type Definitions ==================================================== */

/** @brief The chip. What says so is called with its lock held, so with interrupts off. */
typedef struct embrHalPowerPort
{
    const embrHalIrqPort_t *pIrq;
    /** Whether @p pPin can end a sleep at @p level. */
    bool (*pinCanWake)(const embrHalWakePin_t *pPin, embrHalSleepLevel_t level);
    /** What it can do at @p level; false if it hasn't got it. */
    bool (*limits)(embrHalSleepLevel_t level, embrHalSleepLimits_t *pLimits);
    /** The longest that one piece of sleep at @p level may take, for the watchdog or the
     *  chip's own timer; UINT64_MAX if nothing limits it. */
    uint64_t (*mostUs)(embrHalSleepLevel_t level);
    /**
     * Without the lock: sets the pins up, so that they can be read and can wake, and does
     * what takes long, such as measuring the slow clock.
     */
    bool (*prepare)(const embrHalSleepConfig_t *pCfg);
    /** Lock held: whether @p pPin has its waking level now. */
    bool (*isPinActive)(const embrHalWakePin_t *pPin);
    /** Lock held: stops the core until an interrupt is pending. */
    void (*stopCore)(void); // NOLINT(modernize-redundant-void-arg): C
    /**
     * Lock held: stops the clocks for at most @p us. An interrupt that is pending, or a pin
     * that has its level, ends it at once. When it returns, all the clocks are back, and the
     * tick and the microsecond clock have counted the sleep.
     *
     * @param pTimeUp Whether @p us were over.
     * @return How long it took, by the slow clock.
     */
    uint64_t (*stopClocks)(
        const embrHalSleepConfig_t *pCfg,
        uint64_t                    us,
        bool                       *pTimeUp
    );
    /** Lock held: how long until the next timer of `timer.h`: 0 if it is due, UINT64_MAX
     *  if there is none. */
    uint64_t (*nextTimerUs)(void); // NOLINT(modernize-redundant-void-arg): C
    /** Feeds the watchdog, if it runs. */
    void (*kick)(void); // NOLINT(modernize-redundant-void-arg): C
    /**
     * Lock held: turns the chip off for @p us.
     * @return Only if it is still on. True: an interrupt or a pin was faster, look again;
     *         false: it can't.
     */
    bool (*turnOff)(const embrHalSleepConfig_t *pCfg, uint64_t us);
    /** embrHalSleepLastWake(); NULL on a chip that can't be turned off yet. */
    bool (*lastWake)(
        const embrHalSleepConfig_t *pCfg,
        embrHalSleepResult_t       *pResult
    );
} embrHalPowerPort_t;

/* ==== Global Variables ==================================================== */

/** @brief The chip's. */
extern const embrHalPowerPort_t embrHalChipPowerPort;
