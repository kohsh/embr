/**
 * @file host_hal_stub.c
 * @brief Host-build stub definitions for `embr::hal_backend` factory and IRQ
 *        dispatch symbols.
 *
 * Allows standalone driver libraries (`embr::drv_*`) to own `embrHal*Obj_t`
 * instances and reference `embrHal*Create()` / `embrHal*IrqHandler()` while
 * linking cleanly into host unit tests (where tests inject fake `embrHal*_t`
 * vtables).
 */

/* ==== Application Includes ================================================ */
#include <embr/hal/flash.h>
#include <embr/hal/gpio.h>
#include <embr/hal/pwm.h>
#include <embr/hal/quad_timer.h>
#include <embr/hal/spi.h>
#include <embr/hal/uart.h>
#include <embr/hal/usb_pcd.h>
#include <embr/hal/watchdog.h>

/* ==== Public Function Implementations ===================================== */

bool
embrHalGpioCreate
(
    embrHalGpioObj_t          *pObj,
    const embrHalGpioConfig_t *pCfg
)
{
    (void)pObj;
    (void)pCfg;
    return false;
}

bool
embrHalPwmCreate
(
    embrHalPwmObj_t          *pObj,
    const embrHalPwmConfig_t *pCfg
)
{
    (void)pObj;
    (void)pCfg;
    return false;
}

bool
embrHalQuadTimerCreate
(
    embrHalQuadTimerObj_t          *pObj,
    const embrHalQuadTimerConfig_t *pCfg
)
{
    (void)pObj;
    (void)pCfg;
    return false;
}

bool
embrHalSpiCreate
(
    embrHalSpiObj_t          *pObj,
    const embrHalSpiConfig_t *pCfg
)
{
    (void)pObj;
    (void)pCfg;
    return false;
}

void
embrHalSpiDmaTxIrqHandler
(
    embrHalSpiObj_t *pObj
)
{
    (void)pObj;
}

void
embrHalSpiIrqHandler
(
    embrHalSpiObj_t *pObj
)
{
    (void)pObj;
}

bool
embrHalUartCreate
(
    embrHalUartObj_t          *pObj,
    const embrHalUartConfig_t *pCfg
)
{
    (void)pObj;
    (void)pCfg;
    return false;
}

void
embrHalUartIrqHandler
(
    embrHalUartObj_t *pObj
)
{
    (void)pObj;
}

bool
embrHalUsbPcdCreate
(
    embrHalUsbPcdObj_t          *pObj,
    const embrHalUsbPcdConfig_t *pCfg
)
{
    (void)pObj;
    (void)pCfg;
    return false;
}

void
embrHalUsbPcdIrqHandler
(
    embrHalUsbPcdObj_t *pObj
)
{
    (void)pObj;
}

bool
embrHalFlashCreate
(
    embrHalFlashObj_t          *pObj,
    const embrHalFlashConfig_t *pCfg
)
{
    (void)pObj;
    (void)pCfg;
    return false;
}

uint32_t
embrHalWatchdogMaxMs
(
    void
)
{
    return 0U;
}

embrHalStatus_t
embrHalWatchdogStart
(
    uint32_t timeoutMs
)
{
    (void)timeoutMs;
    return EMBR_HAL_UNSUPPORTED;
}

void
embrHalWatchdogKick
(
    void
)
{
}
