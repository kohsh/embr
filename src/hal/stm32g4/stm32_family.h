/**
 * @file stm32_family.h
 * @brief What the shared STM32 sources (`stm32_common/`) need to know about the
 *        STM32G4: its timers, UARTs and ports, and its newer UART registers.
 */

#pragma once

/* ==== System Includes ===================================================== */
#include <stm32g4xx_hal.h>

/* ==== Constants =========================================================== */

/** @brief The register that turns the GPIO ports on; port A is bit 0. */
#define EMBR_HAL_STM32_GPIO_CLOCKS (RCC->AHB2ENR)

/** @brief The ports, as EMBR_HAL_GPIO_PORT_* and their registers. */
#define EMBR_HAL_STM32_GPIO_PORTS                                              \
    {EMBR_HAL_GPIO_PORT_A, GPIOA}, {EMBR_HAL_GPIO_PORT_B, GPIOB},              \
        {EMBR_HAL_GPIO_PORT_C, GPIOC}, {EMBR_HAL_GPIO_PORT_D, GPIOD},          \
        {EMBR_HAL_GPIO_PORT_E, GPIOE},

/* clang-format off */
/** @brief The timers: number, registers, clock, update interrupt, APB2, encoder, PWM. */
#define EMBR_HAL_STM32_TIMERS                                                                                   \
    { 1U, TIM1,  &RCC->APB2ENR,  RCC_APB2ENR_TIM1EN,   TIM1_UP_TIM16_IRQn,      true,  true,  true},            \
    { 2U, TIM2,  &RCC->APB1ENR1, RCC_APB1ENR1_TIM2EN,  TIM2_IRQn,               false, true,  true},            \
    { 3U, TIM3,  &RCC->APB1ENR1, RCC_APB1ENR1_TIM3EN,  TIM3_IRQn,               false, true,  true},            \
    { 4U, TIM4,  &RCC->APB1ENR1, RCC_APB1ENR1_TIM4EN,  TIM4_IRQn,               false, true,  true},            \
    { 5U, TIM5,  &RCC->APB1ENR1, RCC_APB1ENR1_TIM5EN,  TIM5_IRQn,               false, true,  true},            \
    { 6U, TIM6,  &RCC->APB1ENR1, RCC_APB1ENR1_TIM6EN,  TIM6_DAC_IRQn,           false, false, false},           \
    { 7U, TIM7,  &RCC->APB1ENR1, RCC_APB1ENR1_TIM7EN,  TIM7_DAC_IRQn,           false, false, false},           \
    { 8U, TIM8,  &RCC->APB2ENR,  RCC_APB2ENR_TIM8EN,   TIM8_UP_IRQn,            true,  true,  true},            \
    {15U, TIM15, &RCC->APB2ENR,  RCC_APB2ENR_TIM15EN,  TIM1_BRK_TIM15_IRQn,     true,  false, true},            \
    {16U, TIM16, &RCC->APB2ENR,  RCC_APB2ENR_TIM16EN,  TIM1_UP_TIM16_IRQn,      true,  false, true},            \
    {17U, TIM17, &RCC->APB2ENR,  RCC_APB2ENR_TIM17EN,  TIM1_TRG_COM_TIM17_IRQn, true,  false, true},

/** @brief The UARTs: EMBR_HAL_UART_*, registers, clock, interrupt. */
#define EMBR_HAL_STM32_UARTS                                                              \
    {EMBR_HAL_UART_1, USART1, &RCC->APB2ENR,  RCC_APB2ENR_USART1EN,  USART1_IRQn},        \
    {EMBR_HAL_UART_2, USART2, &RCC->APB1ENR1, RCC_APB1ENR1_USART2EN, USART2_IRQn},
/* clang-format on */

#define EMBR_HAL_STM32_UART_RX_READY USART_ISR_RXNE_RXFNE
#define EMBR_HAL_STM32_UART_TX_READY USART_ISR_TXE_TXFNF
#define EMBR_HAL_STM32_UART_ERRORS                                             \
    (USART_ISR_ORE | USART_ISR_FE | USART_ISR_NE | USART_ISR_PE)

/* ==== Inline Functions ==================================================== */

/** @brief The UART's status flags. */
static inline uint32_t
embrHalStm32UartStatus(
    const USART_TypeDef *pUart
)
{
    return pUart->ISR;
}

/** @brief The byte received; clears the errors with it. */
static inline uint8_t
embrHalStm32UartTake(
    USART_TypeDef *pUart
)
{
    const uint8_t byte = (uint8_t)(pUart->RDR & 0xFFU);
    pUart->ICR =
        USART_ICR_ORECF | USART_ICR_FECF | USART_ICR_NECF | USART_ICR_PECF;
    return byte;
}

/** @brief Sends @p byte. */
static inline void
embrHalStm32UartPut(
    USART_TypeDef *pUart,
    uint8_t        byte
)
{
    pUart->TDR = byte;
}
