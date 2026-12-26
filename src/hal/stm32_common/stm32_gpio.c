/**
 * @file stm32_gpio.c
 * @brief STM32 GPIO pin HAL adapter implementation (opaque handle, zero
 *        globals).
 */

/* ==== Application Includes ================================================ */
#include "stm32_family.h"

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

static GPIO_TypeDef *s_openPort(embrHalGpioPort_t port);
static uint16_t      s_mapGpioPin(uint8_t pin);
static uint32_t      s_mapGpioMode(embrHalGpioMode_t mode);
static uint32_t      s_mapGpioPull(embrHalGpioPull_t pull);
static uint32_t      s_mapGpioSpeed(embrHalGpioSpeed_t speed);
static bool          s_gpioRead(void *pCtx);
static void          s_gpioWrite(void *pCtx, bool bHigh);

/* ==== Static Constants ==================================================== */

static const struct
{
    embrHalGpioPort_t port;
    GPIO_TypeDef     *pRegisters;
} kPorts[] = {EMBR_HAL_STM32_GPIO_PORTS};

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

    GPIO_TypeDef *pPort = s_openPort(pCfg->port);
    uint16_t      pin   = s_mapGpioPin(pCfg->pin);
    if (pPort == NULL || pin == 0U)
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

bool
embrHalGpioConfigureAf
(
    const embrHalGpioAfPin_t *pAf
)
{
    if (pAf == NULL)
    {
        return false;
    }

    GPIO_TypeDef *pPort = s_openPort(pAf->port);
    uint16_t      pin   = s_mapGpioPin(pAf->pin);
    if (pPort == NULL || pin == 0U)
    {
        return false;
    }

    GPIO_InitTypeDef gpio = {0};
    gpio.Pin              = pin;
    gpio.Mode             = GPIO_MODE_AF_PP;
    gpio.Pull             = s_mapGpioPull(pAf->pull);
    gpio.Speed            = s_mapGpioSpeed(pAf->speed);
    gpio.Alternate        = (uint32_t)pAf->alternate;
    HAL_GPIO_Init(pPort, &gpio);
    return true;
}

/* ==== Static Function Implementations ===================================== */

/** @brief The port's registers, with its clock on; NULL if there is no such port. */
static GPIO_TypeDef *
s_openPort
(
    embrHalGpioPort_t port
)
{
    for (size_t i = 0U; i < (sizeof kPorts / sizeof kPorts[0]); ++i)
    {
        if (kPorts[i].port == port)
        {
            // The ports' clocks are bits in the order of their registers.
            const uint32_t index =
                ((uint32_t)kPorts[i].pRegisters - GPIOA_BASE) /
                (GPIOB_BASE - GPIOA_BASE);
            SET_BIT(EMBR_HAL_STM32_GPIO_CLOCKS, 1UL << index);
            (void)READ_BIT(EMBR_HAL_STM32_GPIO_CLOCKS, 1UL << index);
            return kPorts[i].pRegisters;
        }
    }
    return NULL;
}

static uint16_t
s_mapGpioPin
(
    uint8_t pin
)
{
    return (pin < 16U) ? (uint16_t)(1U << pin) : 0U;
}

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
