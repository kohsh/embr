/**
 * @file BenchHost.cpp
 * @brief Drop-in host bench controller combining `UsbHostLink`,
 *        `FirmwareBench` and `BenchSidebar`.
 * @ingroup embr_boot_bench
 */

/* ==== Library Includes ==================================================== */
#include <embr/boot/bench/BenchHost.h>

/* ==== Standard Library Includes =========================================== */
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace embr::boot
{

BenchHost::BenchHost
(
    BenchHostConfig config
)
: m_config(std::move(config))
{
    m_pUsb = std::make_unique<embr::sim::UsbHostLink>(
        m_config.host, m_config.usbCommandPort
    );
    embr::sim::UsbHostLink *pUsb = m_pUsb.get();
    m_pBench                     = std::make_unique<FirmwareBench>(
        "tcp:" + m_config.host + ":" + std::to_string(m_config.usbDataPort),
        [pUsb](embr::sim::UsbHostCommand command) { pUsb->request(command); },
        m_config.consentPrompt
    );
    m_packages = FirmwareBench::listPackages(m_config.packageDir);
    std::vector<std::string> names;
    names.reserve(m_packages.size());
    for (const auto &path : m_packages)
    {
        names.push_back(path.stem().string());
    }
    m_pSidebar = std::make_unique<BenchSidebar>(
        m_config.sidebarArea, std::move(names), m_config.labels
    );
}

BenchHost::~BenchHost()
{
    stop();
}

void
BenchHost::start()
{
    if (m_pUsb != nullptr)
    {
        m_pUsb->start();
    }
}

void
BenchHost::stop()
{
    // Wait for any in-flight bench job before closing the USB command link.
    m_pBench.reset();
    if (m_pUsb != nullptr)
    {
        m_pUsb->stop();
    }
}

std::vector<SidebarWidget>
BenchHost::widgets() const
{
    const embr::sim::UsbHostState usb =
        (m_pUsb != nullptr) ? m_pUsb->state() : embr::sim::UsbHostState{};
    const BenchState bench =
        (m_pBench != nullptr) ? m_pBench->state() : BenchState{};
    return m_pSidebar->widgets(usb, bench);
}

void
BenchHost::toggleSleep()
{
    if (m_pUsb == nullptr)
    {
        return;
    }
    const embr::sim::UsbHostState usb = m_pUsb->state();
    if (usb.bConnected)
    {
        m_pUsb->requestSleep(!usb.bSuspended);
    }
}

std::vector<embr::sim::PanelCommand>
BenchHost::execute
(
    SidebarAction action,
    uint32_t      nowMs
)
{
    if (m_pSidebar->choose(action))
    {
        return {};
    }
    if (m_pUsb == nullptr || m_pBench == nullptr)
    {
        return {};
    }

    std::vector<embr::sim::PanelCommand> out;
    switch (action)
    {
        case SidebarAction::ToggleSleep: toggleSleep(); break;
        case SidebarAction::OpenPort:
            m_pUsb->request(embr::sim::UsbHostCommand::OpenPort);
            break;
        case SidebarAction::ClosePort:
            m_pUsb->request(embr::sim::UsbHostCommand::ClosePort);
            break;
        case SidebarAction::Touch:
            m_pUsb->request(embr::sim::UsbHostCommand::Touch);
            break;
        case SidebarAction::Reset:
            m_pUsb->request(embr::sim::UsbHostCommand::Reset);
            break;
        case SidebarAction::PowerCycle:
            m_pUsb->request(embr::sim::UsbHostCommand::PowerCycle);
            break;
        case SidebarAction::ResetHoldingButton:
            if (m_config.holdButtonId != 0U)
            {
                m_bHoldingButton  = true;
                m_releaseButtonAt = nowMs + m_config.holdDurationMs;
                out.push_back(
                    embr::sim::PanelCommand{
                        .kind  = embr::sim::PanelCommand::Kind::Button,
                        .id    = m_config.holdButtonId,
                        .value = 1,
                    }
                );
            }
            m_pUsb->request(embr::sim::UsbHostCommand::Reset);
            break;
        case SidebarAction::ReadInfo: (void)m_pBench->readInfo(); break;
        case SidebarAction::RebootToApp: (void)m_pBench->reboot(false); break;
        case SidebarAction::StayInBootloader:
            (void)m_pBench->reboot(true);
            break;
        case SidebarAction::StartUpdate:
        {
            const int index = m_pSidebar->packageIndex();
            if (index >= 0 && static_cast<size_t>(index) < m_packages.size())
            {
                (void)m_pBench->update(
                    m_packages[static_cast<size_t>(index)],
                    m_pSidebar->faultPlan()
                );
            }
            break;
        }
        default: break;
    }
    return out;
}

std::vector<embr::sim::PanelCommand>
BenchHost::handleClick
(
    int      x,
    int      y,
    uint32_t nowMs
)
{
    return execute(BenchSidebar::actionAt(widgets(), x, y), nowMs);
}

std::vector<embr::sim::PanelCommand>
BenchHost::tick
(
    uint32_t nowMs
)
{
    if (!m_bHoldingButton ||
        static_cast<int32_t>(nowMs - m_releaseButtonAt) < 0)
    {
        return {};
    }
    m_bHoldingButton = false;
    return {
        embr::sim::PanelCommand{
            .kind  = embr::sim::PanelCommand::Kind::Button,
            .id    = m_config.holdButtonId,
            .value = 0,
        },
    };
}

} // namespace embr::boot
