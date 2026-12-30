/**
 * @file AnswerTimes.h
 * @brief For tests on an emulator: how long each command's answers took, in
 *        the emulated time (`embr_boot_tool --answer-times`).
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/boot/protocol/bl_frame.h>
#include <embr/boot/update/ByteTransport.h>

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>

namespace embr::boot::tool
{

/**
 * @brief Passes everything on to another transport, and notes for each
 *        command the longest time, on @p clock, from a request's last write
 *        to its answer. Its destructor adds them to the file @p path, one
 *        line each: "command=N answers=N longest_us=N".
 */
class AnswerTimes : public ByteTransport
{
  public:
    AnswerTimes(
        ByteTransport                             &inner,
        std::function<std::chrono::microseconds()> clock,
        std::string                                path
    );
    ~AnswerTimes() override;

    AnswerTimes(const AnswerTimes &)            = delete;
    AnswerTimes &operator=(const AnswerTimes &) = delete;

    void write(std::span<const uint8_t> data) override;
    size_t
    read(std::span<uint8_t> buffer, std::chrono::milliseconds timeout) override;
    void sleep(std::chrono::milliseconds duration) override;

  private:
    struct Longest
    {
        int64_t longestUs = 0;
        int     answers   = 0;
    };

    static void onFrame(const embrBootFrame_t *pFrame, void *pUserData);

    ByteTransport                             &m_inner;
    std::function<std::chrono::microseconds()> m_clock;
    std::string                                m_path;
    embrBootDecoder_t                          m_decoder{};
    std::optional<std::chrono::microseconds>   m_sent;
    std::map<uint8_t, Longest>                 m_longest;
};

} // namespace embr::boot::tool
