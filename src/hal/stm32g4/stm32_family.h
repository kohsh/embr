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

/** @brief The ports from A on; NULL where the chip has none. */
#define EMBR_HAL_STM32_GPIO_PORTS GPIOA, GPIOB, GPIOC, GPIOD, GPIOE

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

/** @brief The SPIs: EMBR_HAL_SPI_*, registers, clock, APB2, DMA request to send. */
#define EMBR_HAL_STM32_SPIS \
    {EMBR_HAL_SPI_1, SPI1, &RCC->APB2ENR,  RCC_APB2ENR_SPI1EN,  true,  DMA_REQUEST_SPI1_TX}, \
    {EMBR_HAL_SPI_2, SPI2, &RCC->APB1ENR1, RCC_APB1ENR1_SPI2EN, false, DMA_REQUEST_SPI2_TX}, \
    {EMBR_HAL_SPI_3, SPI3, &RCC->APB1ENR1, RCC_APB1ENR1_SPI3EN, false, DMA_REQUEST_SPI3_TX},
/* clang-format on */

#define EMBR_HAL_STM32_UART_RX_READY USART_ISR_RXNE_RXFNE
#define EMBR_HAL_STM32_UART_TX_READY USART_ISR_TXE_TXFNF
#define EMBR_HAL_STM32_UART_ERRORS                                             \
    (USART_ISR_ORE | USART_ISR_FE | USART_ISR_NE | USART_ISR_PE)

/** @brief Set while the SPI still has bits to send. */
#define EMBR_HAL_STM32_SPI_BUSY (SPI_SR_FTLVL | SPI_SR_BSY)

/** @brief The rest of `SPI_InitTypeDef` in this family. */
#define EMBR_HAL_STM32_SPI_INIT_MORE(pInit)                                    \
    do                                                                         \
    {                                                                          \
        (pInit)->CRCLength = SPI_CRC_LENGTH_DATASIZE;                          \
        (pInit)->NSSPMode  = SPI_NSS_PULSE_DISABLE;                            \
    } while (0)

/** @brief The reset flags that mean power came on. */
#define EMBR_HAL_STM32_RESET_POWER (RCC_CSR_BORRSTF)

/** @brief The external interrupts of lines 0 to 15. */
#define EMBR_HAL_STM32_EXTI_MASK    (EXTI->IMR1)
#define EMBR_HAL_STM32_EXTI_RISING  (EXTI->RTSR1)
#define EMBR_HAL_STM32_EXTI_FALLING (EXTI->FTSR1)
#define EMBR_HAL_STM32_EXTI_PENDING (EXTI->PR1)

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
