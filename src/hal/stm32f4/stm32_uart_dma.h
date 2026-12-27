/**
 * @file stm32_uart_dma.h
 * @brief STM32F411 UART DMA request table and IDLE/register helpers (RM0383
 *        Table 27, Table 28, and §19.6).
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

/** @brief DMA channel numbers for STM32F411 USART TX and RX requests. */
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
            /* RM0383 Table 28: DMA2 Stream 7 ch 4 (TX), Stream 2/5 ch 4 (RX). */
            *pTxReq = DMA_CHANNEL_4;
            *pRxReq = DMA_CHANNEL_4;
            return true;
        case EMBR_HAL_UART_2:
            /* RM0383 Table 27: DMA1 Stream 6 ch 4 (TX), Stream 5 ch 4 (RX). */
            *pTxReq = DMA_CHANNEL_4;
            *pRxReq = DMA_CHANNEL_4;
            return true;
        case EMBR_HAL_UART_6:
            /* RM0383 Table 28: DMA2 Stream 6/7 ch 5 (TX), Stream 1/2 ch 5 (RX). */
            *pTxReq = DMA_CHANNEL_5;
            *pRxReq = DMA_CHANNEL_5;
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
    return (uint32_t)(uintptr_t)&pUart->DR;
}

/** @brief Peripheral register address for UART RX DMA reads. */
static inline uint32_t
embrHalStm32UartRxDrAddr(
    USART_TypeDef *pUart
)
{
    return (uint32_t)(uintptr_t)&pUart->DR;
}

/** @brief True if the IDLE line flag is set in status @p sr. */
static inline bool
embrHalStm32UartIsIdle(
    uint32_t sr
)
{
    return (sr & USART_SR_IDLE) != 0U;
}

/** @brief True if hardware overrun (ORE) is set in status @p sr. */
static inline bool
embrHalStm32UartIsOverrun(
    uint32_t sr
)
{
    return (sr & USART_SR_ORE) != 0U;
}

/**
 * @brief Clears IDLE and error flags on STM32F4 (RM0383 §19.6.1: read SR
 *        followed by DR).
 */
static inline void
embrHalStm32UartClearIdleAndErrors(
    USART_TypeDef *pUart
)
{
    const uint32_t sr = pUart->SR;
    (void)sr;
    const uint32_t dr = pUart->DR;
    (void)dr;
}
