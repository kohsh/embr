/**
 * @file stm32f411ce_blackpill.c
 * @brief WeAct Black Pill (STM32F411CE): console on USART1 (PA9 sends, PA10 receives), LED on PC13.
 */

#include "board.h"

#include <embr/board/stm32f411ce_blackpill/board.h>
#include <embr/hal/gpio.h>
#include <embr/hal/stm32/pin.h>
#include <embr/hal/system.h>
#include <embr/hal/timebase.h>
#include <embr/hal/uart.h>

#include <string.h>

static embrHalTimebaseObj_t s_timebase;
static embrHalUartObj_t     s_console;
static embrHalGpioObj_t     s_led;

/** @brief The HAL's own millisecond tick; the kernel has another. */
void
TIM1_TRG_COM_TIM11_IRQHandler(void)
{
    embrHalTimebaseIrqHandler(&s_timebase);
}

bool
boardStart(void)
{
    static const embrHalTimebaseConfig_t kTick    = {.unit = 11U, .tickHz = 1000U};
    static const embrHalUartConfig_t     kConsole = {
            .uart     = EMBR_HAL_UART_1,
            .baudrate = 115200U,
            .pinTx    = EMBR_HAL_STM32_PIN_AF(A, 9, 7U),
            .pinRx    = EMBR_HAL_STM32_PIN_AF(A, 10, 7U),
            .irqPrio  = 6U,
    };
    static const embrHalGpioConfig_t kLed = {
        .pin          = EMBR_HAL_STM32_PIN(C, 13U),
        .mode         = EMBR_HAL_GPIO_MODE_OUTPUT_PP,
        .bInitialHigh = true, // Off
    };
    embrHalTimebaseBind(&s_timebase, &kTick);
    return embrHalSystemInit() && embrHalSystemClockInit(&embrBoardBlackPillClock) &&
           embrHalUartCreate(&s_console, &kConsole) && embrHalGpioCreate(&s_led, &kLed);
}

void
boardPrint(const char *pText)
{
    (void)embrHalUartTransmit(
        &s_console.iface, (const uint8_t *)pText, (uint16_t)strlen(pText), EMBR_HAL_WAIT_FOREVER
    );
}

void
boardLed(bool bOn)
{
    embrHalGpioWrite(&s_led.iface, !bOn);
}
