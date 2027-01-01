/**
 * @file EmulatorClock.cpp
 * @brief EmulatorClock: a Renode machine's emulated time over a TCP port.
 */

/* ==== Library Includes ==================================================== */
#include "EmulatorClock.h"

#include <embr/boot/update/StreamTransport.h>

/* ==== Standard Library Includes =========================================== */
#include <array>
#include <charconv>
#include <cstdint>
#include <span>
#include <string_view>
#include <utility>

namespace embr::boot::tool
{

/* ==== Forward Declarations ================================================ */

namespace
{

constexpr std::string_view kQuestion = "time\n";
constexpr std::string_view kAnswer   = "time_us=";

} // namespace

/* ==== Public Function Implementations ===================================== */

EmulatorClock::EmulatorClock
(
    const std::string &spec
)
: EmulatorClock(StreamTransport::open(spec), spec, kDefaultAnswerLimit)
{
}

EmulatorClock::EmulatorClock
(
    std::unique_ptr<ByteTransport> pPort,
    std::string                    spec,
    std::chrono::milliseconds      answerLimit
)
: m_spec(std::move(spec)), m_pPort(std::move(pPort)), m_answerLimit(answerLimit)
{
}

std::chrono::microseconds
EmulatorClock::operator()()
{
    m_pPort->write(
        std::span<const uint8_t>(
            reinterpret_cast<const uint8_t *>(kQuestion.data()),
            kQuestion.size()
        )
    );
    std::string             line;
    std::array<uint8_t, 64> buffer{};
    const auto deadline = std::chrono::steady_clock::now() + m_answerLimit;
    while (line.find('\n') == std::string::npos)
    {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(
            deadline - std::chrono::steady_clock::now()
        );
        if (left.count() <= 0)
        {
            throw TransportClosed(
                "the emulator's clock at " + m_spec + " doesn't answer"
            );
        }
        const size_t n = m_pPort->read(buffer, left);
        line.append(reinterpret_cast<const char *>(buffer.data()), n);
    }
    line.erase(line.find_first_of("\r\n"));
    if (!line.starts_with(kAnswer))
    {
        throw TransportClosed(
            "the emulator's clock at " + m_spec + " answered \"" + line + "\""
        );
    }
    uint64_t          us    = 0;
    const char *const first = line.data() + kAnswer.size();
    const char *const last  = line.data() + line.size();
    if (first == last || std::from_chars(first, last, us).ptr != last)
    {
        throw TransportClosed(
            "the emulator's clock at " + m_spec + " answered \"" + line + "\""
        );
    }
    return std::chrono::microseconds(static_cast<int64_t>(us));
}

} // namespace embr::boot::tool
