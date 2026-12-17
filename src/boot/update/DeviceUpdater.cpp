/**
 * @file DeviceUpdater.cpp
 * @brief End-to-end device firmware update: touch, bootloader, `Updater`, and
 *        the app's return.
 */

/* ==== Application Includes ================================================ */
#include <embr/boot/update/DeviceUpdater.h>

/* ==== Library Includes ==================================================== */
#include <embr/boot/update/StreamTransport.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <exception>
#include <string_view>
#include <thread>
#include <utility>

namespace embr::boot
{

/* ==== Forward Declarations ================================================ */

namespace
{

DeviceUpdateResult failed(std::string message);

} // namespace

/* ==== Public Function Implementations ===================================== */

DeviceUpdater::DeviceUpdater
(
    DeviceUpdaterConfig config
)
: m_config(std::move(config))
{
    if (m_config.identity.deviceLabel.empty())
    {
        m_config.identity.deviceLabel = "device";
    }
    if (!m_config.enumerator)
    {
        m_config.enumerator = embr::link::enumerateSerialPorts;
    }
    if (!m_config.touch)
    {
        m_config.touch = embr::link::touchSerialPort;
    }
    if (!m_config.openTransport)
    {
        m_config.openTransport =
            [](const std::string &spec) -> std::unique_ptr<ByteTransport>
        {
            return StreamTransport::open(spec);
        };
    }
}

DeviceUpdateResult
DeviceUpdater::run
(
    const Package          &package,
    const ProgressCallback &onProgress
)
{
    const auto report = [&onProgress](DeviceUpdateProgress progress)
    {
        if (onProgress)
        {
            onProgress(progress);
        }
    };

    std::string bootloaderPort;
    std::string uid;
    std::string resolveError;
    if (!resolveBootloaderPort(report, bootloaderPort, uid, resolveError))
    {
        return failed(std::move(resolveError));
    }

    std::string openError;
    auto        pTransport = openBootloader(bootloaderPort, openError);
    if (!pTransport)
    {
        std::string message  = "Could not open the bootloader's port ";
        message             += bootloaderPort;
        message             += ": ";
        message             += openError;
        return failed(std::move(message));
    }

    DeviceUpdateResult result;
    {
        BootloaderClient client(*pTransport, m_config.client);
        Updater          updater(client, m_config.updater);
        result.update = updater.run(
            package,
            [&report](const UpdateProgress &progress)
            {
                report(
                    {.stage = DeviceUpdateStage::Updating, .update = progress}
                );
            }
        );
    }
    pTransport.reset();
    if (!result.update->ok())
    {
        result.message =
            std::string("The update failed (") +
            Updater::errorName(result.update->error) + ")" +
            (result.update->message.empty() ? ""
                                            : ": " + result.update->message);
        return result;
    }

    if (m_config.updater.bReboot && !uid.empty() &&
        !m_config.identity.appSerialPrefix.empty())
    {
        report({.stage = DeviceUpdateStage::WaitingForApp, .update = {}});
        const auto appPort = waitForPort(
            m_config.identity.appSerialPrefix + uid, m_config.appTimeout
        );
        if (!appPort)
        {
            result.message =
                "The firmware was written, but the " +
                m_config.identity.deviceLabel +
                " did not come back; it will return to its old firmware "
                "if the new one fails to start";
            return result;
        }
        result.appPort = *appPort;
    }

    report({.stage = DeviceUpdateStage::Done, .update = {}});
    result.bOk     = true;
    result.message = "Updated to " + package.versionString();
    return result;
}

bool
DeviceUpdater::isBootloaderPort
(
    const embr::link::SerialPortInfo &info,
    std::string_view                  bootloaderSerialPrefix
)
{
    return !bootloaderSerialPrefix.empty() &&
           info.serialNumber.starts_with(bootloaderSerialPrefix);
}

std::string
DeviceUpdater::deviceUid
(
    std::string_view serialNumber,
    std::string_view appSerialPrefix,
    std::string_view bootloaderSerialPrefix
)
{
    for (const std::string_view prefix :
         {appSerialPrefix, bootloaderSerialPrefix})
    {
        if (!prefix.empty() && serialNumber.starts_with(prefix) &&
            (serialNumber.size() > prefix.size()))
        {
            return std::string(serialNumber.substr(prefix.size()));
        }
    }
    return {};
}

std::optional<std::string>
DeviceUpdater::findDevicePort
(
    const std::vector<embr::link::SerialPortInfo> &ports,
    const DeviceSerialIdentity                    &identity
)
{
    // Prefer a device running its app; else one already in update mode.
    for (const bool bBootloader : {false, true})
    {
        for (const auto &info : ports)
        {
            if (!deviceUid(
                     info.serialNumber, identity.appSerialPrefix,
                     identity.bootloaderSerialPrefix
                )
                     .empty() &&
                (isBootloaderPort(info, identity.bootloaderSerialPrefix) ==
                 bBootloader))
            {
                return info.port;
            }
        }
    }
    return std::nullopt;
}

/* ==== Private Function Implementations ==================================== */

bool
DeviceUpdater::resolveBootloaderPort
(
    const std::function<void(DeviceUpdateProgress)> &report,
    std::string                                     &bootloaderPort,
    std::string                                     &uid,
    std::string                                     &error
) const
{
    // A tcp: bootloader needs neither touch nor search.
    if (std::string_view(m_config.port).starts_with("tcp:"))
    {
        bootloaderPort = m_config.port;
        return true;
    }

    const auto &id    = m_config.identity;
    const auto  ports = listPorts();
    const auto  it    = std::ranges::find_if(
        ports, [this](const embr::link::SerialPortInfo &info)
        { return info.port == m_config.port; }
    );
    if (it != ports.end())
    {
        uid = deviceUid(
            it->serialNumber, id.appSerialPrefix, id.bootloaderSerialPrefix
        );
        if (isBootloaderPort(*it, id.bootloaderSerialPrefix))
        {
            bootloaderPort = it->port; // already in update mode
            return true;
        }
    }

    if (uid.empty())
    {
        error = m_config.port + " isn't a " + id.deviceLabel + " (no " +
                id.appSerialPrefix +
                " USB serial), so its bootloader can't be found after the "
                "restart";
        return false;
    }

    report({.stage = DeviceUpdateStage::Touching, .update = {}});
    using embr::link::SerialTouchResult;
    const SerialTouchResult touched = m_config.touch(m_config.port);
    if (touched == SerialTouchResult::Busy)
    {
        error = m_config.port + " is in use by another program" +
                (id.busyHint.empty() ? "" : ": " + id.busyHint);
        return false;
    }
    if (touched != SerialTouchResult::Touched)
    {
        error = "Could not open " + m_config.port;
        return false;
    }

    report({.stage = DeviceUpdateStage::WaitingForBootloader, .update = {}});
    const auto found = waitForPort(
        id.bootloaderSerialPrefix + uid, m_config.bootloaderTimeout
    );
    if (!found)
    {
        error = "The " + id.deviceLabel +
                " did not restart into update mode (no " +
                id.bootloaderSerialPrefix + uid + " port)";
        return false;
    }
    bootloaderPort = *found;
    return true;
}

std::vector<embr::link::SerialPortInfo>
DeviceUpdater::listPorts() const
{
    try
    {
        return m_config.enumerator();
    }
    catch (const std::exception &)
    {
        return {};
    }
}

std::unique_ptr<ByteTransport>
DeviceUpdater::openBootloader
(
    const std::string &port,
    std::string       &error
) const
{
    // The port may show up a moment before it opens. (The analyzer doesn't
    // follow the throw, after which `deadline` is read.)
    // NOLINTNEXTLINE(clang-analyzer-deadcode.DeadStores)
    const auto deadline =
        std::chrono::steady_clock::now() + m_config.openRetryTimeout;
    for (;;)
    {
        try
        {
            return m_config.openTransport(port);
        }
        catch (const std::exception &e)
        {
            error = e.what();
        }
        if (std::chrono::steady_clock::now() >= deadline)
        {
            return nullptr;
        }
        std::this_thread::sleep_for(m_config.pollInterval);
    }
}

std::optional<std::string>
DeviceUpdater::waitForPort
(
    std::string_view          serialNumber,
    std::chrono::milliseconds timeout
) const
{
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    for (;;)
    {
        for (const auto &info : listPorts())
        {
            if (info.serialNumber == serialNumber)
            {
                return info.port;
            }
        }
        if (std::chrono::steady_clock::now() >= deadline)
        {
            return std::nullopt;
        }
        std::this_thread::sleep_for(m_config.pollInterval);
    }
}

namespace
{

DeviceUpdateResult
failed
(
    std::string message
)
{
    DeviceUpdateResult result;
    result.message = std::move(message);
    return result;
}

} // namespace

} // namespace embr::boot
