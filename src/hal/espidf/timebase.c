/**
 * @file timebase.c
 * @brief ESP-IDF `esp_timer` periodic tick timebase implementation.
 *
 * ESP-IDF owns the hardware timers (SYSTIMER behind `esp_timer`), so the
 * bound timebase is a periodic `esp_timer` at `tickHz`; `timerId` is
 * ignored. Each period runs embrHalTimebaseIrqHandler(), which advances the
 * millisecond tick. Unbound, the tick reads `esp_timer_get_time()`.
 */

/* ==== Application Includes ================================================ */
#include <embr/hal/atomic.h>
#include <embr/hal/timebase.h>

/* ==== System Includes ===================================================== */
#include <esp_timer.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <stdint.h>

/* ==== Internal Types ====================================================== */

typedef struct espIdfTimebase
{
    esp_timer_handle_t timer;
    uint64_t           periodUs;
    volatile uint32_t  tickMs;
    volatile bool      bActive;
} espIdfTimebase_t;

_Static_assert(
    sizeof(espIdfTimebase_t) <= EMBR_HAL_TIMEBASE_STORAGE_SIZE,
    "EMBR_HAL_TIMEBASE_STORAGE_SIZE is too small"
);
_Static_assert(
    _Alignof(espIdfTimebase_t) <= 8U,
    "espIdfTimebase_t alignment exceeds storage alignment"
);

/* ==== Private Variables =================================================== */

static embrHalTimebaseObj_t   *s_pTimebaseObj = NULL;
static embrHalTimebaseConfig_t s_timebaseCfg  = {0};

/* ==== Forward Declarations ================================================ */

static void s_timerCb(void *pArg);

/* ==== Internal Accessor (used by system.c) ================================ */

bool     embrEspIdfTimebaseStart(void);
uint32_t embrEspIdfTimebaseGetTickMs(void);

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
    espIdfTimebase_t *pTb = (espIdfTimebase_t *)(void *)pObj->storage;
    if (embrHalAtomicLoadBoolAcq(&pTb->bActive))
    {
        const uint32_t next = embrHalAtomicLoadU32Acq(&pTb->tickMs) + 1U;
        embrHalAtomicStoreU32Rel(&pTb->tickMs, next);
    }
}

/* ==== Internal Helper Implementations ===================================== */

bool
embrEspIdfTimebaseStart
(
    void
)
{
    if (s_pTimebaseObj == NULL || s_timebaseCfg.tickHz == 0U)
    {
        return true; /* Unbound timebase falls back to esp_timer_get_time() */
    }

    espIdfTimebase_t *pTb = (espIdfTimebase_t *)(void *)s_pTimebaseObj->storage;
    if (pTb->bActive)
    {
        return true;
    }
    pTb->periodUs = 1000000ULL / s_timebaseCfg.tickHz;
    if (pTb->periodUs == 0U)
    {
        pTb->periodUs = 1000U;
    }
    pTb->tickMs = 0U;

    const esp_timer_create_args_t args = {
        .callback              = s_timerCb,
        .arg                   = s_pTimebaseObj,
        .dispatch_method       = ESP_TIMER_TASK,
        .name                  = "embr_tick",
        .skip_unhandled_events = false,
    };
    if (esp_timer_create(&args, &pTb->timer) != ESP_OK)
    {
        return false;
    }
    embrHalAtomicStoreBoolRel(&pTb->bActive, true);
    if (esp_timer_start_periodic(pTb->timer, pTb->periodUs) != ESP_OK)
    {
        embrHalAtomicStoreBoolRel(&pTb->bActive, false);
        (void)esp_timer_delete(pTb->timer);
        pTb->timer = NULL;
        return false;
    }
    return true;
}

uint32_t
embrEspIdfTimebaseGetTickMs
(
    void
)
{
    if (s_pTimebaseObj != NULL)
    {
        const espIdfTimebase_t *pTb =
            (const espIdfTimebase_t *)(void *)s_pTimebaseObj->storage;
        if (embrHalAtomicLoadBoolAcq(&pTb->bActive))
        {
            return embrHalAtomicLoadU32Acq(&pTb->tickMs);
        }
    }
    return (uint32_t)((uint64_t)esp_timer_get_time() / 1000ULL);
}

/* ==== Static Function Implementations ===================================== */

static void
s_timerCb
(
    void *pArg
)
{
    embrHalTimebaseIrqHandler((embrHalTimebaseObj_t *)pArg);
}
