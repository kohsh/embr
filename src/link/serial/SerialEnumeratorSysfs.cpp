/**
 * @file SerialEnumeratorSysfs.cpp
 * @brief Sysfs serial port enumeration (`<sysfs>/class/tty/` + parent USB
 *        attributes). Compiled on every platform so its tests run everywhere.
 */

/* ==== Application Includes ================================================ */
#include "SerialEnumeratorSysfs.h"

/* ==== Standard Library Includes =========================================== */
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>

namespace embr::link
{

/* ==== Forward Declarations ================================================ */

namespace
{

std::string readTrimmedSysfsFile(const std::filesystem::path &path);
uint16_t    parseHexUint16(const std::string &hex);

} // namespace

/* ==== Public Function Implementations ===================================== */

std::vector<SerialPortInfo>
enumerateSysfsSerialPorts
(
    const std::filesystem::path &sysfsRoot,
    const std::filesystem::path &devRoot
)
{
    namespace fs = std::filesystem;
    std::vector<SerialPortInfo> ports;
    std::error_code             ec;
    const fs::path              ttyRoot = sysfsRoot / "class" / "tty";
    if (!fs::exists(ttyRoot, ec))
    {
        return ports;
    }

    for (const auto &entry : fs::directory_iterator(ttyRoot, ec))
    {
        if (ec)
        {
            break;
        }
        const std::string name    = entry.path().filename().string();
        const fs::path    devLink = entry.path() / "device";
        if (!fs::exists(devLink, ec))
        {
            continue;
        }

        SerialPortInfo info;
        info.port = (devRoot / name).generic_string();

        fs::path cur = fs::canonical(devLink, ec);
        if (!ec)
        {
            for (int depth = 0; depth < 5 && cur.has_parent_path(); ++depth)
            {
                const std::string vidStr =
                    readTrimmedSysfsFile(cur / "idVendor");
                const std::string pidStr =
                    readTrimmedSysfsFile(cur / "idProduct");
                if (!vidStr.empty() && !pidStr.empty())
                {
                    info.vid = parseHexUint16(vidStr);
                    info.pid = parseHexUint16(pidStr);
                    info.manufacturer =
                        readTrimmedSysfsFile(cur / "manufacturer");
                    info.product      = readTrimmedSysfsFile(cur / "product");
                    info.serialNumber = readTrimmedSysfsFile(cur / "serial");
                    break;
                }
                cur = cur.parent_path();
            }
        }

        ports.push_back(std::move(info));
    }

    return ports;
}

/* ==== Static Function Implementations ===================================== */

namespace
{

std::string
readTrimmedSysfsFile
(
    const std::filesystem::path &path
)
{
    std::ifstream ifs(path);
    if (!ifs.is_open())
    {
        return {};
    }
    std::string line;
    std::getline(ifs, line);
    while (!line.empty() &&
           (line.back() == '\r' || line.back() == '\n' || line.back() == ' '))
    {
        line.pop_back();
    }
    return line;
}

uint16_t
parseHexUint16
(
    const std::string &hex
)
{
    unsigned int       val = 0U;
    std::istringstream iss(hex);
    iss >> std::hex >> val;
    return static_cast<uint16_t>(val & 0xFFFFU);
}

} // namespace

} // namespace embr::link
