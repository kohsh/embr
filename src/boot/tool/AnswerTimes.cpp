/**
 * @file AnswerTimes.cpp
 * @brief AnswerTimes: each command's longest answer, in a clock's time.
 */

/* ==== Library Includes ==================================================== */
#include "AnswerTimes.h"

#include <embr/boot/protocol/bl_protocol.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <utility>

namespace embr::boot::tool
{

/* ==== Public Function Implementations ===================================== */

AnswerTimes::AnswerTimes
(
    ByteTransport                             &inner,
    std::function<std::chrono::microseconds()> clock,
    std::string                                path
)
: m_inner(inner), m_clock(std::move(clock)), m_path(std::move(path))
{
    embrBootDecoderInit(&m_decoder);
}

AnswerTimes::~AnswerTimes()
{
    // A file that can't be written loses the times, not the tool's result.
    try
    {
        std::ofstream out(m_path, std::ios::app);
        for (const auto &[command, longest] : m_longest)
        {
            out << "command=" << static_cast<int>(command)
                << " answers=" << longest.answers
                << " longest_us=" << longest.longestUs << "\n";
        }
    }
    catch (...)
    {
        std::fputs(
            "warning: --answer-times: the file can't be written\n", stderr
        );
    }
}

void
AnswerTimes::write
(
    std::span<const uint8_t> data
)
{
    m_inner.write(data);
    m_sent = m_clock();
}

size_t
AnswerTimes::read
(
    std::span<uint8_t>        buffer,
    std::chrono::milliseconds timeout
)
{
    const size_t n = m_inner.read(buffer, timeout);
    if (n > 0)
    {
        embrBootDecoderFeed(&m_decoder, buffer.data(), n, &onFrame, this);
    }
    return n;
}

void
AnswerTimes::sleep
(
    std::chrono::milliseconds duration
)
{
    m_inner.sleep(duration);
}

/* ==== Private Function Implementations ==================================== */

void
AnswerTimes::onFrame
(
    const embrBootFrame_t *pFrame,
    void                  *pUserData
)
{
    auto &self = *static_cast<AnswerTimes *>(pUserData);
    if ((pFrame->type & EMBR_BOOT_RESPONSE_BIT) == 0U || !self.m_sent)
    {
        return;
    }
    const auto took   = (self.m_clock() - *self.m_sent).count();
    auto      &record = self.m_longest[static_cast<uint8_t>(
        pFrame->type & ~EMBR_BOOT_RESPONSE_BIT
    )];
    record.longestUs  = std::max<int64_t>(record.longestUs, took);
    ++record.answers;
    self.m_sent.reset();
}

} // namespace embr::boot::tool
