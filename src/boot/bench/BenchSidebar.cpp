/**
 * @file BenchSidebar.cpp
 * @brief Toolkit-free layout and selection state for the firmware bench sidebar.
 * @ingroup embr_boot_bench
 */

/* ==== Library Includes ==================================================== */
#include <embr/boot/bench/BenchSidebar.h>
#include <embr/sim/panel/PanelCli.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace embr::boot
{

namespace
{

constexpr int kRowH     = 26; /**< A row of buttons. */
constexpr int kGap      = 6;  /**< Space between widgets. */
constexpr int kTextH    = 11; /**< A line of text. */
constexpr int kSectionH = 20; /**< A section heading and the gap above it. */
constexpr int kArrowW   = 26; /**< Width of previous/next chooser buttons. */
constexpr int kStepPct  = 10; /**< Percentage step per click. */

class Column
{
  public:
    Column(
        embr::sim::PanelRect        area,
        std::vector<SidebarWidget> &out
    )
    : m_area(area), m_y(area.y), m_out(out)
    {
    }

    void heading(
        const std::string &text
    )
    {
        m_y += kSectionH - kTextH;
        add(SidebarWidgetKind::Label, m_area.x, m_area.w, kTextH, text,
            SidebarTone::Heading);
        m_y += kTextH + kGap;
    }

    void text(
        const std::string &text,
        SidebarTone        tone
    )
    {
        const auto perLine =
            static_cast<size_t>(std::max(1, m_area.w / kSidebarCharW));
        for (const std::string &line : embr::sim::wrapPanelText(text, perLine))
        {
            add(SidebarWidgetKind::Label, m_area.x, m_area.w, kTextH, line,
                tone);
            m_y += kTextH;
        }
        m_y += kGap / 2;
    }

    void buttons(
        std::vector<SidebarWidget> row
    )
    {
        const int n = static_cast<int>(row.size());
        const int w = (m_area.w - ((n - 1) * kGap)) / n;
        int       x = m_area.x;
        for (auto &button : row)
        {
            button.kind = SidebarWidgetKind::ActionButton;
            button.rect = embr::sim::PanelRect{
                .x = x,
                .y = m_y,
                .w = w,
                .h = kRowH,
            };
            m_out.push_back(std::move(button));
            x += w + kGap;
        }
        m_y += kRowH + kGap;
    }

    void chooser(
        const std::string &label,
        const std::string &value,
        SidebarAction      previous,
        SidebarAction      next,
        bool               bEnabled
    )
    {
        const int labelW = 7 * kSidebarCharW;
        add(SidebarWidgetKind::Label, m_area.x, labelW, kRowH, label,
            SidebarTone::Dim);
        const int left  = m_area.x + labelW;
        const int right = m_area.x + m_area.w - kArrowW;
        button(left, kArrowW, "<", previous, bEnabled);
        add(SidebarWidgetKind::Label, left + kArrowW + kGap,
            right - left - kArrowW - (2 * kGap), kRowH, value,
            bEnabled ? SidebarTone::Normal : SidebarTone::Dim);
        button(right, kArrowW, ">", next, bEnabled);
        m_y += kRowH + kGap;
    }

    void bar(
        int                percent,
        const std::string &label
    )
    {
        SidebarWidget w;
        w.kind = SidebarWidgetKind::ProgressBar;
        w.rect = embr::sim::PanelRect{
            .x = m_area.x,
            .y = m_y,
            .w = m_area.w,
            .h = kRowH,
        };
        w.text    = label;
        w.percent = percent;
        m_out.push_back(std::move(w));
        m_y += kRowH + kGap;
    }

  private:
    void add(
        SidebarWidgetKind  kind,
        int                x,
        int                w,
        int                h,
        const std::string &text,
        SidebarTone        tone
    )
    {
        SidebarWidget widget;
        widget.kind = kind;
        widget.rect = embr::sim::PanelRect{.x = x, .y = m_y, .w = w, .h = h};
        widget.text = text;
        widget.tone = tone;
        m_out.push_back(std::move(widget));
    }

    void button(
        int                x,
        int                w,
        const std::string &text,
        SidebarAction      action,
        bool               bEnabled
    )
    {
        SidebarWidget widget;
        widget.kind = SidebarWidgetKind::ActionButton;
        widget.rect = embr::sim::PanelRect{
            .x = x,
            .y = m_y,
            .w = w,
            .h = kRowH,
        };
        widget.text     = text;
        widget.action   = action;
        widget.bEnabled = bEnabled;
        m_out.push_back(std::move(widget));
    }

    embr::sim::PanelRect        m_area;
    int                         m_y;
    std::vector<SidebarWidget> &m_out;
};

SidebarWidget
makeButton
(
    std::string   text,
    SidebarAction action,
    bool          bEnabled,
    bool          bLatched = false
)
{
    SidebarWidget w;
    w.text     = std::move(text);
    w.action   = action;
    w.bEnabled = bEnabled;
    w.bLatched = bLatched;
    return w;
}

std::string
usbStatusText
(
    const embr::sim::UsbHostState &usb,
    const std::string             &noUsbHint
)
{
    if (!usb.bConnected)
    {
        return noUsbHint;
    }
    std::string text  = usb.bConfigured ? "ENUMERATED" : "NOT ENUMERATED";
    text             += usb.bDtr ? "  PORT OPEN" : "  PORT CLOSED";
    if (usb.bSuspended)
    {
        text += "  ASLEEP";
    }
    return text;
}

} // namespace

SidebarAction
sidebarActionFromName
(
    std::string_view name,
    std::string_view resetHoldActionName
)
{
    if (!resetHoldActionName.empty() && name == resetHoldActionName)
    {
        return SidebarAction::ResetHoldingButton;
    }
    struct Named
    {
        std::string_view name;
        SidebarAction    action;
    };
    static constexpr Named kNames[] = {
        {.name = "sleep", .action = SidebarAction::ToggleSleep},
        {.name = "open", .action = SidebarAction::OpenPort},
        {.name = "close", .action = SidebarAction::ClosePort},
        {.name = "touch", .action = SidebarAction::Touch},
        {.name = "reset", .action = SidebarAction::Reset},
        {.name = "power-cycle", .action = SidebarAction::PowerCycle},
        {.name = "info", .action = SidebarAction::ReadInfo},
        {.name = "start-app", .action = SidebarAction::RebootToApp},
        {.name = "stay", .action = SidebarAction::StayInBootloader},
        {.name = "prev-image", .action = SidebarAction::PreviousPackage},
        {.name = "next-image", .action = SidebarAction::NextPackage},
        {.name = "prev-fault", .action = SidebarAction::PreviousFault},
        {.name = "next-fault", .action = SidebarAction::NextFault},
        {.name = "earlier", .action = SidebarAction::EarlierFault},
        {.name = "later", .action = SidebarAction::LaterFault},
        {.name = "host-checks", .action = SidebarAction::ToggleHostChecks},
        {.name = "update", .action = SidebarAction::StartUpdate},
    };
    for (const Named &entry : kNames)
    {
        if (entry.name == name)
        {
            return entry.action;
        }
    }
    return SidebarAction::None;
}

BenchSidebar::BenchSidebar
(
    embr::sim::PanelRect     area,
    std::vector<std::string> packageNames,
    BenchSidebarLabels       labels
)
: m_area(area), m_packages(std::move(packageNames)), m_labels(std::move(labels))
{
}

std::vector<SidebarWidget>
BenchSidebar::widgets
(
    const embr::sim::UsbHostState &usb,
    const BenchState              &bench
) const
{
    std::vector<SidebarWidget> out;
    Column                     col(m_area, out);
    const bool                 bHost = usb.bConnected;
    const bool                 bIdle = bHost && !bench.bBusy;

    col.heading("COMPUTER");
    col.buttons(
        {
            makeButton(
                usb.bSuspended ? "WAKE" : "SLEEP", SidebarAction::ToggleSleep,
                bHost, usb.bSuspended
            ),
            makeButton("OPEN PORT", SidebarAction::OpenPort, bHost),
            makeButton("CLOSE PORT", SidebarAction::ClosePort, bHost),
        }
    );
    col.text(
        usbStatusText(usb, m_labels.noUsbHint),
        bHost ? SidebarTone::Normal : SidebarTone::Warn
    );

    col.heading("BOARD");
    col.buttons(
        {
            makeButton("RESET", SidebarAction::Reset, bHost),
            makeButton(
                m_labels.resetHoldButton, SidebarAction::ResetHoldingButton,
                bHost
            ),
            makeButton("POWER CYCLE", SidebarAction::PowerCycle, bHost),
        }
    );

    col.heading("BOOTLOADER");
    col.buttons(
        {
            makeButton("1200 TOUCH", SidebarAction::Touch, bHost),
            makeButton("READ INFO", SidebarAction::ReadInfo, bIdle),
        }
    );
    col.buttons(
        {
            makeButton("START APP", SidebarAction::RebootToApp, bIdle),
            makeButton(
                "STAY IN BOOTLOADER", SidebarAction::StayInBootloader, bIdle
            ),
        }
    );
    if (bench.info.empty())
    {
        col.text("NO INFO YET: READ INFO", SidebarTone::Dim);
    }
    for (const std::string &line : bench.info)
    {
        col.text(line, SidebarTone::Normal);
    }

    col.heading("UPDATE");
    const bool bPackages = !m_packages.empty();
    col.chooser(
        "IMAGE",
        bPackages ? m_packages[static_cast<size_t>(m_package)] : "NONE FOUND",
        SidebarAction::PreviousPackage, SidebarAction::NextPackage,
        bPackages && m_packages.size() > 1U
    );
    col.chooser(
        "FAULT", updateFaultLabel(m_plan.fault), SidebarAction::PreviousFault,
        SidebarAction::NextFault, true
    );
    const bool bFault = m_plan.fault != UpdateFault::None;
    col.chooser(
        "AT", bFault ? std::to_string(m_plan.atPercent) + "% WRITTEN" : "-",
        SidebarAction::EarlierFault, SidebarAction::LaterFault, bFault
    );
    col.chooser(
        "CHECKS",
        m_plan.bSkipHostChecks ? m_labels.deviceOnlyChecks
                               : m_labels.bothChecks,
        SidebarAction::ToggleHostChecks, SidebarAction::ToggleHostChecks, true
    );
    col.buttons(
        {
            makeButton(
                "START UPDATE", SidebarAction::StartUpdate, bIdle && bPackages
            ),
        }
    );
    const bool bUpdating = bench.bBusy && bench.job == "UPDATE";
    col.bar(
        bUpdating ? bench.percent : -1, bUpdating ? bench.stage : std::string()
    );
    if (!bench.result.empty() && !bench.bBusy)
    {
        col.text(
            bench.job + ": " + bench.result,
            bench.bResultOk ? SidebarTone::Good : SidebarTone::Bad
        );
    }
    else if (bench.bBusy)
    {
        col.text(bench.job + "...", SidebarTone::Dim);
    }
    return out;
}

SidebarAction
BenchSidebar::actionAt
(
    const std::vector<SidebarWidget> &widgets,
    int                               x,
    int                               y
)
{
    for (const SidebarWidget &w : widgets)
    {
        if (w.kind == SidebarWidgetKind::ActionButton && w.bEnabled &&
            x >= w.rect.x && x < w.rect.x + w.rect.w && y >= w.rect.y &&
            y < w.rect.y + w.rect.h)
        {
            return w.action;
        }
    }
    return SidebarAction::None;
}

bool
BenchSidebar::choose
(
    SidebarAction action
)
{
    const int packages = static_cast<int>(m_packages.size());
    const int faults   = kUpdateFaultCount;
    const int fault    = static_cast<int>(m_plan.fault);
    switch (action)
    {
        case SidebarAction::PreviousPackage:
            m_package =
                (packages > 0) ? (m_package + packages - 1) % packages : 0;
            return true;
        case SidebarAction::NextPackage:
            m_package = (packages > 0) ? (m_package + 1) % packages : 0;
            return true;
        case SidebarAction::PreviousFault:
            m_plan.fault =
                static_cast<UpdateFault>((fault + faults - 1) % faults);
            return true;
        case SidebarAction::NextFault:
            m_plan.fault = static_cast<UpdateFault>((fault + 1) % faults);
            return true;
        case SidebarAction::EarlierFault:
            m_plan.atPercent = std::max(0, m_plan.atPercent - kStepPct);
            return true;
        case SidebarAction::LaterFault:
            m_plan.atPercent = std::min(100, m_plan.atPercent + kStepPct);
            return true;
        case SidebarAction::ToggleHostChecks:
            m_plan.bSkipHostChecks = !m_plan.bSkipHostChecks;
            return true;
        default: return false;
    }
}

int
BenchSidebar::packageIndex() const
{
    return m_packages.empty() ? -1 : m_package;
}

FaultPlan
BenchSidebar::faultPlan() const
{
    return m_plan;
}

} // namespace embr::boot
