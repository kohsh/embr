/**
 * @file spi_stub.c
 * @brief Host-build stub definitions for SPI RX DMA IRQ dispatch.
 */

/* ==== Application Includes ================================================ */
#include <embr/hal/spi.h>

/* ==== Public Function Implementations ===================================== */

void
embrHalSpiDmaRxIrqHandler
(
    embrHalSpiObj_t *pObj
)
{
    (void)pObj;
}
