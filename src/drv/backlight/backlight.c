/**
 * @file backlight.c
 * @brief Portable PWM backlight driver implementation (zero global state).
 */

/* ==== Application Includes ================================================ */
#include <embr/drv/backlight/backlight.h>

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Forward Declarations ================================================ */

static uint16_t s_pctToDuty(const embrDrvBacklightDev_t *pDev, uint8_t pct);

/* ==== Public Function Implementations ===================================== */

bool
embrDrvBacklightInit
(
    embrDrvBacklightDev_t          *pDev,
    const embrDrvBacklightConfig_t *pCfg
)
{
    if (pDev == NULL || pCfg == NULL)
    {
        return false;
    }

    memset(pDev, 0, sizeof(*pDev));

    if (pCfg->pwm.pOps != NULL)
    {
        pDev->pwm.iface = pCfg->pwm;
    }
    else if (pCfg->pPwmCfg != NULL)
    {
        if (!embrHalPwmCreate(&pDev->pwm, pCfg->pPwmCfg))
        {
            return false;
        }
    }
    else
    {
        return false;
    }

    pDev->bActiveLow = pCfg->bActiveLow;

    uint8_t clamped  = (pCfg->initialPct > 100U) ? 100U : pCfg->initialPct;
    pDev->currentPct = clamped;
    embrHalPwmSetDuty(&pDev->pwm.iface, s_pctToDuty(pDev, clamped));

    if (!embrHalPwmStart(&pDev->pwm.iface))
    {
        return false;
    }

    pDev->bInitialized = true;
    return true;
}

void
embrDrvBacklightSet
(
    embrDrvBacklightDev_t *pDev,
    uint8_t                percent
)
{
    if (pDev == NULL || !pDev->bInitialized)
    {
        return;
    }

    uint8_t clamped  = (percent > 100U) ? 100U : percent;
    pDev->currentPct = clamped;
    embrHalPwmSetDuty(&pDev->pwm.iface, s_pctToDuty(pDev, clamped));
}

uint8_t
embrDrvBacklightGet
(
    const embrDrvBacklightDev_t *pDev
)
{
    return (pDev != NULL) ? pDev->currentPct : 0U;
}

/* ==== Static Function Implementations ===================================== */

static uint16_t
s_pctToDuty
(
    const embrDrvBacklightDev_t *pDev,
    uint8_t                      pct
)
{
    const uint32_t clamped = (pct > 100U) ? 100U : (uint32_t)pct;
    const uint32_t duty    = (clamped * EMBR_HAL_PWM_DUTY_FULL) / 100U;
    return (uint16_t)(pDev->bActiveLow ? (EMBR_HAL_PWM_DUTY_FULL - duty)
                                       : duty);
}
