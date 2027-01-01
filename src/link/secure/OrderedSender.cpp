/**
 * @file OrderedSender.cpp
 * @ingroup embr_link_secure
 * @brief Queues bytes in order and sends them with no lock held.
 */

/* ==== Application Includes ================================================ */
#include "OrderedSender.h"

/* ==== Standard Library Includes =========================================== */
#include <utility>

namespace embr::link
{

/* ==== Public Function Implementations ===================================== */

OrderedSender::OrderedSender
(
    std::shared_ptr<embr::link::ITransport> pInner
)
: m_pInner(std::move(pInner))
{
}

void
OrderedSender::queue
(
    std::span<const uint8_t> data
)
{
    const std::scoped_lock lock(m_queueMutex);
    m_queue.insert(m_queue.end(), data.begin(), data.end());
}

bool
OrderedSender::drain()
{
    for (;;)
    {
        {
            const std::unique_lock drainLock(m_drainMutex, std::try_to_lock);
            if (!drainLock.owns_lock())
            {
                return true; // The drainer sends these too.
            }
            for (;;)
            {
                std::vector<uint8_t> chunk;
                uint32_t             clears = 0U;
                {
                    const std::scoped_lock lock(m_queueMutex);
                    chunk.swap(m_queue);
                    clears = m_clears;
                }
                if (chunk.empty())
                {
                    break;
                }
                if (!m_pInner->send(chunk))
                {
                    const std::scoped_lock lock(m_queueMutex);
                    if (clears == m_clears) // Else they are of an old link.
                    {
                        m_queue.insert(
                            m_queue.begin(), chunk.begin(), chunk.end()
                        );
                    }
                    return false;
                }
            }
        }
        // Bytes queued while another caller gave up on the drain lock.
        const std::scoped_lock lock(m_queueMutex);
        if (m_queue.empty())
        {
            return true;
        }
    }
}

void
OrderedSender::clear()
{
    const std::scoped_lock lock(m_queueMutex);
    m_queue.clear();
    ++m_clears;
}

} // namespace embr::link
