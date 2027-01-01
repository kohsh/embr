/**
 * @file EmulatorClock.h
 * @brief The emulated time of a Renode machine, from EmbrUsbHostServer's
 *        command port: for `embr_boot_tool --emulator-clock`.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/boot/update/ByteTransport.h>

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <memory>
#include <string>

namespace embr::boot::tool
{

/**
 * @brief Asks the USB host model's command port (`tcp:HOST:PORT`) for its
 *        machine's emulated time ("time" → "time_us=N"), one connection for
 *        every question. For tests on an emulator: the waits of
 *        BootloaderClient follow it (ClientOptions::clock).
 */
class EmulatorClock
{
  public:
    /** @brief Default limit for a single time query. */
    static constexpr std::chrono::seconds kDefaultAnswerLimit{30};

    /** @throws TransportClosed when the port doesn't open */
    explicit EmulatorClock(const std::string &spec);

    /**
     * @brief Uses an existing transport and answer limit (for unit tests).
     */
    EmulatorClock(
        std::unique_ptr<ByteTransport> pPort,
        std::string                    spec,
        std::chrono::milliseconds      answerLimit = kDefaultAnswerLimit
    );

    /**
     * @brief The machine's emulated time.
     * @throws TransportClosed when the port closes, or doesn't answer within
     *         the answer limit, or answers something else: never the
     *         computer's time.
     */
    std::chrono::microseconds operator()();

  private:
    std::string                    m_spec;
    std::unique_ptr<ByteTransport> m_pPort;
    std::chrono::milliseconds      m_answerLimit{kDefaultAnswerLimit};
};

} // namespace embr::boot::tool
