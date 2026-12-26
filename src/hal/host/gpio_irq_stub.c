/**
 * @file gpio_irq_stub.c
 * @brief `gpio_irq.h` on the host, which has no pins.
 */

/* ==== Application Includes ================================================ */
#include <embr/hal/gpio_irq.h>

/* ==== Public Function Implementations ===================================== */

embrHalStatus_t
embrHalGpioIrqEnable
(
    embrHalGpioObj_t             *pObj,
    const embrHalGpioIrqConfig_t *pCfg
)
{
    (void)pObj;
    (void)pCfg;
    return EMBR_HAL_UNSUPPORTED;
}

void
embrHalGpioIrqDisable
(
    embrHalGpioObj_t *pObj
)
{
    (void)pObj;
}

void
embrHalGpioIrqHandler
(
    void
)
{
}
