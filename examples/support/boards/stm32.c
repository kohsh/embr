/**
 * @file stm32.c
 * @brief The Black Pill (STM32F411CE) and the WeAct STM32G474CE: console on
 *        USART1 (PA9, PA10), the on-board LED on port C.
 */

/* ==== Application Includes ================================================ */
#include "console.h"

/* ==== Library Includes ==================================================== */
#include <embr/hal/system.h>
#include <embr/hal/timebase.h>

/* ==== Constants =========================================================== */

#if defined(EMBR_EXAMPLE_BOARD_STM32F411CE_BLACKPILL)
#include <embr/board/stm32f411ce_blackpill/board.h>
#define BOARD_CLOCK            embrBoardBlackPillClock
#define BOARD_TICK_TIMER       11U
#define BOARD_TICK_IRQ_HANDLER TIM1_TRG_COM_TIM11_IRQHandler
#define BOARD_LED_PIN          13U
#define BOARD_LED_ACTIVE_LOW   true
#elif defined(EMBR_EXAMPLE_BOARD_STM32G474CE_WEACT)
#include <embr/board/stm32g474ce_weact/board.h>
#define BOARD_CLOCK            embrBoardWeActG474Clock
#define BOARD_TICK_TIMER       6U
#define BOARD_TICK_IRQ_HANDLER TIM6_DAC_IRQHandler
#define BOARD_LED_PIN          6U
#define BOARD_LED_ACTIVE_LOW   false
#else
#error "no such STM32 board"
#endif

#define USART1_ALTERNATE 7U
#define CONSOLE_IRQ_PRIO 6U

/* ==== Static Variables ==================================================== */

static embrHalTimebaseObj_t s_timebase;

/* ==== Function Prototypes ================================================= */

void BOARD_TICK_IRQ_HANDLER(void);

/* ==== Function Implementations ============================================ */

bool
embrExampleBoardStart
(
    void
)
{
    static const embrHalTimebaseConfig_t kTick = {
        .timerId = BOARD_TICK_TIMER,
        .tickHz  = 1000U,
    };
    embrHalTimebaseBind(&s_timebase, &kTick);
    return embrHalSystemInit() && embrHalSystemClockInit(&BOARD_CLOCK);
}

bool
embrExampleBoardConsoleInit
(
    void
)
{
    static const embrHalUartConfig_t kConsole = {
        .uart     = EMBR_HAL_UART_1,
        .baudrate = 115200U,
        .pinTx =
            {
                .port      = EMBR_HAL_GPIO_PORT_A,
                .pin       = 9U,
                .pull      = EMBR_HAL_GPIO_PULL_UP,
                .speed     = EMBR_HAL_GPIO_SPEED_VERY_HIGH,
                .alternate = USART1_ALTERNATE,
            },
        .pinRx =
            {
                .port      = EMBR_HAL_GPIO_PORT_A,
                .pin       = 10U,
                .pull      = EMBR_HAL_GPIO_PULL_UP,
                .speed     = EMBR_HAL_GPIO_SPEED_VERY_HIGH,
                .alternate = USART1_ALTERNATE,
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
        .port         = EMBR_HAL_GPIO_PORT_C,
        .pin          = BOARD_LED_PIN,
        .mode         = EMBR_HAL_GPIO_MODE_OUTPUT_PP,
        .pull         = EMBR_HAL_GPIO_PULL_NONE,
        .speed        = EMBR_HAL_GPIO_SPEED_LOW,
        .bInitialHigh = BOARD_LED_ACTIVE_LOW,
    };
    *pActiveLow = BOARD_LED_ACTIVE_LOW;
    return &kLed;
}

/** @brief The tick's interrupt. */
void
BOARD_TICK_IRQ_HANDLER
(
    void
)
{
    embrHalTimebaseIrqHandler(&s_timebase);
}
