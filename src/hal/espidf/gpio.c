/**
 * @file gpio.c
 * @brief ESP-IDF GPIO pin HAL adapter implementation (opaque handle, zero
 *        globals).
 *
 * Pins use flat GPIO numbers (#EMBR_HAL_GPIO_PORT_FLAT). For
 * embrHalGpioConfigureAf(), `alternate` is an IO_MUX function number: `0`
 * leaves the pin's routing to the peripheral driver that claims it (the GPIO
 * matrix) and only applies pull and drive strength; non-zero selects that
 * IO_MUX function directly. `speed` selects the pad drive strength
 * (`LOW` = 5 mA ... `VERY_HIGH` = 40 mA).
 */

/* ==== Application Includes ================================================ */
#include <embr/hal/gpio.h>

/* ==== System Includes ===================================================== */
#include <driver/gpio.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Internal Types ====================================================== */

typedef struct espIdfGpio
{
    gpio_num_t        pin;
    embrHalGpioMode_t mode;
} espIdfGpio_t;

_Static_assert(
    sizeof(espIdfGpio_t) <= EMBR_HAL_GPIO_STORAGE_SIZE,
    "EMBR_HAL_GPIO_STORAGE_SIZE is too small"
);
_Static_assert(
    _Alignof(espIdfGpio_t) <= 8U,
    "espIdfGpio_t alignment exceeds storage alignment"
);
_Static_assert(
    (offsetof(embrHalGpioObj_t, storage) % 8U) == 0U,
    "embrHalGpioObj_t.storage must be 8-byte aligned"
);

/* ==== Forward Declarations ================================================ */

static bool s_isValidFlatPin(embrHalGpioPort_t port, uint8_t pin);
static void s_applyPull(gpio_num_t pin, embrHalGpioPull_t pull);
static void s_applySpeed(gpio_num_t pin, embrHalGpioSpeed_t speed);
static bool s_gpioRead(void *pCtx);
static void s_gpioWrite(void *pCtx, bool bHigh);

/* ==== Static Constants ==================================================== */

static const embrHalGpioOps_t espIdfGpioOps = {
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

    const gpio_num_t pin  = (gpio_num_t)pCfg->pin;
    const bool       bOut = (pCfg->mode != EMBR_HAL_GPIO_MODE_INPUT);
    if (bOut && !GPIO_IS_VALID_OUTPUT_GPIO(pin))
    {
        return false;
    }

    espIdfGpio_t *pHw = (espIdfGpio_t *)(void *)pObj->storage;
    pHw->pin          = pin;
    pHw->mode         = pCfg->mode;

    if (gpio_reset_pin(pin) != ESP_OK)
    {
        return false;
    }
    s_applyPull(pin, pCfg->pull);

    gpio_mode_t mode = GPIO_MODE_INPUT;
    if (pCfg->mode == EMBR_HAL_GPIO_MODE_OUTPUT_PP)
    {
        mode = GPIO_MODE_INPUT_OUTPUT;
    }
    else if (pCfg->mode == EMBR_HAL_GPIO_MODE_OUTPUT_OD)
    {
        mode = GPIO_MODE_INPUT_OUTPUT_OD;
    }

    if (bOut)
    {
        /* The level is latched before the driver is enabled. */
        (void)gpio_set_level(pin, pCfg->bInitialHigh ? 1U : 0U);
        s_applySpeed(pin, pCfg->speed);
    }
    if (gpio_set_direction(pin, mode) != ESP_OK)
    {
        return false;
    }

    pObj->iface.pOps = &espIdfGpioOps;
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

    const gpio_num_t pin = (gpio_num_t)pAf->pin;
    if (pAf->alternate != 0U)
    {
        gpio_iomux_out(pAf->pin, (int)pAf->alternate, false);
    }
    s_applyPull(pin, pAf->pull);
    if (GPIO_IS_VALID_OUTPUT_GPIO(pin))
    {
        s_applySpeed(pin, pAf->speed);
    }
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
    return (port == EMBR_HAL_GPIO_PORT_FLAT) && GPIO_IS_VALID_GPIO(pin);
}

static void
s_applyPull
(
    gpio_num_t        pin,
    embrHalGpioPull_t pull
)
{
    gpio_pull_mode_t mode = GPIO_FLOATING;
    if (pull == EMBR_HAL_GPIO_PULL_UP)
    {
        mode = GPIO_PULLUP_ONLY;
    }
    else if (pull == EMBR_HAL_GPIO_PULL_DOWN)
    {
        mode = GPIO_PULLDOWN_ONLY;
    }
    (void)gpio_set_pull_mode(pin, mode);
}

static void
s_applySpeed
(
    gpio_num_t         pin,
    embrHalGpioSpeed_t speed
)
{
    gpio_drive_cap_t cap = GPIO_DRIVE_CAP_0;
    switch (speed)
    {
        case EMBR_HAL_GPIO_SPEED_MEDIUM: cap = GPIO_DRIVE_CAP_1; break;
        case EMBR_HAL_GPIO_SPEED_HIGH: cap = GPIO_DRIVE_CAP_2; break;
        case EMBR_HAL_GPIO_SPEED_VERY_HIGH: cap = GPIO_DRIVE_CAP_3; break;
        case EMBR_HAL_GPIO_SPEED_LOW:
        default: cap = GPIO_DRIVE_CAP_0; break;
    }
    (void)gpio_set_drive_capability(pin, cap);
}

static bool
s_gpioRead
(
    void *pCtx
)
{
    const espIdfGpio_t *pHw = (const espIdfGpio_t *)pCtx;
    if (pHw == NULL)
    {
        return false;
    }
    return gpio_get_level(pHw->pin) != 0;
}

static void
s_gpioWrite
(
    void *pCtx,
    bool  bHigh
)
{
    const espIdfGpio_t *pHw = (const espIdfGpio_t *)pCtx;
    if (pHw == NULL)
    {
        return;
    }
    /* Open-drain pads release the line for HIGH in hardware. */
    (void)gpio_set_level(pHw->pin, bHigh ? 1U : 0U);
}
