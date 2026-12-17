/**
 * @file DeviceUpdater.h
 * @ingroup embr_boot_update
 * @brief End-to-end host firmware update over serial or TCP: 1200-baud touch,
 *        finding the bootloader by the device's USB serial chip ID, running
 *        `Updater`, and waiting for the app to come back.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/boot/update/BootloaderClient.h>
#include <embr/boot/update/ByteTransport.h>
#include <embr/boot/update/Package.h>
#include <embr/boot/update/Updater.h>
#include <embr/link/serial/SerialDiscovery.h>
#include <embr/link/serial/SerialTouch.h>

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace embr::boot
{

/** @brief Where a `DeviceUpdater` run is. @since boot_update 1.3.0 */
enum class DeviceUpdateStage : std::uint8_t
{
    Touching,             /**< Asking the device's app to restart into update
                               mode (the 1200-baud touch). */
    WaitingForBootloader, /**< Waiting for the bootloader's port. */
    Updating,             /**< `Updater` runs (see
                               `DeviceUpdateProgress::update`). */
    WaitingForApp,        /**< The new firmware is starting. */
    Done,                 /**< Finished (see the result). */
};

/** @brief A progress report from `DeviceUpdater::run()`. @since boot_update 1.3.0 */
struct DeviceUpdateProgress
{
    DeviceUpdateStage stage = DeviceUpdateStage::Touching; /**< Where it is. */
    /** @brief The updater's own stage and byte counts, while `Updating`. */
    UpdateProgress update;
};

/** @brief How a `DeviceUpdater::run()` ended. @since boot_update 1.3.0 */
struct DeviceUpdateResult
{
    bool        bOk = false; /**< The device runs the new firmware. */
    std::string message;     /**< What happened, for people. */
    /** @brief The updater's result, if it ran. */
    std::optional<UpdateResult> update;
    /** @brief The device's app port afterwards, if it came back on one. */
    std::string appPort;
};

/**
 * @brief The USB serial prefixes and human-readable names a product uses to
 *        follow one device between its app and its bootloader.
 *
 * The app advertises `<appSerialPrefix><uid>` and the bootloader advertises
 * `<bootloaderSerialPrefix><uid>` for the same chip UID.
 * @since boot_update 1.3.0
 */
struct DeviceSerialIdentity
{
    /** @brief USB serial prefix in app mode (e.g. `"APP-"`). */
    std::string appSerialPrefix;
    /** @brief USB serial prefix in bootloader mode (e.g. `"BL-"`). */
    std::string bootloaderSerialPrefix;
    /** @brief Short product name for messages (default `"device"`). */
    std::string deviceLabel = "device";
    /** @brief Optional hint appended when another program holds the port. */
    std::string busyHint;
};

/** @brief What a `DeviceUpdater` works on, and how. @since boot_update 1.3.0 */
struct DeviceUpdaterConfig
{
    /** @brief Product USB serial prefixes and labels. */
    DeviceSerialIdentity identity;
    /**
     * @brief The device's port: its app's serial port, a port already in update
     *        mode, or `tcp:HOST:PORT` (a bootloader behind a socket, as in
     *        emulation: no touch, no waiting).
     */
    std::string port;
    /** @brief Port lister; empty means `embr::link::enumerateSerialPorts`. */
    std::function<std::vector<embr::link::SerialPortInfo>()> enumerator;
    /** @brief The touch; empty means `embr::link::touchSerialPort`. */
    std::function<embr::link::SerialTouchResult(const std::string &)> touch;
    /** @brief Opens the bootloader's port; empty means
     *         `StreamTransport::open()`. */
    std::function<std::unique_ptr<ByteTransport>(const std::string &)>
        openTransport;
    /** @brief How long the bootloader's port may take to appear (Windows
     *         sets a new device up the first time). */
    std::chrono::milliseconds bootloaderTimeout{std::chrono::seconds(60)};
    /** @brief How long the new firmware may take to come back. */
    std::chrono::milliseconds appTimeout{std::chrono::seconds(60)};
    /** @brief How long an appeared port may refuse to open. */
    std::chrono::milliseconds openRetryTimeout{std::chrono::seconds(5)};
    /** @brief How often ports are listed while waiting. */
    std::chrono::milliseconds pollInterval{std::chrono::milliseconds(100)};
    /** @brief Passed to `BootloaderClient` (an emulated device needs longer
     *         response timeouts). */
    ClientOptions client;
    /** @brief Passed to `Updater`. */
    UpdaterOptions updater;
};

/**
 * @brief Updates one device: touches its app's port, finds its bootloader by
 *        the same chip ID (`<appSerialPrefix><UID>` becomes
 *        `<bootloaderSerialPrefix><UID>`), runs `Updater`, then waits for the
 *        app to come back.
 *
 * The caller must have closed the device's port first. A port another process
 * holds is refused, not touched.
 * @since boot_update 1.3.0
 */
class DeviceUpdater
{
  public:
    /** @brief Progress callback, on the thread that called `run()`. */
    using ProgressCallback = std::function<void(const DeviceUpdateProgress &)>;

    /** @brief A job for @p config. */
    explicit DeviceUpdater(DeviceUpdaterConfig config);

    /** @brief Runs the update to the end; blocks for up to a few minutes. */
    DeviceUpdateResult
    run(const Package &package, const ProgressCallback &onProgress = {});

    /** @brief Whether @p info is a bootloader port (matches @p prefix). */
    static bool isBootloaderPort(
        const embr::link::SerialPortInfo &info,
        std::string_view                  bootloaderSerialPrefix
    );

    /**
     * @brief The chip ID in an app or bootloader USB serial number, or empty
     *        if @p serialNumber matches neither prefix.
     */
    static std::string deviceUid(
        std::string_view serialNumber,
        std::string_view appSerialPrefix,
        std::string_view bootloaderSerialPrefix
    );

    /**
     * @brief Picks one device port from @p ports matching @p identity,
     *        preferring an app port over one already in bootloader mode.
     */
    static std::optional<std::string> findDevicePort(
        const std::vector<embr::link::SerialPortInfo> &ports,
        const DeviceSerialIdentity                    &identity
    );

  private:
    bool resolveBootloaderPort(
        const std::function<void(DeviceUpdateProgress)> &report,
        std::string                                     &bootloaderPort,
        std::string                                     &uid,
        std::string                                     &error
    ) const;
    [[nodiscard]] std::vector<embr::link::SerialPortInfo> listPorts() const;
    std::unique_ptr<ByteTransport>
    openBootloader(const std::string &port, std::string &error) const;
    [[nodiscard]] std::optional<std::string> waitForPort(
        std::string_view          serialNumber,
        std::chrono::milliseconds timeout
    ) const;

    DeviceUpdaterConfig m_config;
};

} // namespace embr::boot
