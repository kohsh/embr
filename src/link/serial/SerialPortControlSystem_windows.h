/**
 * @file SerialPortControlSystem_windows.h
 * @ingroup embr_link_serial
 * @brief Private table of the Win32 comm functions
 *        `SerialPortControl_windows.cpp` calls, so that a test can replace
 *        them.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <asio.hpp>

/* ==== System Includes ===================================================== */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace embr::link
{

/**
 * @brief Every Win32 comm function the Windows port control calls. The
 *        defaults are the system's own.
 */
struct SerialPortControlSystem
{
    decltype(&::EscapeCommFunction) pEscapeCommFunction = &::EscapeCommFunction;
    decltype(&::PurgeComm)          pPurgeComm          = &::PurgeComm;
};

/**
 * @brief `applyPlatformLineSettings()` through @p system, which is only used
 *        during the call.
 */
void applyPlatformLineSettings(
    asio::serial_port             &serial,
    const SerialPortControlSystem &system
);

/**
 * @brief `deassertModemLines()` through @p system, which is only used during
 *        the call.
 */
void deassertModemLines(
    asio::serial_port             &serial,
    const SerialPortControlSystem &system
);

} // namespace embr::link
