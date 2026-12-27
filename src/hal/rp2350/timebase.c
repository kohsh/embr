/**
 * @file timebase.c
 * @brief RP2350 dedicated hardware timer alarm tick timebase implementation.
 */

/* ==== Application Includes ================================================ */
#include <embr/hal/timebase.h>

/* ==== System Includes ===================================================== */
#include <hardware/irq.h>
#include <hardware/timer.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <stdint.h>

/* ==== Internal Types ====================================================== */

typedef struct rp2350Timebase
{
    uint32_t          alarmNum;
    uint32_t          periodUs;
    uint32_t          dueUs; /**< When the next tick is due (TIMERAWL). */
    volatile uint32_t tickMs;
    volatile bool     bActive;
} rp2350Timebase_t;

_Static_assert(
    sizeof(rp2350Timebase_t) <= EMBR_HAL_TIMEBASE_STORAGE_SIZE,
    "EMBR_HAL_TIMEBASE_STORAGE_SIZE is too small"
);
_Static_assert(
    _Alignof(rp2350Timebase_t) <= 8U,
    "rp2350Timebase_t alignment exceeds storage alignment"
);

/* ==== Private Variables =================================================== */

static embrHalTimebaseObj_t   *s_pTimebaseObj = NULL;
static embrHalTimebaseConfig_t s_timebaseCfg  = {0};
static uint64_t                s_skippedUs    = 0U; /**< Slept, in all. */
static uint64_t s_restUs = 0U; /**< Of that, no whole tick yet. */

/* ==== Forward Declarations ================================================ */

static void s_alarmIrqHandler(void);

/* ==== Internal Accessor (used by system.c) ================================ */

bool     embrRp2350TimebaseStart(void);
uint32_t embrRp2350TimebaseGetTickMs(void);
void     embrRp2350TimebasePause(void);
void     embrRp2350TimebaseResume(uint64_t us);

/* ==== Public Function Implementations ===================================== */

void
embrHalTimebaseBind
(
    embrHalTimebaseObj_t          *pObj,
    const embrHalTimebaseConfig_t *pCfg
)
{
    s_pTimebaseObj = pObj;
    if (pCfg != NULL)
    {
        s_timebaseCfg = *pCfg;
    }
    else
    {
        s_timebaseCfg = (embrHalTimebaseConfig_t){0};
    }
}

void
embrHalTimebaseIrqHandler
(
    embrHalTimebaseObj_t *pObj
)
{
    if (pObj == NULL)
    {
        return;
    }
    rp2350Timebase_t *pTb = (rp2350Timebase_t *)(void *)pObj->storage;
    if (!pTb->bActive)
    {
        return;
    }

    const uint32_t mask = 1UL << pTb->alarmNum;
    if ((timer0_hw->intr & mask) != 0U)
    {
        // Each tick is due one period after the last one was due, however late
        // this runs: counting from now would add every delay up, and the clock
        // would fall behind. An alarm matches one exact time, so ticks that
        // are already past are counted here, or none would come again.
        do
        {
            pTb->tickMs++;
            pTb->dueUs                      += pTb->periodUs;
            timer0_hw->alarm[pTb->alarmNum]  = pTb->dueUs;
            hw_clear_bits(&timer0_hw->intr, mask);
        } while ((int32_t)(timer0_hw->timerawl - pTb->dueUs) >= 0);
    }
}

/* ==== Internal Helper Implementations ===================================== */

bool
embrRp2350TimebaseStart
(
    void
)
{
    if (s_pTimebaseObj == NULL || s_timebaseCfg.tickHz == 0U)
    {
        return true; /* Unbound timebase falls back to timer0_hw->timerawl */
    }

    uint32_t alarmNum = (uint32_t)s_timebaseCfg.unit;
    if (alarmNum >= NUM_ALARMS)
    {
        alarmNum = 0U;
    }

    rp2350Timebase_t *pTb = (rp2350Timebase_t *)(void *)s_pTimebaseObj->storage;
    pTb->alarmNum         = alarmNum;
    pTb->periodUs         = 1000000UL / s_timebaseCfg.tickHz;
    if (pTb->periodUs == 0U)
    {
        pTb->periodUs = 1000U;
    }
    pTb->tickMs  = 0U;
    pTb->bActive = true;

    const uint32_t irqNum = TIMER0_IRQ_0 + alarmNum;
    hw_clear_bits(&timer0_hw->intr, 1UL << alarmNum);
    hw_set_bits(&timer0_hw->inte, 1UL << alarmNum);
    irq_set_exclusive_handler(irqNum, s_alarmIrqHandler);
    irq_set_enabled(irqNum, true);
    pTb->dueUs                 = timer0_hw->timerawl + pTb->periodUs;
    timer0_hw->alarm[alarmNum] = pTb->dueUs;
    return true;
}

uint32_t
embrRp2350TimebaseGetTickMs
(
    void
)
{
    if (s_pTimebaseObj != NULL)
    {
        const rp2350Timebase_t *pTb =
            (const rp2350Timebase_t *)(void *)s_pTimebaseObj->storage;
        if (pTb->bActive)
        {
            return pTb->tickMs;
        }
    }
    return (uint32_t)((time_us_64() + s_skippedUs) / 1000ULL);
}

/** @brief No tick interrupts until embrRp2350TimebaseResume(), or one that waits would end
 *         every sleep. Those that come due meanwhile are counted then. */
void
embrRp2350TimebasePause
(
    void
)
{
    if (s_pTimebaseObj == NULL)
    {
        return;
    }
    const rp2350Timebase_t *pTb =
        (const rp2350Timebase_t *)(void *)s_pTimebaseObj->storage;
    if (pTb->bActive)
    {
        hw_clear_bits(&timer0_hw->inte, 1UL << pTb->alarmNum);
        irq_clear(TIMER0_IRQ_0 + pTb->alarmNum);
    }
}

/** @brief Counts @p us in which the timer stood still, too. Its alarm stays: the tick that
 *         runs has as much left as before. */
void
embrRp2350TimebaseResume
(
    uint64_t us
)
{
    s_skippedUs += us;
    if (s_pTimebaseObj == NULL)
    {
        return;
    }
    rp2350Timebase_t *pTb = (rp2350Timebase_t *)(void *)s_pTimebaseObj->storage;
    if (pTb->bActive)
    {
        s_restUs    += us;
        pTb->tickMs += (uint32_t)(s_restUs / pTb->periodUs);
        s_restUs    %= pTb->periodUs;
        // Those that came due meanwhile, now, or whoever asks before their interrupt runs
        // is told too little.
        embrHalTimebaseIrqHandler(s_pTimebaseObj);
        hw_set_bits(&timer0_hw->inte, 1UL << pTb->alarmNum);
    }
}

/* ==== Static Function Implementations ===================================== */

static void
s_alarmIrqHandler
(
    void
)
{
    embrHalTimebaseIrqHandler(s_pTimebaseObj);
}
