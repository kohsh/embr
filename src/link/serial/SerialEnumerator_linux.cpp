/**
 * @file SerialEnumerator_linux.cpp
 * @brief Linux serial port enumeration via sysfs (`/sys/class/tty/` + parent
 *        USB attributes).
 */

/* ==== Application Includes ================================================ */
#include "SerialEnumerator.h"
#include "SerialEnumeratorSysfs.h"

namespace embr::link
{

/* ==== Public Function Implementations ===================================== */

std::vector<SerialPortInfo>
enumeratePlatformSerialPorts()
{
    return enumerateSysfsSerialPorts("/sys");
}

} // namespace embr::link
