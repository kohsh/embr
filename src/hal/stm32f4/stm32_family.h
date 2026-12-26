/**
 * @file stm32_family.h
 * @brief What the shared STM32 sources (`stm32_common/`) need to know about the
 *        STM32F4: its timers, UARTs and ports, and its older UART registers.
 */

#pragma once

/* ==== System Includes ===================================================== */
#include <stm32f4xx_hal.h>

/* ==== Constants =========================================================== */

/** @brief The register that turns the GPIO ports on; port A is bit 0. */
#define EMBR_HAL_STM32_GPIO_CLOCKS (RCC->AHB1ENR)

/** @brief The ports, as EMBR_HAL_GPIO_PORT_* and their registers. */
#define EMBR_HAL_STM32_GPIO_PORTS                                              \
    {EMBR_HAL_GPIO_PORT_A, GPIOA}, {EMBR_HAL_GPIO_PORT_B, GPIOB},              \
        {EMBR_HAL_GPIO_PORT_C, GPIOC}, {EMBR_HAL_GPIO_PORT_D, GPIOD},          \
        {EMBR_HAL_GPIO_PORT_E, GPIOE}, {EMBR_HAL_GPIO_PORT_H, GPIOH},

/* clang-format off */
/** @brief The timers: number, registers, clock, update interrupt, APB2, encoder, PWM. */
#define EMBR_HAL_STM32_TIMERS                                                                                   \
    { 1U, TIM1,  &RCC->APB2ENR, RCC_APB2ENR_TIM1EN,  TIM1_UP_TIM10_IRQn,      true,  true,  true},              \
    { 2U, TIM2,  &RCC->APB1ENR, RCC_APB1ENR_TIM2EN,  TIM2_IRQn,               false, true,  true},              \
    { 3U, TIM3,  &RCC->APB1ENR, RCC_APB1ENR_TIM3EN,  TIM3_IRQn,               false, true,  true},              \
    { 4U, TIM4,  &RCC->APB1ENR, RCC_APB1ENR_TIM4EN,  TIM4_IRQn,               false, true,  true},              \
    { 5U, TIM5,  &RCC->APB1ENR, RCC_APB1ENR_TIM5EN,  TIM5_IRQn,               false, true,  true},              \
    { 9U, TIM9,  &RCC->APB2ENR, RCC_APB2ENR_TIM9EN,  TIM1_BRK_TIM9_IRQn,      true,  false, true},              \
    {10U, TIM10, &RCC->APB2ENR, RCC_APB2ENR_TIM10EN, TIM1_UP_TIM10_IRQn,      true,  false, true},              \
    {11U, TIM11, &RCC->APB2ENR, RCC_APB2ENR_TIM11EN, TIM1_TRG_COM_TIM11_IRQn, true,  false, true},

/** @brief The UARTs: EMBR_HAL_UART_*, registers, clock, interrupt. */
#define EMBR_HAL_STM32_UARTS                                                              \
    {EMBR_HAL_UART_1, USART1, &RCC->APB2ENR, RCC_APB2ENR_USART1EN, USART1_IRQn},          \
    {EMBR_HAL_UART_2, USART2, &RCC->APB1ENR, RCC_APB1ENR_USART2EN, USART2_IRQn},          \
    {EMBR_HAL_UART_6, USART6, &RCC->APB2ENR, RCC_APB2ENR_USART6EN, USART6_IRQn},
/* clang-format on */

#define EMBR_HAL_STM32_UART_RX_READY USART_SR_RXNE
#define EMBR_HAL_STM32_UART_TX_READY USART_SR_TXE
#define EMBR_HAL_STM32_UART_ERRORS                                             \
    (USART_SR_ORE | USART_SR_FE | USART_SR_NE | USART_SR_PE)

/* ==== Inline Functions ==================================================== */

/** @brief The UART's status flags. */
static inline uint32_t
embrHalStm32UartStatus(
    const USART_TypeDef *pUart
)
{
    return pUart->SR;
}

/** @brief The byte received. Reading it after the status clears the errors. */
static inline uint8_t
embrHalStm32UartTake(
    USART_TypeDef *pUart
)
{
    return (uint8_t)(pUart->DR & 0xFFU);
}

/** @brief Sends @p byte. */
static inline void
embrHalStm32UartPut(
    USART_TypeDef *pUart,
    uint8_t        byte
)
{
    pUart->DR = byte;
}
