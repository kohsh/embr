/**
 * @file PanelCli.cpp
 * @brief Command-line parsing, timed script execution and text wrapping for
 *        front-panel simulators.
 * @ingroup embr_sim_panel
 */

/* ==== Library Includes ==================================================== */
#include <embr/sim/panel/PanelCli.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace embr::sim
{

namespace
{

bool
parseUnsigned32
(
    std::string_view text,
    uint32_t        &out
)
{
    if (text.empty())
    {
        return false;
    }
    for (const char ch : text)
    {
        if (ch < '0' || ch > '9')
        {
            return false;
        }
    }
    uint32_t value = 0U;
    const auto [pEnd, ec] =
        std::from_chars(text.data(), text.data() + text.size(), value);
    if (ec != std::errc{} || pEnd != text.data() + text.size())
    {
        return false;
    }
    out = value;
    return true;
}

} // namespace

uint16_t
parsePortArg
(
    std::string_view arg,
    uint16_t         fallback
)
{
    uint32_t value = 0U;
    if (!parseUnsigned32(arg, value) || value > 65535U)
    {
        return fallback;
    }
    return static_cast<uint16_t>(value);
}

bool
parseTimedArg
(
    std::string_view arg,
    std::string     &what,
    uint32_t        &atMs,
    bool             bAllowEmpty
)
{
    const size_t at = arg.rfind('@');
    if (at == std::string_view::npos || (!bAllowEmpty && at == 0U) ||
        at + 1U >= arg.size())
    {
        return false;
    }
    uint32_t ms = 0U;
    if (!parseUnsigned32(arg.substr(at + 1U), ms))
    {
        return false;
    }
    what = std::string(arg.substr(0U, at));
    atMs = ms;
    return true;
}

bool
parsePanelSimOptions
(
    int                argc,
    const char *const *ppArgv,
    PanelSimOptions   &out,
    std::string       &error
)
{
    error.clear();
    for (int i = 1; i + 1 < argc; ++i)
    {
        const std::string_view flag(ppArgv[i]);
        const std::string_view arg(ppArgv[i + 1]);
        if (flag == "--host")
        {
            out.host = std::string(arg);
        }
        else if (flag == "--port")
        {
            out.port = parsePortArg(arg, out.port);
        }
        else if (flag == "--usb-port")
        {
            out.usbPort = parsePortArg(arg, out.usbPort);
        }
        else if (flag == "--usb-data-port")
        {
            out.usbDataPort = parsePortArg(arg, out.usbDataPort);
        }
        else if (flag == "--packages")
        {
            out.packageDir = std::filesystem::path(arg);
        }
        else if (flag == "--press" || flag == "--snapshot" ||
                 flag == "--caption")
        {
            TimedStep  step;
            const bool bCaption = (flag == "--caption");
            if (!parseTimedArg(arg, step.value, step.atMs, bCaption))
            {
                error = "Expected WHAT@MS, got " + std::string(arg);
                return false;
            }
            if (flag == "--snapshot")
            {
                step.kind = TimedStep::Kind::Snapshot;
            }
            else if (bCaption)
            {
                step.kind = TimedStep::Kind::Caption;
            }
            else
            {
                step.kind = TimedStep::Kind::Press;
            }
            out.steps.push_back(std::move(step));
        }
        else if (flag == "--quit-after")
        {
            uint32_t ms = 0U;
            if (!parseUnsigned32(arg, ms))
            {
                error = "Expected milliseconds for --quit-after, got " +
                        std::string(arg);
                return false;
            }
            out.steps.push_back(
                TimedStep{
                    .atMs  = ms,
                    .kind  = TimedStep::Kind::Quit,
                    .value = {},
                }
            );
        }
        else
        {
            continue;
        }
        ++i;
    }
    if (out.usbDataPort == 0U && out.usbPort > 0U)
    {
        out.usbDataPort = static_cast<uint16_t>(out.usbPort - 1U);
    }
    return true;
}

std::vector<TimedStep>
takeDueSteps
(
    std::vector<TimedStep> &steps,
    uint32_t                elapsedMs
)
{
    std::vector<TimedStep> due;
    for (auto it = steps.begin(); it != steps.end();)
    {
        if (elapsedMs >= it->atMs)
        {
            due.push_back(std::move(*it));
            it = steps.erase(it);
        }
        else
        {
            ++it;
        }
    }
    return due;
}

std::vector<std::string>
wrapPanelText
(
    std::string_view text,
    size_t           maxCharsPerLine,
    size_t           maxLines
)
{
    const size_t             perLine = std::max<size_t>(1U, maxCharsPerLine);
    std::vector<std::string> lines;
    size_t                   start = 0U;
    do
    {
        size_t len = std::min(perLine, text.size() - start);
        if (start + len < text.size())
        {
            const size_t space = text.rfind(' ', start + len);
            if (space != std::string_view::npos && space > start)
            {
                len = space - start;
            }
        }
        lines.emplace_back(text.substr(start, len));
        start += len;
        while (start < text.size() && text[start] == ' ')
        {
            ++start;
        }
    } while (start < text.size());

    if (maxLines > 0U && lines.size() > maxLines)
    {
        lines.resize(maxLines);
    }
    return lines;
}

} // namespace embr::sim
