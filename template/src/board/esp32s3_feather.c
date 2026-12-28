/**
 * @file esp32s3_feather.c
 * @brief Adafruit ESP32-S3 Feather: console on UART0 (GPIO39 sends, GPIO38 receives), LED on
 *        GPIO13. ESP-IDF has started the clocks before this runs.
 */

#include "board.h"

#include <embr/hal/gpio.h>
#include <embr/hal/system.h>
#include <embr/hal/timebase.h>
#include <embr/hal/uart.h>

#include <string.h>

static embrHalTimebaseObj_t s_timebase;
static embrHalUartObj_t     s_console;
static embrHalGpioObj_t     s_led;

int  main(int argc, char **argv);
void app_main(void);

/** @brief ESP-IDF calls this, in a task of its own. */
void
app_main(void)
{
    (void)main(0, NULL);
}

bool
boardStart(void)
{
    static const embrHalTimebaseConfig_t kTick    = {.unit = 0U, .tickHz = 1000U};
    static const embrHalUartConfig_t     kConsole = {
            .uart     = EMBR_HAL_UART_0,
            .baudrate = 115200U,
            .pinTx    = EMBR_HAL_PIN(39U),
            .pinRx    = EMBR_HAL_PIN(38U),
            .irqPrio  = 6U,
    };
    static const embrHalGpioConfig_t kLed = {
        .pin          = EMBR_HAL_PIN(13U),
        .mode         = EMBR_HAL_GPIO_MODE_OUTPUT_PP,
        .bInitialHigh = false, // Off
    };
    static const embrHalClockConfig_t kClock = {0}; // As ESP-IDF has set them
    embrHalTimebaseBind(&s_timebase, &kTick);
    return embrHalSystemInit() && embrHalSystemClockInit(&kClock) &&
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
