/**
 * @file SerialTouch.cpp
 * @brief The 1200-baud touch, over Asio with the platform's port claim.
 */

/* ==== Application Includes ================================================ */
#include <embr/link/serial/SerialTouch.h>

#include "SerialPortControl.h"

/* ==== Library Includes ==================================================== */
#include <asio.hpp>

namespace embr::link
{

/* ==== Public Function Implementations ===================================== */

SerialTouchResult
touchSerialPort
(
    const std::string &port
)
{
    constexpr unsigned kTouchBaud = 1200U;

    asio::io_context  io;
    asio::serial_port serial(io);
    asio::error_code  ec;
    serial.open(normalizeSerialPortPath(port), ec);
    if (ec)
    {
        return isSerialPortBusyError(ec) ? SerialTouchResult::Busy
                                         : SerialTouchResult::Failed;
    }
    if (!claimSerialPort(serial))
    {
        serial.close(ec);
        return SerialTouchResult::Busy;
    }
    serial.set_option(asio::serial_port_base::baud_rate(kTouchBaud), ec);
    if (!isIgnorableSerialOptionError(ec))
    {
        releaseSerialPort(serial);
        return SerialTouchResult::Failed;
    }
    deassertModemLines(serial);
    releaseSerialPort(serial);
    return SerialTouchResult::Touched;
}

const char *
serialTouchResultName
(
    SerialTouchResult result
)
{
    switch (result)
    {
        case SerialTouchResult::Touched: return "touched";
        case SerialTouchResult::Busy: return "busy";
        case SerialTouchResult::Failed:
        default: return "failed";
    }
}

} // namespace embr::link
