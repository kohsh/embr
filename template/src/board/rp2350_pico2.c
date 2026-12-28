/**
 * @file rp2350_pico2.c
 * @brief Raspberry Pi Pico 2, Arm or RISC-V: console on UART0 (GP0 sends, GP1 receives), LED on GP25.
 */

#include "board.h"

#include <embr/board/rp2350_pico2/board.h>
#include <embr/hal/gpio.h>
#include <embr/hal/system.h>
#include <embr/hal/timebase.h>
#include <embr/hal/uart.h>

#include <string.h>

static embrHalTimebaseObj_t s_timebase;
static embrHalUartObj_t     s_console;
static embrHalGpioObj_t     s_led;

bool
boardStart(void)
{
    static const embrHalTimebaseConfig_t kTick    = {.unit = 0U, .tickHz = 1000U};
    static const embrHalUartConfig_t     kConsole = {
            .uart     = EMBR_HAL_UART_0,
            .baudrate = 115200U,
            .pinTx    = EMBR_HAL_PIN(0U),
            .pinRx    = EMBR_HAL_PIN(1U),
            .irqPrio  = 6U,
    };
    static const embrHalGpioConfig_t kLed = {
        .pin          = EMBR_HAL_PIN(25U),
        .mode         = EMBR_HAL_GPIO_MODE_OUTPUT_PP,
        .bInitialHigh = false, // Off
    };
    embrHalTimebaseBind(&s_timebase, &kTick);
    return embrHalSystemInit() && embrHalSystemClockInit(&embrBoardPico2Clock) &&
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
    embrHalGpioWrite(&s_led.iface, bOn);
}
