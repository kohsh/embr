/**
 * @file LinkByteTransport.cpp
 * @ingroup embr_boot_update
 * @brief Blocking reads over a link transport's callbacks.
 */

/* ==== Library Includes ==================================================== */
#include <embr/boot/update/LinkByteTransport.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

namespace embr::boot
{

/* ==== Private Types ======================================================= */

/**
 * @brief What the link's callbacks share with the reader. Held by the
 *        callbacks too, so a late callback never sees a destroyed object.
 */
struct LinkByteTransport::State
{
    std::mutex              mutex;
    std::condition_variable changed;
    std::deque<uint8_t>     received;
    bool                    bConnected = false;
    bool                    bClosed    = false;
    std::string             reason;
};

/* ==== Public Function Implementations ===================================== */

LinkByteTransport::LinkByteTransport
(
    std::shared_ptr<embr::link::ITransport> pLink,
    std::chrono::milliseconds               connectTimeout
)
: m_pLink(std::move(pLink)), m_pState(std::make_shared<State>())
{
    if (!m_pLink)
    {
        throw TransportClosed("no link");
    }
    const std::shared_ptr<State> pState = m_pState;
    m_pLink->setCallbacks(
        embr::link::TransportCallbacks{
            .onConnected =
                [pState]
            {
                const std::scoped_lock lock(pState->mutex);
                pState->bConnected = true;
                pState->changed.notify_all();
            },
            .onDisconnected =
                [pState](const std::string &reason)
            {
                const std::scoped_lock lock(pState->mutex);
                pState->bClosed = true;
                pState->reason  = reason;
                pState->changed.notify_all();
            },
            .onBytesReceived =
                [pState](std::span<const uint8_t> data)
            {
                const std::scoped_lock lock(pState->mutex);
                pState->received.insert(
                    pState->received.end(), data.begin(), data.end()
                );
                pState->changed.notify_all();
            },
        }
    );
    const std::string endpoint = m_pLink->endpointDescription();
    if (!m_pLink->start())
    {
        throw TransportClosed("cannot open " + endpoint);
    }

    std::unique_lock<std::mutex> lock(m_pState->mutex);
    const bool                   bSettled = m_pState->changed.wait_for(
        lock, connectTimeout,
        [this] { return m_pState->bConnected || m_pState->bClosed; }
    );
    if (!bSettled || !m_pState->bConnected)
    {
        const std::string reason =
            bSettled ? m_pState->reason : std::string("timed out");
        lock.unlock();
        m_pLink->stop();
        throw TransportClosed("cannot open " + endpoint + ": " + reason);
    }
}

LinkByteTransport::~LinkByteTransport()
{
    m_pLink->stop();
}

void
LinkByteTransport::write
(
    std::span<const uint8_t> data
)
{
    constexpr std::chrono::milliseconds kFlushTimeout(1000);

    {
        const std::scoped_lock lock(m_pState->mutex);
        if (m_pState->bClosed)
        {
            throw TransportClosed(m_pState->reason);
        }
    }
    if (!m_pLink->send(data))
    {
        throw TransportClosed("the link refused the bytes");
    }
    m_pLink->flush(kFlushTimeout);
}

size_t
LinkByteTransport::read
(
    std::span<uint8_t>        buffer,
    std::chrono::milliseconds timeout
)
{
    std::unique_lock<std::mutex> lock(m_pState->mutex);
    m_pState->changed.wait_for(
        lock, timeout,
        [this] { return !m_pState->received.empty() || m_pState->bClosed; }
    );
    if (m_pState->received.empty())
    {
        if (m_pState->bClosed)
        {
            throw TransportClosed(m_pState->reason);
        }
        return 0;
    }
    const size_t count = std::min(buffer.size(), m_pState->received.size());
    std::copy_n(m_pState->received.begin(), count, buffer.begin());
    m_pState->received.erase(
        m_pState->received.begin(),
        m_pState->received.begin() + static_cast<std::ptrdiff_t>(count)
    );
    return count;
}

void
LinkByteTransport::sleep
(
    std::chrono::milliseconds duration
)
{
    std::this_thread::sleep_for(duration);
}

} // namespace embr::boot
