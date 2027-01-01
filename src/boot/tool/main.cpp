/**
 * @file main.cpp
 * @brief `embr_boot_tool`: makes signing keys and firmware packages, and talks
 *        to an Embr Boot bootloader (info, update, reboot) over a serial port
 *        or a TCP socket. The test host for the bootloader's update flows.
 */

/* ==== Library Includes ==================================================== */
#include "ToolRunner.h"

/* ==== Public Function Implementations ===================================== */

/** @brief Process entry point: 0 on success, 1 on any failure. */
int
main
(
    int   argc,
    char *ppArgv[]
)
{
    return embr::boot::tool::runTool(argc, ppArgv);
}
