/**
 * @file stm32_gpio.c
 * @brief STM32 GPIO pin HAL adapter implementation (opaque handle, zero
 *        globals).
 */

/* ==== Application Includes ================================================ */
#include "stm32_pin.h"

#include <embr/hal/gpio.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Internal Types ====================================================== */

typedef struct stm32Gpio
{
    GPIO_TypeDef *pPort;
    uint16_t      pin;
} stm32Gpio_t;

_Static_assert(
    sizeof(stm32Gpio_t) <= EMBR_HAL_GPIO_STORAGE_SIZE,
    "EMBR_HAL_GPIO_STORAGE_SIZE is too small"
);
_Static_assert(
    _Alignof(stm32Gpio_t) <= 8U,
    "stm32Gpio_t alignment exceeds storage alignment"
);
_Static_assert(
    (offsetof(embrHalGpioObj_t, storage) % 8U) == 0U,
    "embrHalGpioObj_t.storage must be 8-byte aligned"
);

/* ==== Forward Declarations ================================================ */

static uint32_t s_mapGpioMode(embrHalGpioMode_t mode);
static uint32_t s_mapGpioPull(embrHalGpioPull_t pull);
static uint32_t s_mapGpioSpeed(embrHalGpioSpeed_t speed);
static bool     s_gpioRead(void *pCtx);
static void     s_gpioWrite(void *pCtx, bool bHigh);

/* ==== Static Constants ==================================================== */

static const embrHalGpioOps_t stm32GpioOps = {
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
    if (pObj == NULL || pCfg == NULL)
    {
        return false;
    }

    uint16_t      pin   = 0U;
    GPIO_TypeDef *pPort = embrHalStm32PinOpen(pCfg->pin, &pin);
    if (pPort == NULL)
    {
        return false;
    }

    stm32Gpio_t *pHw = (stm32Gpio_t *)(void *)pObj->storage;
    pHw->pPort       = pPort;
    pHw->pin         = pin;

    if (pCfg->mode == EMBR_HAL_GPIO_MODE_OUTPUT_PP ||
        pCfg->mode == EMBR_HAL_GPIO_MODE_OUTPUT_OD)
    {
        HAL_GPIO_WritePin(
            pPort, pin, pCfg->bInitialHigh ? GPIO_PIN_SET : GPIO_PIN_RESET
        );
    }

    GPIO_InitTypeDef gpio = {0};
    gpio.Pin              = pin;
    gpio.Mode             = s_mapGpioMode(pCfg->mode);
    gpio.Pull             = s_mapGpioPull(pCfg->pull);
    gpio.Speed            = s_mapGpioSpeed(pCfg->speed);
    HAL_GPIO_Init(pPort, &gpio);

    pObj->iface.pOps = &stm32GpioOps;
    pObj->iface.pCtx = pHw;
    return true;
}

GPIO_TypeDef *
embrHalStm32PinOpen
(
    embrHalPin_t pin,
    uint16_t    *pMask
)
{
    static GPIO_TypeDef *const kPorts[] = {EMBR_HAL_STM32_GPIO_PORTS};

    const uint8_t port   = embrHalPinPort(pin);
    const uint8_t number = embrHalPinNumber(pin);
    if (!embrHalPinIsWired(pin) || number > 15U ||
        port >= (sizeof kPorts / sizeof kPorts[0]) || kPorts[port] == NULL)
    {
        return NULL;
    }
    // Port A's clock is bit 0, port B's bit 1, and so on.
    SET_BIT(EMBR_HAL_STM32_GPIO_CLOCKS, 1UL << port);
    (void)READ_BIT(EMBR_HAL_STM32_GPIO_CLOCKS, 1UL << port);
    *pMask = (uint16_t)(1U << number);
    return kPorts[port];
}

bool
embrHalStm32PinRoute
(
    embrHalPin_t       pin,
    embrHalGpioPull_t  pull,
    embrHalGpioSpeed_t speed
)
{
    uint16_t      mask  = 0U;
    GPIO_TypeDef *pPort = embrHalStm32PinOpen(pin, &mask);
    if (pPort == NULL)
    {
        return false;
    }
    GPIO_InitTypeDef gpio = {0};
    gpio.Pin              = mask;
    gpio.Mode             = GPIO_MODE_AF_PP;
    gpio.Pull             = s_mapGpioPull(pull);
    gpio.Speed            = s_mapGpioSpeed(speed);
    gpio.Alternate        = embrHalPinFunction(pin);
    HAL_GPIO_Init(pPort, &gpio);
    return true;
}

uint32_t
embrHalStm32GpioLine
(
    const embrHalGpioObj_t *pObj,
    uint32_t               *pPort
)
{
    const stm32Gpio_t *pHw = (const stm32Gpio_t *)(const void *)pObj->storage;
    // The ports' registers follow each other.
    *pPort = (uint32_t)(((uintptr_t)pHw->pPort - GPIOA_BASE) /
                        (GPIOB_BASE - GPIOA_BASE));
    return POSITION_VAL(pHw->pin);
}

/* ==== Static Function Implementations ===================================== */

static uint32_t
s_mapGpioMode
(
    embrHalGpioMode_t mode
)
{
    switch (mode)
    {
        case EMBR_HAL_GPIO_MODE_INPUT: return GPIO_MODE_INPUT;
        case EMBR_HAL_GPIO_MODE_OUTPUT_PP: return GPIO_MODE_OUTPUT_PP;
        case EMBR_HAL_GPIO_MODE_OUTPUT_OD: return GPIO_MODE_OUTPUT_OD;
        default: return GPIO_MODE_INPUT;
    }
}

static uint32_t
s_mapGpioPull
(
    embrHalGpioPull_t pull
)
{
    switch (pull)
    {
        case EMBR_HAL_GPIO_PULL_NONE: return GPIO_NOPULL;
        case EMBR_HAL_GPIO_PULL_UP: return GPIO_PULLUP;
        case EMBR_HAL_GPIO_PULL_DOWN: return GPIO_PULLDOWN;
        default: return GPIO_NOPULL;
    }
}

static uint32_t
s_mapGpioSpeed
(
    embrHalGpioSpeed_t speed
)
{
    switch (speed)
    {
        case EMBR_HAL_GPIO_SPEED_LOW: return GPIO_SPEED_FREQ_LOW;
        case EMBR_HAL_GPIO_SPEED_MEDIUM: return GPIO_SPEED_FREQ_MEDIUM;
        case EMBR_HAL_GPIO_SPEED_HIGH: return GPIO_SPEED_FREQ_HIGH;
        case EMBR_HAL_GPIO_SPEED_VERY_HIGH: return GPIO_SPEED_FREQ_VERY_HIGH;
        default: return GPIO_SPEED_FREQ_LOW;
    }
}

static bool
s_gpioRead
(
    void *pCtx
)
{
    const stm32Gpio_t *pHw = (const stm32Gpio_t *)pCtx;
    if (pHw == NULL || pHw->pPort == NULL)
    {
        return false;
    }
    return HAL_GPIO_ReadPin(pHw->pPort, pHw->pin) == GPIO_PIN_SET;
}

static void
s_gpioWrite
(
    void *pCtx,
    bool  bHigh
)
{
    const stm32Gpio_t *pHw = (const stm32Gpio_t *)pCtx;
    if (pHw == NULL || pHw->pPort == NULL)
    {
        return;
    }
    HAL_GPIO_WritePin(
        pHw->pPort, pHw->pin, bHigh ? GPIO_PIN_SET : GPIO_PIN_RESET
    );
}
