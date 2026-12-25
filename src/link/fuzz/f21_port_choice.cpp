/**
 * @file f21_port_choice.cpp
 * @brief F-21 fuzzer: `scoreSerialPort()`, `findBestSerialPort()`, and
 *        `formatSerialPortInfo()`.
 */

/* ==== Library Includes ==================================================== */
#include <embr/link/serial/SerialDiscovery.h>
#include <fuzzer/FuzzedDataProvider.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace
{

using embr::link::SerialMatchCriteria;
using embr::link::SerialPortInfo;

std::string
lowerAscii
(
    const std::string &s
)
{
    std::string out;
    out.reserve(s.size());
    for (const unsigned char c : s)
    {
        out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

int
oracleScore
(
    const SerialPortInfo      &info,
    const SerialMatchCriteria &criteria
)
{
    if (info.port.empty())
    {
        return 0;
    }
    int               score = 0;
    const std::string sn    = lowerAscii(info.serialNumber);
    const std::string sp    = lowerAscii(criteria.serialPrefix);
    if (!sp.empty() && sn.starts_with(sp))
    {
        score += 45;
    }
    const std::string pr = lowerAscii(info.product);
    const std::string cp = lowerAscii(criteria.product);
    if (!cp.empty() && (pr.find(cp) != std::string::npos))
    {
        score += 35;
    }
    const std::string mf = lowerAscii(info.manufacturer);
    const std::string cm = lowerAscii(criteria.manufacturer);
    if (!cm.empty() && (mf.find(cm) != std::string::npos))
    {
        score += 20;
    }
    return score;
}

bool
equalPortInfo
(
    const SerialPortInfo &a,
    const SerialPortInfo &b
)
{
    return (a.port == b.port) && (a.vid == b.vid) && (a.pid == b.pid) &&
           (a.manufacturer == b.manufacturer) && (a.product == b.product) &&
           (a.serialNumber == b.serialNumber);
}

void
verifyFormattedPort
(
    const SerialPortInfo &info
)
{
    const std::string formatted = embr::link::formatSerialPortInfo(info);
    if (formatted.find(info.port) == std::string::npos)
    {
        std::abort();
    }
    if ((info.vid != 0U) || (info.pid != 0U))
    {
        char tag[16]{};
        std::snprintf(tag, sizeof(tag), "[%04X:%04X]", info.vid, info.pid);
        if (formatted.find(tag) == std::string::npos)
        {
            std::abort();
        }
    }
    else if (formatted.find("[non-USB]") == std::string::npos)
    {
        std::abort();
    }
}

void
verifyBestPortSelection
(
    const std::vector<SerialPortInfo>   &ports,
    const SerialMatchCriteria           &criteria,
    const std::optional<SerialPortInfo> &best
)
{
    if (!best.has_value())
    {
        for (const auto &p : ports)
        {
            if (oracleScore(p, criteria) > 0)
            {
                std::abort();
            }
        }
    }
    else
    {
        const int bestScore = oracleScore(*best, criteria);
        if (bestScore <= 0)
        {
            std::abort();
        }
        bool bFoundInList = false;
        for (const auto &p : ports)
        {
            if (equalPortInfo(p, *best))
            {
                bFoundInList = true;
            }
            const int s = oracleScore(p, criteria);
            if ((s > bestScore) || ((s == bestScore) && (p.port < best->port)))
            {
                std::abort();
            }
        }
        if (!bFoundInList)
        {
            std::abort();
        }
    }

    if (ports.size() > 1U)
    {
        std::vector<SerialPortInfo> reordered = ports;
        std::ranges::reverse(reordered);
        const auto best2 = embr::link::findBestSerialPort(reordered, criteria);
        if (best.has_value() != best2.has_value())
        {
            std::abort();
        }
        if (best.has_value() &&
            ((oracleScore(*best, criteria) != oracleScore(*best2, criteria)) ||
             (best->port != best2->port)))
        {
            std::abort();
        }
    }
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput // NOLINT(readability-identifier-naming)
    (
        const uint8_t *pData,
        size_t         size
    )
{
    FuzzedDataProvider fdp(pData, size);

    SerialMatchCriteria criteria;
    criteria.manufacturer = fdp.ConsumeRandomLengthString(32U);
    criteria.product      = fdp.ConsumeRandomLengthString(32U);
    criteria.serialPrefix = fdp.ConsumeRandomLengthString(32U);

    const auto                  n = fdp.ConsumeIntegralInRange<size_t>(0U, 12U);
    std::vector<SerialPortInfo> ports;
    ports.reserve(n);
    for (size_t i = 0U; i < n; ++i)
    {
        SerialPortInfo info;
        info.port         = fdp.ConsumeRandomLengthString(32U);
        info.vid          = fdp.ConsumeIntegral<uint16_t>();
        info.pid          = fdp.ConsumeIntegral<uint16_t>();
        info.manufacturer = fdp.ConsumeRandomLengthString(32U);
        info.product      = fdp.ConsumeRandomLengthString(32U);
        info.serialNumber = fdp.ConsumeRandomLengthString(32U);

        if (embr::link::scoreSerialPort(info, criteria) !=
            oracleScore(info, criteria))
        {
            std::abort();
        }
        verifyFormattedPort(info);
        ports.push_back(std::move(info));
    }

    const auto best = embr::link::findBestSerialPort(ports, criteria);
    verifyBestPortSelection(ports, criteria, best);
    return 0;
}
