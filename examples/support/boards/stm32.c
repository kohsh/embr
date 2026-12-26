/**
 * @file stm32.c
 * @brief The Black Pill (STM32F411CE) and the WeAct STM32G474CE: console on
 *        USART1 (PA9, PA10), the on-board LED on port C.
 */

/* ==== Application Includes ================================================ */
#include "console.h"

/* ==== Library Includes ==================================================== */
#include <embr/hal/gpio_irq.h>
#include <embr/hal/stm32/pin.h>
#include <embr/hal/system.h>
#include <embr/hal/timebase.h>
#include <embr/hal/timer.h>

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
void TIM5_IRQHandler(void);
void EXTI0_IRQHandler(void);
void EXTI1_IRQHandler(void);
void EXTI2_IRQHandler(void);
void EXTI3_IRQHandler(void);
void EXTI4_IRQHandler(void);
void EXTI9_5_IRQHandler(void);
void EXTI15_10_IRQHandler(void);

/* ==== Function Implementations ============================================ */

bool
embrExampleBoardStart
(
    void
)
{
    static const embrHalTimebaseConfig_t kTick = {
        .unit   = BOARD_TICK_TIMER,
        .tickHz = 1000U,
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
        .pinTx    = EMBR_HAL_STM32_PIN_AF(A, 9, USART1_ALTERNATE),
        .pinRx    = EMBR_HAL_STM32_PIN_AF(A, 10, USART1_ALTERNATE),
        .irqPrio  = CONSOLE_IRQ_PRIO,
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
        .pin          = EMBR_HAL_STM32_PIN(C, BOARD_LED_PIN),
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

/** @brief The microsecond clock's interrupt (embrHalClockSource_t::unit 5). */
void
TIM5_IRQHandler
(
    void
)
{
    embrHalClockIrqHandler();
}

/** @brief The pins' interrupts, one for each line or group of lines. */
void
EXTI0_IRQHandler
(
    void
)
{
    embrHalGpioIrqHandler();
}

void
EXTI1_IRQHandler
(
    void
)
{
    embrHalGpioIrqHandler();
}

void
EXTI2_IRQHandler
(
    void
)
{
    embrHalGpioIrqHandler();
}

void
EXTI3_IRQHandler
(
    void
)
{
    embrHalGpioIrqHandler();
}

void
EXTI4_IRQHandler
(
    void
)
{
    embrHalGpioIrqHandler();
}

void
EXTI9_5_IRQHandler
(
    void
)
{
    embrHalGpioIrqHandler();
}

void
EXTI15_10_IRQHandler
(
    void
)
{
    embrHalGpioIrqHandler();
}
