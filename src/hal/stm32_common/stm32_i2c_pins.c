/**
 * @file stm32_i2c_pins.c
 * @brief Shared STM32 I2C bus recovery (up to nine SCL pulses if SDA is low)
 *        and AF_OD pin routing.
 */

/* ==== Application Includes ================================================ */
#include "stm32_i2c_pins.h"
#include "stm32_pin.h"

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Constants =========================================================== */

#define STM32_I2C_RECOVER_PULSES (9U)

/* ==== Forward Declarations ================================================ */

static void s_delayHalfCycle(void);

/* ==== Public Function Implementations ===================================== */

bool
embrHalStm32I2cPreparePins
(
    embrHalPin_t pinScl,
    embrHalPin_t pinSda,
    bool         bPullUps
)
{
    uint16_t      sclMask  = 0U;
    uint16_t      sdaMask  = 0U;
    GPIO_TypeDef *pSclPort = embrHalStm32PinOpen(pinScl, &sclMask);
    GPIO_TypeDef *pSdaPort = embrHalStm32PinOpen(pinSda, &sdaMask);
    if (pSclPort == NULL || pSdaPort == NULL)
    {
        return false;
    }

    const uint32_t pull = bPullUps ? GPIO_PULLUP : GPIO_NOPULL;

    // Release both lines high as open-drain outputs to inspect SDA.
    HAL_GPIO_WritePin(pSclPort, sclMask, GPIO_PIN_SET);
    HAL_GPIO_WritePin(pSdaPort, sdaMask, GPIO_PIN_SET);

    GPIO_InitTypeDef gpio = {0};
    gpio.Mode             = GPIO_MODE_OUTPUT_OD;
    gpio.Pull             = pull;
    gpio.Speed            = GPIO_SPEED_FREQ_HIGH;

    gpio.Pin = sclMask;
    HAL_GPIO_Init(pSclPort, &gpio);
    gpio.Pin = sdaMask;
    HAL_GPIO_Init(pSdaPort, &gpio);

    s_delayHalfCycle();

    // UM10204 §3.1.16: if a target holds SDA low, pulse SCL up to 9 times.
    if (HAL_GPIO_ReadPin(pSdaPort, sdaMask) == GPIO_PIN_RESET)
    {
        for (uint32_t i = 0U; i < STM32_I2C_RECOVER_PULSES; ++i)
        {
            HAL_GPIO_WritePin(pSclPort, sclMask, GPIO_PIN_RESET);
            s_delayHalfCycle();
            HAL_GPIO_WritePin(pSclPort, sclMask, GPIO_PIN_SET);
            s_delayHalfCycle();
            if (HAL_GPIO_ReadPin(pSdaPort, sdaMask) == GPIO_PIN_SET)
            {
                break;
            }
        }
        // Emit STOP: SDA low while SCL low, release SCL high, then SDA high.
        HAL_GPIO_WritePin(pSclPort, sclMask, GPIO_PIN_RESET);
        s_delayHalfCycle();
        HAL_GPIO_WritePin(pSdaPort, sdaMask, GPIO_PIN_RESET);
        s_delayHalfCycle();
        HAL_GPIO_WritePin(pSclPort, sclMask, GPIO_PIN_SET);
        s_delayHalfCycle();
        HAL_GPIO_WritePin(pSdaPort, sdaMask, GPIO_PIN_SET);
        s_delayHalfCycle();
    }

    // Route both pins to the I2C peripheral as open-drain alternate functions.
    gpio.Mode      = GPIO_MODE_AF_OD;
    gpio.Pull      = pull;
    gpio.Speed     = GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.Pin       = sclMask;
    gpio.Alternate = embrHalPinFunction(pinScl);
    HAL_GPIO_Init(pSclPort, &gpio);

    gpio.Pin       = sdaMask;
    gpio.Alternate = embrHalPinFunction(pinSda);
    HAL_GPIO_Init(pSdaPort, &gpio);

    return true;
}

/* ==== Static Function Implementations ===================================== */

static void
s_delayHalfCycle
(
    void
)
{
    // Roughly 5 us at <= 170 MHz (about 100 kHz recovery clock).
    for (volatile uint32_t n = 0U; n < 200U; ++n)
    {
        __NOP();
    }
}
