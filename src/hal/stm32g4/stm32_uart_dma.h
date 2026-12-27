/**
 * @file stm32_uart_dma.h
 * @brief STM32G474 UART DMAMUX request table and IDLE/register helpers (RM0440
 *        Table 91 and §38.8).
 */
#pragma once

/* ==== Application Includes ================================================ */
#include "stm32_family.h"

/* ==== Library Includes ==================================================== */
#include <embr/hal/uart.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

/* ==== Inline Helpers ====================================================== */

/** @brief DMAMUX request IDs for STM32G474 USART TX and RX. */
static inline bool
embrHalStm32UartDmaRequests(
    embrHalUartId_t id,
    uint32_t       *pTxReq,
    uint32_t       *pRxReq
)
{
    switch (id)
    {
        case EMBR_HAL_UART_1:
            *pTxReq = DMA_REQUEST_USART1_TX;
            *pRxReq = DMA_REQUEST_USART1_RX;
            return true;
        case EMBR_HAL_UART_2:
            *pTxReq = DMA_REQUEST_USART2_TX;
            *pRxReq = DMA_REQUEST_USART2_RX;
            return true;
        default: return false;
    }
}

/** @brief Peripheral register address for UART TX DMA writes. */
static inline uint32_t
embrHalStm32UartTxDrAddr(
    USART_TypeDef *pUart
)
{
    return (uint32_t)(uintptr_t)&pUart->TDR;
}

/** @brief Peripheral register address for UART RX DMA reads. */
static inline uint32_t
embrHalStm32UartRxDrAddr(
    USART_TypeDef *pUart
)
{
    return (uint32_t)(uintptr_t)&pUart->RDR;
}

/** @brief True if the IDLE line flag is set in status @p isr. */
static inline bool
embrHalStm32UartIsIdle(
    uint32_t isr
)
{
    return (isr & USART_ISR_IDLE) != 0U;
}

/** @brief True if hardware overrun (ORE) is set in status @p isr. */
static inline bool
embrHalStm32UartIsOverrun(
    uint32_t isr
)
{
    return (isr & USART_ISR_ORE) != 0U;
}

/** @brief Clears IDLE and error flags on STM32G4 via ICR without reading RDR. */
static inline void
embrHalStm32UartClearIdleAndErrors(
    USART_TypeDef *pUart
)
{
    pUart->ICR = USART_ICR_IDLECF | USART_ICR_ORECF | USART_ICR_FECF |
                 USART_ICR_NECF | USART_ICR_PECF;
}
