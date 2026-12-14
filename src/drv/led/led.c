/**
 * @file led.c
 * @brief Portable digital status LED driver implementation (zero global state).
 */

/* ==== Application Includes ================================================ */
#include <embr/drv/led/led.h>

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Public Function Implementations ===================================== */

bool
embrDrvLedInit
(
    embrDrvLedDev_t          *pDev,
    const embrDrvLedConfig_t *pCfg
)
{
    if (pDev == NULL || pCfg == NULL)
    {
        return false;
    }

    memset(pDev, 0, sizeof(*pDev));

    if (pCfg->gpio.pOps != NULL)
    {
        pDev->gpio.iface = pCfg->gpio;
    }
    else if (pCfg->pGpioCfg != NULL)
    {
        if (!embrHalGpioCreate(&pDev->gpio, pCfg->pGpioCfg))
        {
            return false;
        }
    }
    else
    {
        return false;
    }

    pDev->bActiveLow   = pCfg->bActiveLow;
    pDev->bInitialized = true;
    embrDrvLedSet(pDev, pCfg->bInitialOn);
    return true;
}

void
embrDrvLedSet
(
    embrDrvLedDev_t *pDev,
    bool             bOn
)
{
    if (pDev == NULL || !pDev->bInitialized)
    {
        return;
    }

    pDev->bOn     = bOn;
    bool bPinHigh = (bOn != pDev->bActiveLow);
    embrHalGpioWrite(&pDev->gpio.iface, bPinHigh);
}

bool
embrDrvLedGet
(
    const embrDrvLedDev_t *pDev
)
{
    return (pDev != NULL) && pDev->bOn;
}
