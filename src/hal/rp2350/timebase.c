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

/* ==== Forward Declarations ================================================ */

static void s_alarmIrqHandler(void);

/* ==== Internal Accessor (used by system.c) ================================ */

bool     embrRp2350TimebaseStart(void);
uint32_t embrRp2350TimebaseGetTickMs(void);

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

    uint32_t alarmNum = (uint32_t)s_timebaseCfg.timerId;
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
    return (uint32_t)(time_us_64() / 1000ULL);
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
