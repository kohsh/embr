/**
 * @file computer.c
 * @brief This computer: the console is the terminal, and there is no LED.
 */

#include "board.h"

#include <stdio.h>

bool
boardStart(void)
{
    return true;
}

void
boardPrint(const char *pText)
{
    (void)fputs(pText, stdout);
    (void)fflush(stdout);
}

void
boardLed(bool bOn)
{
    (void)bOn;
}
