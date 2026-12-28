/**
 * @file board.h
 * @brief What the program wants of a board. One file here for each says how.
 */

#pragma once

#include <stdbool.h>

/** @brief Starts the clocks, the console (115200 baud) and the LED. False if it can't. */
bool boardStart(void);

/** @brief Writes @p pText to the console. From a task, or before the kernel runs. */
void boardPrint(const char *pText);

/** @brief Lights the LED, or turns it off. */
void boardLed(bool bOn);
