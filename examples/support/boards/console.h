/**
 * @file console.h
 * @brief The console on any board whose UART is one `embrHalUart_t`.
 */

#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/example/example.h>
#include <embr/hal/uart.h>

/* ==== Function Prototypes ================================================= */

/** @brief Opens the console on the UART that @p pCfg describes. */
bool embrExampleConsoleOpen(const embrHalUartConfig_t *pCfg);
