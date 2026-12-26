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

/** @brief The ports from A on; NULL where the chip has none. */
#define EMBR_HAL_STM32_GPIO_PORTS                                              \
    GPIOA, GPIOB, GPIOC, GPIOD, GPIOE, NULL, NULL, GPIOH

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

/** @brief The SPIs: EMBR_HAL_SPI_*, registers, clock, APB2, DMA request to send. */
#define EMBR_HAL_STM32_SPIS \
    {EMBR_HAL_SPI_1, SPI1, &RCC->APB2ENR, RCC_APB2ENR_SPI1EN, true,  DMA_CHANNEL_3}, \
    {EMBR_HAL_SPI_2, SPI2, &RCC->APB1ENR, RCC_APB1ENR_SPI2EN, false, DMA_CHANNEL_0}, \
    {EMBR_HAL_SPI_3, SPI3, &RCC->APB1ENR, RCC_APB1ENR_SPI3EN, false, DMA_CHANNEL_0},
/* clang-format on */

#define EMBR_HAL_STM32_UART_RX_READY USART_SR_RXNE
#define EMBR_HAL_STM32_UART_TX_READY USART_SR_TXE
#define EMBR_HAL_STM32_UART_ERRORS                                             \
    (USART_SR_ORE | USART_SR_FE | USART_SR_NE | USART_SR_PE)

/** @brief Set while the SPI still has bits to send. */
#define EMBR_HAL_STM32_SPI_BUSY (SPI_SR_BSY)

/** @brief The rest of `SPI_InitTypeDef` in this family. */
#define EMBR_HAL_STM32_SPI_INIT_MORE(pInit) (void)(pInit)

/** @brief The reset flags that mean power came on. */
#define EMBR_HAL_STM32_RESET_POWER (RCC_CSR_PORRSTF | RCC_CSR_BORRSTF)

/** @brief The external interrupts of lines 0 to 15. */
#define EMBR_HAL_STM32_EXTI_MASK    (EXTI->IMR)
#define EMBR_HAL_STM32_EXTI_RISING  (EXTI->RTSR)
#define EMBR_HAL_STM32_EXTI_FALLING (EXTI->FTSR)
#define EMBR_HAL_STM32_EXTI_PENDING (EXTI->PR)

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
