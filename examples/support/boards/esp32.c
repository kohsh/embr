/**
 * @file esp32.c
 * @brief The Waveshare ESP32-P4-Pico and the Adafruit ESP32-S3 Feather: console
 *        on UART0, and the LED. ESP-IDF has started the clocks by the time this
 *        runs, and calls app_main() in a task.
 */

/* ==== Application Includes ================================================ */
#include "console.h"

/* ==== Library Includes ==================================================== */
#include <embr/hal/system.h>
#include <embr/hal/timebase.h>
#include <hal/wdt_hal.h>

/* ==== Constants =========================================================== */

#if defined(EMBR_EXAMPLE_BOARD_ESP32P4_PICO)
#define BOARD_LED_PIN     54U
#define BOARD_UART_TX_PIN 37U
#define BOARD_UART_RX_PIN 38U
#elif defined(EMBR_EXAMPLE_BOARD_ESP32S3_FEATHER)
#define BOARD_LED_PIN     13U
#define BOARD_UART_TX_PIN 39U
#define BOARD_UART_RX_PIN 38U
#else
#error "no such ESP32 board"
#endif

#define CONSOLE_IRQ_PRIO 6U

/* ==== Static Variables ==================================================== */

static embrHalTimebaseObj_t s_timebase;

/* ==== Forward Declarations ================================================ */

static void s_stopBootWatchdog(void);

/* ==== Function Prototypes ================================================= */

int  main(void);
void app_main(void);

/* ==== Function Implementations ============================================ */

/** @brief ESP-IDF's entry point. */
void
app_main
(
    void
)
{
    (void)main();
}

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
    static const embrHalClockConfig_t kClock = {0};
    s_stopBootWatchdog();
    embrHalTimebaseBind(&s_timebase, &kTick);
    return embrHalSystemInit() && embrHalSystemClockInit(&kClock);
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
                .port  = EMBR_HAL_GPIO_PORT_FLAT,
                .pin   = BOARD_UART_TX_PIN,
                .pull  = EMBR_HAL_GPIO_PULL_UP,
                .speed = EMBR_HAL_GPIO_SPEED_VERY_HIGH,
            },
        .pinRx =
            {
                .port  = EMBR_HAL_GPIO_PORT_FLAT,
                .pin   = BOARD_UART_RX_PIN,
                .pull  = EMBR_HAL_GPIO_PULL_UP,
                .speed = EMBR_HAL_GPIO_SPEED_VERY_HIGH,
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
        .pin   = BOARD_LED_PIN,
        .mode  = EMBR_HAL_GPIO_MODE_OUTPUT_PP,
        .pull  = EMBR_HAL_GPIO_PULL_NONE,
        .speed = EMBR_HAL_GPIO_SPEED_LOW,
    };
    *pActiveLow = false;
    return &kLed;
}

/* ==== Static Function Implementations ===================================== */

/**
 * @brief Turns off the watchdog that Embr's bootloader leaves running, to
 *        restart an app that never comes up. An app that Embr Boot updates
 *        feeds it instead (`embr::boot_app`).
 */
static void
s_stopBootWatchdog
(
    void
)
{
    wdt_hal_context_t watchdog = RWDT_HAL_CONTEXT_DEFAULT();
    wdt_hal_write_protect_disable(&watchdog);
    wdt_hal_disable(&watchdog);
    wdt_hal_write_protect_enable(&watchdog);
}
