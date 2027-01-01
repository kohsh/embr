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
    const fs::path              ttyRoot = sysfsRoot / "class" / "tty";

    // Each check has its own error code: one entry that can't be read is
    // skipped, and doesn't end the listing of the ones after it.
    std::error_code        listEc;
    fs::directory_iterator it(ttyRoot, listEc);
    for (; !listEc && it != fs::directory_iterator(); it.increment(listEc))
    {
        const fs::directory_entry &entry   = *it;
        const std::string          name    = entry.path().filename().string();
        const fs::path             devLink = entry.path() / "device";
        std::error_code            existsEc;
        if (!fs::exists(devLink, existsEc))
        {
            continue;
        }

        SerialPortInfo info;
        info.port = (devRoot / name).generic_string();

        std::error_code canonicalEc;
        fs::path        cur = fs::canonical(devLink, canonicalEc);
        if (!canonicalEc)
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
