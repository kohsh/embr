/**
 * @file main.c
 * @brief Starts the board, the program and the kernel, in that order.
 */

#include "app.h"
#include "board/board.h"

#include <embr/os/os.h>

#include <stdlib.h>

int
main(int argc, char **argv)
{
    if (!boardStart())
    {
        for (;;)
        {
        }
    }
    boardPrint("hello\r\n");
    appStart();
    (void)embrOsKernelRun(); // Only returns on a computer, where threads run already
    // my_product 5 ends after five reports: for a test.
    appWaitForReports(argc > 1 ? (uint32_t)strtoul(argv[1], NULL, 10) : UINT32_MAX);
    return 0;
}
