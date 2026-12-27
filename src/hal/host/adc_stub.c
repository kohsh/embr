/**
 * @file adc_stub.c
 * @brief Host-build stub definitions for `embr::hal_backend` ADC factory and
 *        IRQ dispatch symbols.
 */

/* ==== Application Includes ================================================ */
#include <embr/hal/adc.h>

/* ==== Public Function Implementations ===================================== */

bool
embrHalAdcCreate
(
    embrHalAdcObj_t          *pObj,
    const embrHalAdcConfig_t *pCfg
)
{
    (void)pObj;
    (void)pCfg;
    return false;
}

void
embrHalAdcIrqHandler
(
    embrHalAdcObj_t *pObj
)
{
    (void)pObj;
}

void
embrHalAdcDmaIrqHandler
(
    embrHalAdcObj_t *pObj
)
{
    (void)pObj;
}
