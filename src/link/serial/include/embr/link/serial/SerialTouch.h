/**
 * @file SerialTouch.h
 * @ingroup embr_link_serial
 * @brief The 1200-baud touch that sends a device to its bootloader.
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <cstdint>
#include <string>

namespace embr::link
{

/** @brief What `touchSerialPort()` did. @since link_serial 1.0.0 */
enum class SerialTouchResult : uint8_t
{
    Touched, /**< Opened at 1200 baud and dropped DTR. */
    Busy,    /**< Another process holds the port (a running host app). */
    Failed,  /**< The port could not be opened. */
};

/**
 * @brief Opens @p port, claims it as `SerialTransport` does (so it never
 *        touches a device another host is serving), sets 1200 baud and drops
 *        DTR, then closes it. A device that sees this resets into its
 *        bootloader.
 * @since link_serial 1.0.0
 */
SerialTouchResult touchSerialPort(const std::string &port);

/** @brief A name for @p result, for logs. @since link_serial 1.0.0 */
const char *serialTouchResultName(SerialTouchResult result);

} // namespace embr::link
