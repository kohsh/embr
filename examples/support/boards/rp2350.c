/**
 * @file rp2350.c
 * @brief The Raspberry Pi Pico 2, either ISA: console on UART0 (GP0, GP1), the
 *        on-board LED on GP25.
 */

/* ==== Application Includes ================================================ */
#include "console.h"

/* ==== Library Includes ==================================================== */
#include <embr/board/rp2350_pico2/board.h>
#include <embr/hal/system.h>
#include <embr/hal/timebase.h>

/* ==== Constants =========================================================== */

#define GPIO_FUNC_UART   2U
#define CONSOLE_IRQ_PRIO 6U

/* ==== Static Variables ==================================================== */

static embrHalTimebaseObj_t s_timebase;

/* ==== Function Implementations ============================================ */

bool
embrExampleBoardStart
(
    void
)
{
    static const embrHalTimebaseConfig_t kTick = {
        .timerId = 0U,
        .tickHz  = 1000U,
    };
    embrHalTimebaseBind(&s_timebase, &kTick);
    return embrHalSystemInit() && embrHalSystemClockInit(&embrBoardPico2Clock);
}

bool
embrExampleBoardConsoleInit
(
    void
)
{
    static const embrHalUartConfig_t kConsole = {
        .uart     = EMBR_HAL_UART_0,
        .baudrate = 115200U,
        .pinTx =
            {
                .port      = EMBR_HAL_GPIO_PORT_FLAT,
                .pin       = 0U,
                .pull      = EMBR_HAL_GPIO_PULL_UP,
                .speed     = EMBR_HAL_GPIO_SPEED_VERY_HIGH,
                .alternate = GPIO_FUNC_UART,
            },
        .pinRx =
            {
                .port      = EMBR_HAL_GPIO_PORT_FLAT,
                .pin       = 1U,
                .pull      = EMBR_HAL_GPIO_PULL_UP,
                .speed     = EMBR_HAL_GPIO_SPEED_VERY_HIGH,
                .alternate = GPIO_FUNC_UART,
            },
        .irqPrio = CONSOLE_IRQ_PRIO,
    };
    return embrExampleConsoleOpen(&kConsole);
}

const embrHalGpioConfig_t *
embrExampleBoardLed
(
    bool *pActiveLow
)
{
    static const embrHalGpioConfig_t kLed = {
        .port  = EMBR_HAL_GPIO_PORT_FLAT,
        .pin   = 25U,
        .mode  = EMBR_HAL_GPIO_MODE_OUTPUT_PP,
        .pull  = EMBR_HAL_GPIO_PULL_NONE,
        .speed = EMBR_HAL_GPIO_SPEED_LOW,
    };
    *pActiveLow = false;
    return &kLed;
}
