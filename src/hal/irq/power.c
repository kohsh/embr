/**
 * @file power.c
 * @brief embrHalSleep() on every chip: how deep, for how long, and in which order.
 */

/* ==== Application Includes ================================================ */
#include "power.h"
#include "sleep_hold.h"

/* ==== Library Includes ==================================================== */
#include <embr/hal/system.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Forward Declarations ================================================ */

static embrHalSleepLevel_t
s_chooseLevel(const embrHalSleepConfig_t *pCfg, uint64_t us);
static uint64_t s_pieceUs(uint64_t us);
static uint32_t s_reasons(uint32_t pins, uint64_t sleptUs, uint64_t wantUs);
static uint64_t s_sinceUs(uint32_t *pLastMs);
static uint64_t s_least(uint64_t a, uint64_t b);
static uint32_t s_activePins(const embrHalSleepConfig_t *pCfg);

/* ==== Function Implementations ============================================ */

embrHalStatus_t
embrHalSleepCheck
(
    const embrHalSleepConfig_t *pCfg
)
{
    const embrHalPowerPort_t *pPort = &embrHalChipPowerPort;
    if (pCfg == NULL || pCfg->pinCount > EMBR_HAL_SLEEP_MAX_PINS ||
        (pCfg->pinCount != 0U && pCfg->pPins == NULL))
    {
        return EMBR_HAL_INVALID;
    }
    embrHalSleepLimits_t limits;
    if (!pPort->limits(pCfg->deepest, &limits))
    {
        return EMBR_HAL_UNSUPPORTED;
    }
    if (pCfg->deepest != EMBR_HAL_SLEEP_CORE && pCfg->wakeAfterMs == 0U &&
        pCfg->pinCount == 0U)
    {
        return EMBR_HAL_INVALID; // Nothing would wake it
    }
    for (uint8_t i = 0U; i < pCfg->pinCount; ++i)
    {
        if (!pPort->pinCanWake(&pCfg->pPins[i], pCfg->deepest))
        {
            return EMBR_HAL_INVALID;
        }
    }
    // A chip that is off can't feed its watchdog in between.
    if (pCfg->deepest == EMBR_HAL_SLEEP_OFF)
    {
        const uint64_t most = pPort->mostUs(EMBR_HAL_SLEEP_OFF);
        if (most != UINT64_MAX &&
            (pCfg->wakeAfterMs == 0U || pCfg->wakeAfterMs * 1000ULL > most))
        {
            return EMBR_HAL_INVALID;
        }
    }
    return EMBR_HAL_OK;
}

embrHalStatus_t
embrHalSleep
(
    const embrHalSleepConfig_t *pCfg,
    embrHalSleepResult_t       *pResult
)
{
    const embrHalPowerPort_t *pPort  = &embrHalChipPowerPort;
    const embrHalStatus_t     status = embrHalSleepCheck(pCfg);
    if (status != EMBR_HAL_OK)
    {
        return status;
    }
    uint32_t lastMs = embrHalSystemGetTickMs();
    if (!pPort->prepare(pCfg))
    {
        return EMBR_HAL_ERROR;
    }

    embrHalSleepResult_t result  = {.level = EMBR_HAL_SLEEP_CORE};
    const uint64_t       wantUs  = (pCfg->wakeAfterMs != 0U)
                                       ? pCfg->wakeAfterMs * 1000ULL
                                       : EMBR_HAL_POWER_NO_TIME;
    uint64_t             sleptUs = 0U;
    while (result.wokenBy == 0U)
    {
        pPort->kick();
        const uint32_t state = pPort->pIrq->lock();
        // From here to here: a millisecond that turns over between two waits counts, too.
        sleptUs          += s_sinceUs(&lastMs);
        result.pins       = s_activePins(pCfg);
        const bool bOver  = pCfg->isOver != NULL && pCfg->isOver(pCfg->pCtx);
        if (result.pins != 0U || sleptUs >= wantUs || bOver)
        {
            pPort->pIrq->unlock(state);
            result.wokenBy = s_reasons(result.pins, sleptUs, wantUs) |
                             (bOver ? EMBR_HAL_WAKE_OVER : 0U);
            break;
        }

        const uint64_t leftUs =
            (wantUs == EMBR_HAL_POWER_NO_TIME) ? wantUs : wantUs - sleptUs;
        const uint64_t timerUs = pPort->nextTimerUs();
        const uint64_t us      = s_least(leftUs, timerUs);
        const bool     bHeld   = embrHalSleepClockHolds != 0U;
        switch (s_chooseLevel(pCfg, us))
        {
            case EMBR_HAL_SLEEP_OFF:
            {
                const bool bAgain = pPort->turnOff(pCfg, leftUs);
                pPort->pIrq->unlock(state); // What was faster runs here
                if (!bAgain)
                {
                    return EMBR_HAL_ERROR;
                }
                break;
            }

            case EMBR_HAL_SLEEP_CLOCKS:
            {
                bool bTimeUp = false;
                sleptUs += pPort->stopClocks(pCfg, s_pieceUs(us), &bTimeUp);
                lastMs =
                    embrHalSystemGetTickMs(); // It has counted the sleep as well
                result.level = EMBR_HAL_SLEEP_CLOCKS;
                result.pins  = s_activePins(pCfg);
                // It may be back too late for a timer, whose callback runs right below.
                const bool bTimerDue = pPort->nextTimerUs() == 0U;
                pPort->pIrq->unlock(state);
                result.wokenBy = s_reasons(result.pins, sleptUs, wantUs);
                if (result.wokenBy == 0U && (!bTimeUp || bTimerDue))
                {
                    result.wokenBy = EMBR_HAL_WAKE_IRQ;
                }
                break; // Or it was only a piece, or woke early to be there in time
            }

            default:
            {
                pPort->stopCore();
                pPort->pIrq->unlock(state); // The interrupt runs here
                sleptUs        += s_sinceUs(&lastMs);
                result.pins     = s_activePins(pCfg);
                result.wokenBy  = s_reasons(result.pins, sleptUs, wantUs);
                // What a deeper sleep has left over is short, and the tick's interrupts
                // in it are nobody's business.
                const bool bRest = result.level == EMBR_HAL_SLEEP_CLOCKS &&
                                   !bHeld && us == leftUs;
                if (result.wokenBy == 0U && !bRest)
                {
                    result.wokenBy = EMBR_HAL_WAKE_IRQ;
                }
                break;
            }
        }
    }
    result.sleptMs = (uint32_t)(sleptUs / 1000U);
    if (pResult != NULL)
    {
        *pResult = result;
    }
    return EMBR_HAL_OK;
}

bool
embrHalSleepLastWake
(
    const embrHalSleepConfig_t *pCfg,
    embrHalSleepResult_t       *pResult
)
{
    const embrHalPowerPort_t *pPort = &embrHalChipPowerPort;
    if (pResult == NULL || pPort->lastWake == NULL)
    {
        return false;
    }
    embrHalSleepResult_t result = {.level = EMBR_HAL_SLEEP_OFF};
    if (!pPort->lastWake(pCfg, &result))
    {
        return false;
    }
    *pResult = result;
    return true;
}

bool
embrHalSleepGetLimits
(
    embrHalSleepLevel_t   level,
    embrHalSleepLimits_t *pLimits
)
{
    return pLimits != NULL && embrHalChipPowerPort.limits(level, pLimits);
}

embrHalSleepLevel_t
embrHalSleepDeepest
(
    void
)
{
    if (embrHalSleepClockHolds != 0U)
    {
        return EMBR_HAL_SLEEP_CORE;
    }
    return embrHalSleepPowerHolds != 0U ? EMBR_HAL_SLEEP_CLOCKS
                                        : EMBR_HAL_SLEEP_OFF;
}

void
embrHalSleepAllowAtMost
(
    embrHalSleepLevel_t level
)
{
    const embrHalIrqPort_t *pIrq  = embrHalChipPowerPort.pIrq;
    const uint32_t          state = pIrq->lock();
    if (level == EMBR_HAL_SLEEP_CORE)
    {
        embrHalSleepHoldClocks();
    }
    else if (level == EMBR_HAL_SLEEP_CLOCKS)
    {
        embrHalSleepPowerHolds = embrHalSleepPowerHolds + 1U;
    }
    pIrq->unlock(state);
}

void
embrHalSleepRelease
(
    embrHalSleepLevel_t level
)
{
    const embrHalIrqPort_t *pIrq  = embrHalChipPowerPort.pIrq;
    const uint32_t          state = pIrq->lock();
    if (level == EMBR_HAL_SLEEP_CORE)
    {
        embrHalSleepReleaseClocks();
    }
    else if (level == EMBR_HAL_SLEEP_CLOCKS)
    {
        embrHalSleepPowerHolds = embrHalSleepPowerHolds - 1U;
    }
    pIrq->unlock(state);
}

/* ==== Static Function Implementations ===================================== */

/** @brief The deepest that nobody objects to and that is worth it for @p us. */
static embrHalSleepLevel_t
s_chooseLevel
(
    const embrHalSleepConfig_t *pCfg,
    uint64_t                    us
)
{
    if (embrHalSleepClockHolds != 0U)
    {
        return EMBR_HAL_SLEEP_CORE;
    }
    if (pCfg->deepest == EMBR_HAL_SLEEP_OFF && embrHalSleepPowerHolds == 0U)
    {
        return EMBR_HAL_SLEEP_OFF; // What it takes to come back is the program's choice
    }
    embrHalSleepLimits_t limits;
    if (pCfg->deepest == EMBR_HAL_SLEEP_CORE ||
        !embrHalChipPowerPort.limits(EMBR_HAL_SLEEP_CLOCKS, &limits) ||
        us < limits.leastUs || us <= limits.latencyUs ||
        (pCfg->maxLatencyUs != 0U && limits.latencyUs > pCfg->maxLatencyUs))
    {
        return EMBR_HAL_SLEEP_CORE;
    }
    return EMBR_HAL_SLEEP_CLOCKS;
}

/** @brief How long the clocks stop at once: early enough to be back after @p us. */
static uint64_t
s_pieceUs
(
    uint64_t us
)
{
    const uint64_t most = embrHalChipPowerPort.mostUs(EMBR_HAL_SLEEP_CLOCKS);
    embrHalSleepLimits_t limits = {0};
    (void)embrHalChipPowerPort.limits(EMBR_HAL_SLEEP_CLOCKS, &limits);
    return (us == EMBR_HAL_POWER_NO_TIME)
               ? most
               : s_least(us - limits.latencyUs, most);
}

static uint32_t
s_reasons
(
    uint32_t pins,
    uint64_t sleptUs,
    uint64_t wantUs
)
{
    return (pins != 0U ? EMBR_HAL_WAKE_PIN : 0U) |
           (sleptUs >= wantUs ? EMBR_HAL_WAKE_TIME : 0U);
}

/** @brief Since the last call, by the tick, which goes on while only the core stops. */
static uint64_t
s_sinceUs
(
    uint32_t *pLastMs
)
{
    const uint32_t nowMs  = embrHalSystemGetTickMs();
    const uint32_t passed = nowMs - *pLastMs;
    *pLastMs              = nowMs;
    return passed * 1000ULL;
}

static uint64_t
s_least
(
    uint64_t a,
    uint64_t b
)
{
    return a < b ? a : b;
}

static uint32_t
s_activePins
(
    const embrHalSleepConfig_t *pCfg
)
{
    uint32_t pins = 0U;
    for (uint8_t i = 0U; i < pCfg->pinCount; ++i)
    {
        pins |=
            embrHalChipPowerPort.isPinActive(&pCfg->pPins[i]) ? 1UL << i : 0U;
    }
    return pins;
}
