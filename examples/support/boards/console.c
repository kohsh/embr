/**
 * @file console.c
 * @brief The console: a UART written to by polling.
 */

/* ==== Application Includes ================================================ */
#include "console.h"

/* ==== Static Variables ==================================================== */

static embrHalUartObj_t s_uart;

/* ==== Function Implementations ============================================ */

bool
embrExampleConsoleOpen
(
    const embrHalUartConfig_t *pCfg
)
{
    return embrHalUartCreate(&s_uart, pCfg);
}

void
embrExampleBoardConsoleWrite
(
    const uint8_t *pData,
    uint16_t       len
)
{
    // Tasks may share it: whoever comes last waits for all the others' lines.
    (void)embrHalUartTransmit(&s_uart.iface, pData, len, EMBR_HAL_WAIT_FOREVER);
}
