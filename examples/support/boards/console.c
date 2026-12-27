/**
 * @file console.c
 * @brief The console: a UART written to by polling.
 */

/* ==== Application Includes ================================================ */
#include "console.h"

/* ==== Static Variables ==================================================== */

static embrHalUartObj_t s_uart;
static volatile bool    s_bAlone = false; /**< Nobody else runs any more. */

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
    if (s_bAlone)
    {
        (void)s_uart.iface.pOps->transmitBlocking(
            s_uart.iface.pCtx, pData, len, EMBR_HAL_WAIT_FOREVER
        );
        return;
    }
    // Tasks may share it: whoever comes last waits for all the others' lines.
    (void)embrHalUartTransmit(&s_uart.iface, pData, len, EMBR_HAL_WAIT_FOREVER);
}

void
embrExampleFatal
(
    void
)
{
    s_bAlone = true;
}
