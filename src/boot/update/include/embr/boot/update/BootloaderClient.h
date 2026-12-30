/**
 * @file BootloaderClient.h
 * @ingroup embr_boot_update
 * @brief Typed requests to a bootloader (protocol v1) over a ByteTransport.
 *
 * Each request waits for the response with its sequence number. Requests the
 * protocol makes idempotent (`GET_INFO`, `WRITE`, `FINISH`, `STATUS`,
 * `ABORT`) are retried when no response comes; `BEGIN` and `REBOOT` are not,
 * because their effects start at once.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/boot/protocol/bl_frame.h>
#include <embr/boot/protocol/bl_info.h>
#include <embr/boot/update/ByteTransport.h>

/* ==== Standard Library Includes =========================================== */
#include <array>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <vector>

namespace embr::boot
{

/** @brief No response came after every retry. @since boot_update 1.0.0 */
class ResponseTimeout : public std::runtime_error
{
  public:
    using std::runtime_error::runtime_error;
};

/**
 * @brief ClientOptions::clock stood still for ClientOptions::stillLimit while
 *        a response was awaited: whatever runs the device (an emulator) has
 *        stopped, so no answer can come.
 * @since boot_update 1.4.0
 */
class ClockStalled : public std::runtime_error
{
  public:
    using std::runtime_error::runtime_error;
};

/**
 * @brief A response that doesn't parse (too short for its command).
 * @since boot_update 1.0.0
 */
class BadResponse : public std::runtime_error
{
  public:
    using std::runtime_error::runtime_error;
};

/** @brief `GET_INFO`'s answer. @since boot_update 1.0.0 */
struct BootloaderInfo
{
    embrBootInfo_t prefix{};
    /** @brief The slot's header from the TLVs (empty if absent). */
    std::vector<uint8_t> slotHeader;
    /** @brief Key IDs the bootloader holds. */
    std::vector<uint8_t> keyIds;
    /** @brief Crash counter and last fault, if reported. */
    uint8_t  crashCount = 0;
    uint32_t lastFault  = 0;
    /** @brief Reset cause bits, if reported. */
    uint32_t resetCause = 0;
};

/** @brief `STATUS`'s answer. @since boot_update 1.0.0 */
struct BootloaderStatus
{
    embrBootState_t     state     = EMBR_BOOT_STATE_IDLE;
    embrBootOperation_t operation = EMBR_BOOT_OP_NONE;
    uint32_t            done      = 0;
    uint32_t            total     = 0;
    /** @brief The last error (#embrBootStatus_t; OK if none). */
    embrBootStatus_t lastError = EMBR_BOOT_OK;
};

/** @brief A status plus a command's extra value. @since boot_update 1.0.0 */
template <typename T> struct Reply
{
    embrBootStatus_t status = EMBR_BOOT_OK;
    T                value{};

    [[nodiscard]] bool ok() const
    {
        return status == EMBR_BOOT_OK;
    }
};

/** @brief Timeouts and retries. @since boot_update 1.0.0 */
struct ClientOptions
{
    /** @brief How long to wait for a response. */
    std::chrono::milliseconds responseTimeout{500};
    /**
     * @brief How long to wait for `FINISH` (it hashes the whole slot). At least
     *        @ref responseTimeout, whatever this says.
     */
    std::chrono::milliseconds finishTimeout{5000};
    /** @brief Attempts for idempotent requests. */
    int attempts = 5;
    /**
     * @brief The device's time, as a steadily rising time from any start;
     *        empty: only the computer's own counts (steady_clock).
     *
     * For a device whose time is not the computer's: an emulator's, which may
     * run much slower than real time, or stop. A wait for a response then
     * ends when the device has had the whole limit of its time and the
     * computer the whole limit of its own: no wait is shorter than without a
     * clock. It may throw (TransportClosed when it can't be read); the
     * request fails with that.
     * @since boot_update 1.4.0
     */
    std::function<std::chrono::microseconds()> clock;
    /**
     * @brief With @ref clock, how long, in the computer's time, the clock may
     *        stand still while an answer is awaited. Past it the request
     *        throws ClockStalled. A slow emulator's clock still moves; only one
     *        that has stopped reaches this.
     * @since boot_update 1.4.0
     */
    std::chrono::milliseconds stillLimit{std::chrono::minutes(10)};
};

/** @brief Typed requests to one bootloader. @since boot_update 1.0.0 */
class BootloaderClient
{
  public:
    explicit BootloaderClient(
        ByteTransport &transport,
        ClientOptions  options = {}
    );
    ~BootloaderClient();

    BootloaderClient(const BootloaderClient &)            = delete;
    BootloaderClient &operator=(const BootloaderClient &) = delete;

    /** @brief `GET_INFO`. @throws ResponseTimeout, BadResponse, TransportClosed */
    Reply<BootloaderInfo> getInfo();

    /** @brief `BEGIN`; the value is true when the upload resumed. */
    Reply<bool> begin(std::span<const uint8_t, 256> header, uint8_t flags);

    /** @brief `WRITE`; the value is the bytes accepted. */
    Reply<uint32_t> write(uint32_t offset, std::span<const uint8_t> data);

    /** @brief `FINISH`; the value is the policy (#EMBR_BOOT_POLICY_SIGNED, …). */
    Reply<uint8_t> finish();

    /** @brief `STATUS`. */
    Reply<BootloaderStatus> status();

    /** @brief `ABORT`. */
    embrBootStatus_t abort();

    /** @brief `REBOOT`; the device resets after answering. */
    embrBootStatus_t reboot(uint8_t mode);

    /**
     * @brief Sends any request and returns the raw response payload (status
     *        byte first). For tests and future commands.
     */
    std::vector<uint8_t> request(
        uint8_t                   command,
        std::span<const uint8_t>  payload,
        std::chrono::milliseconds timeout,
        int                       attempts
    );

    /** @brief Its options. @since boot_update 1.4.0 */
    [[nodiscard]] const ClientOptions &options() const
    {
        return m_options;
    }

    /** @brief The transport. */
    [[nodiscard]] ByteTransport &transport()
    {
        return m_transport;
    }

  private:
    struct Impl;

    /// One try's wait for its answer, in ClientOptions::clock's time.
    void awaitByClock(
        uint8_t                   command,
        std::chrono::milliseconds timeout,
        std::span<uint8_t>        buffer
    );

    ByteTransport        &m_transport;
    ClientOptions         m_options;
    std::unique_ptr<Impl> m_pImpl;
};

} // namespace embr::boot
