/**
 * @file timebase.c
 * @brief The tick on ESP-IDF, worked out from `esp_timer` when somebody asks.
 *
 * ESP-IDF owns the hardware timers, so `unit` is ignored, and there is no interrupt: one
 * per millisecond would keep the chip from sleeping. Unbound, the tick is a millisecond.
 */

/* ==== Library Includes ==================================================== */
#include <embr/hal/timebase.h>

/* ==== System Includes ===================================================== */
#include <esp_timer.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ==== Private Variables =================================================== */

static embrHalTimebaseObj_t *s_pTimebaseObj = NULL;
static uint32_t              s_tickHz       = 1000U;
static int64_t               s_startUs      = 0;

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
    s_tickHz       = (pObj != NULL && pCfg != NULL && pCfg->tickHz != 0U)
                         ? pCfg->tickHz
                         : 1000U;
}

void
embrHalTimebaseIrqHandler
(
    embrHalTimebaseObj_t *pObj
)
{
    (void)pObj; // There is no interrupt
}

/* ==== Internal Helper Implementations ===================================== */

bool
embrEspIdfTimebaseStart
(
    void
)
{
    if (s_pTimebaseObj != NULL)
    {
        s_startUs = esp_timer_get_time();
    }
    return true;
}

uint32_t
embrEspIdfTimebaseGetTickMs
(
    void
)
{
    return (uint32_t)(((uint64_t)(esp_timer_get_time() - s_startUs) *
                       s_tickHz) /
                      1000000ULL);
}
