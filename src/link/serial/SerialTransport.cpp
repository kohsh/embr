/**
 * @file SerialTransport.cpp
 * @brief Standalone Asio serial/UART and POSIX PTY transport. Platform port
 * control lives in `SerialPortControl_*.cpp`.
 */

/* ==== Application Includes ================================================ */
#include <embr/link/serial/SerialTransport.h>

#include "SerialPortControl.h"

/* ==== Library Includes ==================================================== */
#include <asio.hpp>

/* ==== Standard Library Includes =========================================== */
#include <array>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

namespace embr::link
{

/* ==== Internal Types ====================================================== */

namespace
{

constexpr size_t kReadBufferSize  = 1024U;
constexpr size_t kMaxQueuedWrites = 512U;

} // namespace

struct SerialTransport::Impl
{
    SerialConfig config;
    std::string  normalizedPort;

    mutable std::mutex portMutex;
    std::string        activePort;

    asio::io_context io;
    std::optional<asio::executor_work_guard<asio::io_context::executor_type>>
                                         workGuard;
    asio::serial_port                    serial{io};
    asio::steady_timer                   reconnectTimer{io};
    std::array<uint8_t, kReadBufferSize> readBuf{};
    std::deque<std::vector<uint8_t>>     writeQueue;
    bool                                 bWriteInFlight = false;

    std::atomic<bool> bRunning{false};
    std::atomic<bool> bStopping{false};
    std::atomic<bool> bConnected{false};

    mutable std::mutex      flushMutex;
    std::condition_variable flushCv;
    size_t                  pendingWrites = 0U;

    using WriteKickFn = void (*)(Impl *);

    mutable std::mutex cbMutex;
    TransportCallbacks callbacks;
    std::thread        ioThread;
    WriteKickFn        pKickWrite = &Impl::kickWrite;
    /** The I/O thread's own id, which it sets itself: a callback may run before
     *  `ioThread` is assigned. */
    std::atomic<std::thread::id> ioThreadId;

    explicit Impl(SerialConfig cfg);

    /** @brief True on the I/O thread, so in a callback. Thread-safe. */
    [[nodiscard]] bool isOnIoThread() const;
    /** @brief Waits for the I/O thread's end. From other threads only. */
    void                             joinIoThread();
    [[nodiscard]] bool               usesDynamicResolver() const;
    void                             setActivePort(std::string port);
    [[nodiscard]] std::string        getActivePort() const;
    [[nodiscard]] TransportCallbacks copyCallbacks() const;
    void                             clearPendingWritesAndNotify();
    void                             decrementPendingWrite();
    void                             closeAllOnIoThread();
    void                             scheduleReconnect();
    void        handleDisconnect(const std::string &reason);
    bool        configurePort();
    void        tryOpen();
    void        doRead();
    void        doWrite();
    static void kickWrite(Impl *pSelf);
};

/* ==== Public Function Implementations ===================================== */

SerialTransport::SerialTransport
(
    SerialConfig config
)
: m_pImpl(std::make_unique<Impl>(std::move(config)))
{
}

SerialTransport::~SerialTransport()
{
    try
    {
        stop();
    }
    catch (...) // NOLINT(bugprone-empty-catch)
    {
        // Destructor must never propagate exceptions.
    }
}

void
SerialTransport::setCallbacks
(
    TransportCallbacks callbacks
)
{
    const std::scoped_lock lock(m_pImpl->cbMutex);
    m_pImpl->callbacks = std::move(callbacks);
}

bool
SerialTransport::start()
{
    if (m_pImpl->bRunning.load(std::memory_order_acquire))
    {
        return true;
    }

    if (m_pImpl->config.port.empty() && !m_pImpl->config.portResolver)
    {
        return false;
    }

    // Left by a stop() in a callback. It can't wait for its own end.
    if (m_pImpl->isOnIoThread())
    {
        return false;
    }
    m_pImpl->joinIoThread();

    m_pImpl->io.restart();
    m_pImpl->workGuard.emplace(asio::make_work_guard(m_pImpl->io));
    m_pImpl->bStopping.store(false, std::memory_order_release);
    m_pImpl->bRunning.store(true, std::memory_order_release);

    asio::post(m_pImpl->io, [this] { m_pImpl->tryOpen(); });
    m_pImpl->ioThread = std::thread(
        [this]
        {
            m_pImpl->ioThreadId.store(
                std::this_thread::get_id(), std::memory_order_release
            );
            m_pImpl->io.run();
        }
    );
    return true;
}

void
SerialTransport::stop()
{
    if (!m_pImpl->bRunning.load(std::memory_order_acquire))
    {
        if (!m_pImpl->isOnIoThread())
        {
            m_pImpl->joinIoThread();
        }
        return;
    }

    m_pImpl->bStopping.store(true, std::memory_order_release);

    if (m_pImpl->isOnIoThread())
    {
        m_pImpl->closeAllOnIoThread();
        m_pImpl->bRunning.store(false, std::memory_order_release);
        return;
    }

    asio::post(m_pImpl->io, [this] { m_pImpl->closeAllOnIoThread(); });

    m_pImpl->joinIoThread();

    m_pImpl->bRunning.store(false, std::memory_order_release);
}

bool
SerialTransport::send
(
    std::span<const uint8_t> data
)
{
    if (!m_pImpl->bRunning.load(std::memory_order_acquire) ||
        m_pImpl->bStopping.load(std::memory_order_acquire) ||
        !m_pImpl->bConnected.load(std::memory_order_acquire))
    {
        return false;
    }

    if (data.empty())
    {
        return true;
    }

    {
        const std::scoped_lock lock(m_pImpl->flushMutex);
        if (m_pImpl->pendingWrites >= kMaxQueuedWrites)
        {
            return false;
        }
        m_pImpl->pendingWrites++;
    }

    std::vector<uint8_t> payload(data.begin(), data.end());
    asio::post(
        m_pImpl->io,
        [this, bytes = std::move(payload)]() mutable
        {
            if (m_pImpl->bStopping.load(std::memory_order_acquire) ||
                !m_pImpl->bConnected.load(std::memory_order_acquire))
            {
                m_pImpl->decrementPendingWrite();
                return;
            }
            if (m_pImpl->writeQueue.size() >= kMaxQueuedWrites)
            {
                m_pImpl->decrementPendingWrite();
                return;
            }
            m_pImpl->writeQueue.push_back(std::move(bytes));
            m_pImpl->doWrite();
        }
    );

    return true;
}

void
SerialTransport::flush
(
    std::chrono::milliseconds timeout
)
{
    if (!m_pImpl->bRunning.load(std::memory_order_acquire) ||
        !m_pImpl->bConnected.load(std::memory_order_acquire))
    {
        return;
    }
    if (m_pImpl->isOnIoThread())
    {
        return;
    }

    std::unique_lock<std::mutex> lock(m_pImpl->flushMutex);
    (void)m_pImpl->flushCv.wait_for(
        lock, timeout,
        [this]
        {
            return (m_pImpl->pendingWrites == 0U) ||
                   m_pImpl->bStopping.load(std::memory_order_acquire) ||
                   !m_pImpl->bConnected.load(std::memory_order_acquire);
        }
    );
}

bool
SerialTransport::isConnected() const
{
    return m_pImpl->bConnected.load(std::memory_order_acquire);
}

std::string
SerialTransport::endpointDescription() const
{
    return "serial://" + m_pImpl->getActivePort() + "@" +
           std::to_string(m_pImpl->config.baudRate);
}

/* ==== Private Function Implementations ==================================== */

SerialTransport::Impl::Impl
(
    SerialConfig cfg
)
: config(std::move(cfg)), normalizedPort(normalizeSerialPortPath(config.port)),
  activePort(config.port.empty() ? "auto" : config.port)
{
}

bool
SerialTransport::Impl::isOnIoThread() const
{
    return std::this_thread::get_id() ==
           ioThreadId.load(std::memory_order_acquire);
}

void
SerialTransport::Impl::joinIoThread()
{
    if (ioThread.joinable())
    {
        ioThread.join();
        // Another thread may get the same id now.
        ioThreadId.store(std::thread::id{}, std::memory_order_release);
    }
}

bool
SerialTransport::Impl::usesDynamicResolver() const
{
    return static_cast<bool>(config.portResolver) &&
           (config.port.empty() || config.port == "auto");
}

void
SerialTransport::Impl::setActivePort
(
    std::string port
)
{
    const std::scoped_lock lock(portMutex);
    activePort = std::move(port);
}

std::string
SerialTransport::Impl::getActivePort() const
{
    const std::scoped_lock lock(portMutex);
    return activePort;
}

TransportCallbacks
SerialTransport::Impl::copyCallbacks() const
{
    const std::scoped_lock lock(cbMutex);
    return callbacks;
}

void
SerialTransport::Impl::clearPendingWritesAndNotify()
{
    {
        const std::scoped_lock lock(flushMutex);
        pendingWrites = 0U;
    }
    flushCv.notify_all();
}

void
SerialTransport::Impl::decrementPendingWrite()
{
    bool bEmpty = false;
    {
        const std::scoped_lock lock(flushMutex);
        if (pendingWrites > 0U)
        {
            pendingWrites--;
        }
        bEmpty = (pendingWrites == 0U);
    }
    if (bEmpty)
    {
        flushCv.notify_all();
    }
}

void
SerialTransport::Impl::closeAllOnIoThread()
{
    asio::error_code ec;
    reconnectTimer.cancel();
    if (serial.is_open())
    {
        deassertModemLines(serial);
        serial.cancel(ec);
        releaseSerialPort(serial);
    }
    writeQueue.clear();
    bWriteInFlight = false;
    bConnected.store(false, std::memory_order_release);
    clearPendingWritesAndNotify();
    workGuard.reset();
}

void
SerialTransport::Impl::scheduleReconnect()
{
    if (bStopping.load(std::memory_order_acquire) || !config.bAutoReconnect)
    {
        return;
    }

    reconnectTimer.expires_after(config.reconnectInterval);
    reconnectTimer.async_wait(
        [this](const asio::error_code &ec)
        {
            if (ec || bStopping.load(std::memory_order_acquire))
            {
                return;
            }
            tryOpen();
        }
    );
}

void
SerialTransport::Impl::handleDisconnect
(
    const std::string &reason
)
{
    const bool bWasConnected =
        bConnected.exchange(false, std::memory_order_acq_rel);

    asio::error_code ec;
    if (serial.is_open())
    {
        serial.cancel(ec);
        releaseSerialPort(serial);
    }

    writeQueue.clear();
    bWriteInFlight = false;
    clearPendingWritesAndNotify();

    if (bWasConnected && !bStopping.load(std::memory_order_acquire))
    {
        const auto cb = copyCallbacks();
        if (cb.onDisconnected)
        {
            cb.onDisconnected(reason);
        }
    }

    scheduleReconnect();
}

bool
SerialTransport::Impl::configurePort()
{
    asio::error_code ec;
    if (!claimSerialPort(serial))
    {
        // Another process has it; retried like a missing port. Only closed,
        // not released: the claim is theirs.
        serial.close(ec);
        return false;
    }

    serial.set_option(asio::serial_port_base::character_size(8U), ec);
    if (!isIgnorableSerialOptionError(ec))
    {
        return false;
    }

    serial.set_option(
        asio::serial_port_base::parity(asio::serial_port_base::parity::none), ec
    );
    if (!isIgnorableSerialOptionError(ec))
    {
        return false;
    }

    serial.set_option(
        asio::serial_port_base::stop_bits(
            asio::serial_port_base::stop_bits::one
        ),
        ec
    );
    if (!isIgnorableSerialOptionError(ec))
    {
        return false;
    }

    serial.set_option(
        asio::serial_port_base::flow_control(
            asio::serial_port_base::flow_control::none
        ),
        ec
    );
    if (!isIgnorableSerialOptionError(ec))
    {
        return false;
    }

    serial.set_option(asio::serial_port_base::baud_rate(config.baudRate), ec);
    if (!isIgnorableSerialOptionError(ec))
    {
        return false;
    }

    applyPlatformLineSettings(serial);

    return true;
}

void
SerialTransport::Impl::tryOpen()
{
    if (bStopping.load(std::memory_order_acquire) ||
        bConnected.load(std::memory_order_acquire))
    {
        return;
    }

    std::string targetPort = normalizedPort;
    if (usesDynamicResolver())
    {
        const auto resolved = config.portResolver();
        if (!resolved.has_value() || resolved->empty())
        {
            setActivePort("auto");
            if (config.bAutoReconnect)
            {
                scheduleReconnect();
            }
            else
            {
                const auto cb = copyCallbacks();
                if (cb.onDisconnected)
                {
                    cb.onDisconnected("no matching serial device found");
                }
            }
            return;
        }
        setActivePort(*resolved);
        targetPort = normalizeSerialPortPath(*resolved);
    }

    asio::error_code ec;
    serial.open(targetPort, ec);
    if (ec)
    {
        if (config.bAutoReconnect)
        {
            scheduleReconnect();
        }
        else
        {
            const auto cb = copyCallbacks();
            if (cb.onDisconnected)
            {
                cb.onDisconnected(ec.message());
            }
        }
        return;
    }

    if (!configurePort())
    {
        releaseSerialPort(serial);
        if (config.bAutoReconnect)
        {
            scheduleReconnect();
        }
        else
        {
            const auto cb = copyCallbacks();
            if (cb.onDisconnected)
            {
                cb.onDisconnected(
                    "another process holds the port, or it refused its settings"
                );
            }
        }
        return;
    }

    writeQueue.clear();
    bWriteInFlight = false;
    bConnected.store(true, std::memory_order_release);

    const auto cb = copyCallbacks();
    if (cb.onConnected)
    {
        cb.onConnected();
    }

    if (!bStopping.load(std::memory_order_acquire) &&
        bConnected.load(std::memory_order_acquire))
    {
        doRead();
    }
}

void
SerialTransport::Impl::doRead()
{
    if (bStopping.load(std::memory_order_acquire) ||
        !bConnected.load(std::memory_order_acquire))
    {
        return;
    }

    serial.async_read_some(
        asio::buffer(readBuf),
        [this](const asio::error_code &ec, size_t bytesTransferred)
        {
            if (bStopping.load(std::memory_order_acquire))
            {
                return;
            }

            if (ec)
            {
                handleDisconnect(
                    ec == asio::error::eof ? "serial peer closed" : ec.message()
                );
                return;
            }

            if (bytesTransferred > 0U)
            {
                const auto cb = copyCallbacks();
                if (cb.onBytesReceived)
                {
                    cb.onBytesReceived(
                        std::span<const uint8_t>(
                            readBuf.data(), bytesTransferred
                        )
                    );
                }
            }

            doRead();
        }
    );
}

void
SerialTransport::Impl::doWrite()
{
    if (bStopping.load(std::memory_order_acquire) ||
        !bConnected.load(std::memory_order_acquire) || bWriteInFlight ||
        writeQueue.empty())
    {
        return;
    }

    bWriteInFlight = true;
    const auto pActiveBuf =
        std::make_shared<std::vector<uint8_t>>(std::move(writeQueue.front()));
    writeQueue.pop_front();

    asio::async_write(
        serial, asio::buffer(*pActiveBuf),
        [this,
         pActiveBuf](const asio::error_code &ec, size_t /*bytesTransferred*/)
        {
            bWriteInFlight = false;
            decrementPendingWrite();

            if (bStopping.load(std::memory_order_acquire))
            {
                return;
            }

            if (ec)
            {
                handleDisconnect(ec.message());
                return;
            }

            if (pKickWrite != nullptr)
            {
                pKickWrite(this);
            }
        }
    );
}

void
SerialTransport::Impl::kickWrite
(
    Impl *pSelf
)
{
    pSelf->doWrite();
}

} // namespace embr::link
