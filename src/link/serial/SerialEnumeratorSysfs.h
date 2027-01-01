/**
 * @file SerialEnumeratorSysfs.h
 * @ingroup embr_link_serial
 * @brief Private Linux sysfs serial port enumeration helper, taking a sysfs
 *        root so that tests can run it against a fake directory tree on any
 *        platform.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/link/serial/SerialDiscovery.h>

/* ==== Standard Library Includes =========================================== */
#include <filesystem>
#include <vector>

namespace embr::link
{

/**
 * @brief Enumerates serial ports by walking `class/tty/` under @p sysfsRoot
 *        and reading parent USB attributes (`idVendor`, `idProduct`,
 *        `manufacturer`, `product`, `serial`), in no particular order.
 *
 * Each discovered entry's `SerialPortInfo::port` is built under @p devRoot
 * using POSIX separators (e.g. `/dev/ttyACM0`).
 *
 * @param sysfsRoot Root of the sysfs tree (on Linux, `/sys`).
 * @param devRoot   Root prefix for reported device node paths (default `/dev`).
 * @return List of discovered serial ports.
 */
std::vector<SerialPortInfo> enumerateSysfsSerialPorts(
    const std::filesystem::path &sysfsRoot,
    const std::filesystem::path &devRoot = "/dev"
);

} // namespace embr::link
