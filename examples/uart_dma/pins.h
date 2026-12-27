/**
 * @file pins.h
 * @brief The second UART of each board, its pins, and on STM32 its DMA streams and
 *        interrupts.
 */

#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/uart.h>

#if defined(EMBR_EXAMPLE_BOARD_STM32F411CE_BLACKPILL) ||                       \
    defined(EMBR_EXAMPLE_BOARD_STM32G474CE_WEACT)
#include <embr/hal/stm32/dma.h>
#include <embr/hal/stm32/pin.h>
#define EXAMPLE_UART        EMBR_HAL_UART_2
#define EXAMPLE_UART_PIN_TX EMBR_HAL_STM32_PIN_AF(A, 2, 7) /**< PA2 */
#define EXAMPLE_UART_PIN_RX EMBR_HAL_STM32_PIN_AF(A, 3, 7) /**< PA3 */
#elif defined(EMBR_EXAMPLE_BOARD_RP2350_PICO2_ARM) ||                          \
    defined(EMBR_EXAMPLE_BOARD_RP2350_PICO2_RISCV)
#define EXAMPLE_UART        EMBR_HAL_UART_1
#define EXAMPLE_UART_PIN_TX EMBR_HAL_PIN(8) /**< GP8 */
#define EXAMPLE_UART_PIN_RX EMBR_HAL_PIN(9) /**< GP9 */
#elif defined(EMBR_EXAMPLE_BOARD_ESP32P4_PICO)
#define EXAMPLE_UART        EMBR_HAL_UART_1
#define EXAMPLE_UART_PIN_TX EMBR_HAL_PIN(32) /**< GPIO32 */
#define EXAMPLE_UART_PIN_RX EMBR_HAL_PIN(33) /**< GPIO33 */
#elif defined(EMBR_EXAMPLE_BOARD_ESP32S3_FEATHER)
#define EXAMPLE_UART        EMBR_HAL_UART_1
#define EXAMPLE_UART_PIN_TX EMBR_HAL_PIN(17) /**< GPIO17, A1 */
#define EXAMPLE_UART_PIN_RX EMBR_HAL_PIN(18) /**< GPIO18, A0 */
#else
#error "no such board"
#endif

/** @brief The example's UART, in main.c. */
extern embrHalUartObj_t g_exampleUart;

#if defined(EMBR_EXAMPLE_BOARD_STM32F411CE_BLACKPILL)
/** @brief RM0383, table 27: USART2 is on these two and no others. */
static const embrHalStm32UartDma_t s_exampleDma = {
    .tx = {.controller = 1U, .stream = 6U},
    .rx = {.controller = 1U, .stream = 5U},
};
#define EXAMPLE_UART_BACKEND    (&s_exampleDma)
#define EXAMPLE_UART_TX_HANDLER DMA1_Stream6_IRQHandler
#define EXAMPLE_UART_RX_HANDLER DMA1_Stream5_IRQHandler
#elif defined(EMBR_EXAMPLE_BOARD_STM32G474CE_WEACT)
/** @brief Any two channels: these are 1 and 2 in the manual. */
static const embrHalStm32UartDma_t s_exampleDma = {
    .tx = {.controller = 1U, .stream = 0U},
    .rx = {.controller = 1U, .stream = 1U},
};
#define EXAMPLE_UART_BACKEND    (&s_exampleDma)
#define EXAMPLE_UART_TX_HANDLER DMA1_Channel1_IRQHandler
#define EXAMPLE_UART_RX_HANDLER DMA1_Channel2_IRQHandler
#else
#define EXAMPLE_UART_BACKEND NULL
#endif

#ifdef EXAMPLE_UART_TX_HANDLER
void USART2_IRQHandler(void);
void EXAMPLE_UART_TX_HANDLER(void);
void EXAMPLE_UART_RX_HANDLER(void);

void
USART2_IRQHandler(
    void
)
{
    embrHalUartIrqHandler(&g_exampleUart);
}

void
EXAMPLE_UART_TX_HANDLER(
    void
)
{
    embrHalUartDmaTxIrqHandler(&g_exampleUart);
}

void
EXAMPLE_UART_RX_HANDLER(
    void
)
{
    embrHalUartDmaRxIrqHandler(&g_exampleUart);
}
#endif
