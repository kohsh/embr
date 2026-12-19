/**
 * @file gpio.c
 * @brief RP2350 GPIO pin HAL adapter implementation (opaque handle, zero
 *        globals).
 */

/* ==== Application Includes ================================================ */
#include <embr/hal/gpio.h>

/* ==== System Includes ===================================================== */
#include <hardware/gpio.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Internal Types ====================================================== */

typedef struct rp2350Gpio
{
    uint32_t          pin;
    embrHalGpioMode_t mode;
} rp2350Gpio_t;

_Static_assert(
    sizeof(rp2350Gpio_t) <= EMBR_HAL_GPIO_STORAGE_SIZE,
    "EMBR_HAL_GPIO_STORAGE_SIZE is too small"
);
_Static_assert(
    _Alignof(rp2350Gpio_t) <= 8U,
    "rp2350Gpio_t alignment exceeds storage alignment"
);
_Static_assert(
    (offsetof(embrHalGpioObj_t, storage) % 8U) == 0U,
    "embrHalGpioObj_t.storage must be 8-byte aligned"
);

/* ==== Forward Declarations ================================================ */

static bool s_isValidFlatPin(embrHalGpioPort_t port, uint8_t pin);
static void s_applyPull(uint32_t pin, embrHalGpioPull_t pull);
static bool s_gpioRead(void *pCtx);
static void s_gpioWrite(void *pCtx, bool bHigh);

/* ==== Static Constants ==================================================== */

static const embrHalGpioOps_t rp2350GpioOps = {
    .read  = s_gpioRead,
    .write = s_gpioWrite,
};

/* ==== Public Function Implementations ===================================== */

bool
embrHalGpioCreate
(
    embrHalGpioObj_t          *pObj,
    const embrHalGpioConfig_t *pCfg
)
{
    if (pObj == NULL || pCfg == NULL ||
        !s_isValidFlatPin(pCfg->port, pCfg->pin))
    {
        return false;
    }

    const uint32_t pin = (uint32_t)pCfg->pin;
    rp2350Gpio_t  *pHw = (rp2350Gpio_t *)(void *)pObj->storage;
    pHw->pin           = pin;
    pHw->mode          = pCfg->mode;

    gpio_init(pin);
    s_applyPull(pin, pCfg->pull);

    if (pCfg->mode == EMBR_HAL_GPIO_MODE_OUTPUT_PP)
    {
        gpio_put(pin, pCfg->bInitialHigh);
        gpio_set_dir(pin, GPIO_OUT);
    }
    else if (pCfg->mode == EMBR_HAL_GPIO_MODE_OUTPUT_OD)
    {
        gpio_put(pin, false);
        gpio_set_dir(pin, pCfg->bInitialHigh ? GPIO_IN : GPIO_OUT);
    }
    else
    {
        gpio_set_dir(pin, GPIO_IN);
    }

    pObj->iface.pOps = &rp2350GpioOps;
    pObj->iface.pCtx = pHw;
    return true;
}

bool
embrHalGpioConfigureAf
(
    const embrHalGpioAfPin_t *pAf
)
{
    if (pAf == NULL || !s_isValidFlatPin(pAf->port, pAf->pin))
    {
        return false;
    }

    const uint32_t pin = (uint32_t)pAf->pin;
    gpio_set_function(pin, (gpio_function_t)pAf->alternate);
    s_applyPull(pin, pAf->pull);
    return true;
}

/* ==== Static Function Implementations ===================================== */

static bool
s_isValidFlatPin
(
    embrHalGpioPort_t port,
    uint8_t           pin
)
{
    return (port == EMBR_HAL_GPIO_PORT_FLAT) && (pin < NUM_BANK0_GPIOS);
}

static void
s_applyPull
(
    uint32_t          pin,
    embrHalGpioPull_t pull
)
{
    const bool bUp   = (pull == EMBR_HAL_GPIO_PULL_UP);
    const bool bDown = (pull == EMBR_HAL_GPIO_PULL_DOWN);
    gpio_set_pulls(pin, bUp, bDown);
}

static bool
s_gpioRead
(
    void *pCtx
)
{
    const rp2350Gpio_t *pHw = (const rp2350Gpio_t *)pCtx;
    if (pHw == NULL)
    {
        return false;
    }
    return gpio_get(pHw->pin);
}

static void
s_gpioWrite
(
    void *pCtx,
    bool  bHigh
)
{
    const rp2350Gpio_t *pHw = (const rp2350Gpio_t *)pCtx;
    if (pHw == NULL)
    {
        return;
    }
    if (pHw->mode == EMBR_HAL_GPIO_MODE_OUTPUT_OD)
    {
        gpio_put(pHw->pin, false);
        gpio_set_dir(pHw->pin, bHigh ? GPIO_IN : GPIO_OUT);
    }
    else
    {
        gpio_put(pHw->pin, bHigh);
    }
}
