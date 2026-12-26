/**
 * @file console.c
 * @brief The console: a UART written to by polling.
 */

/* ==== Application Includes ================================================ */
#include "console.h"

/* ==== Constants =========================================================== */

#define CONSOLE_TIMEOUT_MS 1000U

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
    (void)embrHalUartTransmit(&s_uart.iface, pData, len, CONSOLE_TIMEOUT_MS);
}
