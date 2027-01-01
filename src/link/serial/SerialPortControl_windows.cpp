/**
 * @file SerialPortControl_windows.cpp
 * @brief Win32 serial port control (COM path normalization, DTR/RTS, purge).
 */

/* ==== Application Includes ================================================ */
#include "SerialPortControl.h"
#include "SerialPortControlSystem_windows.h"

/* ==== System Includes ===================================================== */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

/* ==== Standard Library Includes =========================================== */
#include <cctype>

namespace embr::link
{

/* ==== Public Function Implementations ===================================== */

std::string
normalizeSerialPortPath
(
    const std::string &port
)
{
    // Win32 CreateFile needs the \\.\ prefix for COM10 and above; adding it to
    // every COM port is harmless.
    if (port.size() >= 4U &&
        std::toupper(static_cast<unsigned char>(port[0])) == 'C' &&
        std::toupper(static_cast<unsigned char>(port[1])) == 'O' &&
        std::toupper(static_cast<unsigned char>(port[2])) == 'M' &&
        port.rfind("\\\\.\\", 0) != 0)
    {
        return "\\\\.\\" + port;
    }
    return port;
}

bool
isIgnorableSerialOptionError
(
    const asio::error_code &ec
)
{
    return !ec;
}

bool
isSerialPortBusyError
(
    const asio::error_code &ec
)
{
    // asio's open() passes on CreateFile's GetLastError(): a port another
    // process holds is ERROR_ACCESS_DENIED (or a sharing violation).
    if (ec.category() != asio::system_category())
    {
        return false;
    }
    const int val = ec.value();
    return (val == ERROR_ACCESS_DENIED) || (val == ERROR_SHARING_VIOLATION);
}

bool
claimSerialPort
(
    asio::serial_port &serial
)
{
    (void)serial; // CreateFile already opened it for this process alone
    return true;
}

void
releaseSerialPort
(
    asio::serial_port &serial
)
{
    asio::error_code ec;
    serial.close(ec);
}

void
applyPlatformLineSettings
(
    asio::serial_port &serial
)
{
    applyPlatformLineSettings(serial, SerialPortControlSystem{});
}

void
applyPlatformLineSettings
(
    asio::serial_port             &serial,
    const SerialPortControlSystem &system
)
{
    // Assert DTR + RTS for USB CDC Virtual COM Ports (usbser.sys) and clear
    // stale RX bytes.
    HANDLE handle = serial.native_handle();
    (void)system.pEscapeCommFunction(handle, SETDTR);
    (void)system.pEscapeCommFunction(handle, SETRTS);
    (void)system.pPurgeComm(handle, PURGE_RXCLEAR);
}

void
deassertModemLines
(
    asio::serial_port &serial
)
{
    deassertModemLines(serial, SerialPortControlSystem{});
}

void
deassertModemLines
(
    asio::serial_port             &serial,
    const SerialPortControlSystem &system
)
{
    if (!serial.is_open())
    {
        return;
    }
    HANDLE handle = serial.native_handle();
    (void)system.pEscapeCommFunction(handle, CLRDTR);
    (void)system.pEscapeCommFunction(handle, CLRRTS);
}

} // namespace embr::link
