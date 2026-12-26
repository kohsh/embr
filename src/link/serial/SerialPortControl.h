/**
 * @file SerialPortControl.h
 * @ingroup embr_link_serial
 * @brief Private per-platform serial port control used by `SerialTransport`.
 *
 * Exactly one implementation is compiled in, chosen by CMake:
 * `SerialPortControl_windows.cpp` (Win32 comm functions) or
 * `SerialPortControl_posix.cpp` (termios / ioctl on macOS and Linux).
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <asio.hpp>

/* ==== Standard Library Includes =========================================== */
#include <string>

namespace embr::link
{

/**
 * @brief Returns @p port in the form the OS open call expects (e.g. Windows
 *        `COM10` becomes `\\.\COM10`; POSIX paths are unchanged).
 */
std::string normalizeSerialPortPath(const std::string &port);

/**
 * @brief True when @p ec is success or an option error that virtual ports
 *        legitimately report (e.g. ENOTTY/EINVAL/ENOTSUP on POSIX PTYs).
 */
bool isIgnorableSerialOptionError(const asio::error_code &ec);

/**
 * @brief True when opening a port failed because another program claimed it.
 *        Linux says so (`EBUSY`); elsewhere claimSerialPort() finds out.
 */
bool isSerialPortBusyError(const asio::error_code &ec);

/**
 * @brief Keeps the open port to this process: on POSIX an advisory `flock`
 *        (which every Embr host tool takes, so two can't share a device)
 *        and `TIOCEXCL` (which the OS enforces for real serial devices); on
 *        Windows the port is already exclusive.
 * @return False if another process holds it.
 */
bool claimSerialPort(asio::serial_port &serial);

/**
 * @brief Undoes claimSerialPort(), and closes the port.
 *
 * Closing alone isn't enough on Linux: `TIOCEXCL` belongs to the device, not to
 * the descriptor, and stays while any other program has the port open.
 * @param serial The port; nothing happens if it isn't open.
 */
void releaseSerialPort(asio::serial_port &serial);

/**
 * @brief Applies platform line settings after the portable Asio options:
 *        raw mode (POSIX), assert DTR + RTS for USB CDC, drop stale RX bytes.
 */
void applyPlatformLineSettings(asio::serial_port &serial);

/**
 * @brief Drops DTR + RTS so a USB CDC device sees the host disconnect.
 *        No-op if @p serial isn't open.
 */
void deassertModemLines(asio::serial_port &serial);

} // namespace embr::link
