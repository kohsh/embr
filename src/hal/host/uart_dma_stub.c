/**
 * @file uart_dma_stub.c
 * @brief Host-build stub definitions for `embr::hal_backend` UART DMA IRQ
 *        dispatch symbols.
 */

/* ==== Application Includes ================================================ */
#include <embr/hal/uart.h>

/* ==== Public Function Implementations ===================================== */

void
embrHalUartDmaTxIrqHandler
(
    embrHalUartObj_t *pObj
)
{
    (void)pObj;
}

void
embrHalUartDmaRxIrqHandler
(
    embrHalUartObj_t *pObj
)
{
    (void)pObj;
}
