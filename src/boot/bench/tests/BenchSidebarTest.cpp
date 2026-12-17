/**
 * @file BenchSidebarTest.cpp
 * @brief Unit tests for `embr::boot::BenchSidebar` widget layout, hit testing,
 *        selector state and action names.
 */

/* ==== Library Includes ==================================================== */
#include <embr/boot/bench/BenchHost.h>
#include <embr/boot/bench/BenchSidebar.h>
#include <embr/sim/panel/PanelLayout.h>

/* ==== Third-Party Includes ================================================ */
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

namespace embr::boot
{

namespace
{

TEST(
    BenchSidebarTest,
    LaysOutWidgetsInsideAreaWithoutOverlap
)
{
    const embr::sim::PanelLayout lay =
        embr::sim::computePanelLayout(320U, 240U, 2U, true);
    const BenchSidebar sidebar(lay.sidebar, {"01-good-1.0.0", "02-good-1.1.0"});

    embr::sim::UsbHostState usb;
    usb.bConnected  = true;
    usb.bConfigured = true;
    BenchState bench;
    bench.info = {"BOOTLOADER 0.1.0  PROTOCOL 1.0"};
    bench.job  = "UPDATE";
    bench.result =
        "a result long enough to wrap onto a second line of the sidebar text";

    const auto  widgets = sidebar.widgets(usb, bench);
    const auto &area    = lay.sidebar;
    for (const SidebarWidget &w : widgets)
    {
        SCOPED_TRACE(w.text);
        EXPECT_GE(w.rect.x, area.x);
        EXPECT_GE(w.rect.y, area.y);
        EXPECT_LE(w.rect.x + w.rect.w, area.x + area.w);
        EXPECT_LE(w.rect.y + w.rect.h, area.y + area.h);
        if (w.kind != SidebarWidgetKind::ProgressBar)
        {
            EXPECT_LE(
                static_cast<int>(w.text.size()) * kSidebarCharW, w.rect.w
            );
        }
    }

    for (size_t i = 0U; i < widgets.size(); ++i)
    {
        for (size_t j = i + 1U; j < widgets.size(); ++j)
        {
            if (widgets[i].kind != SidebarWidgetKind::ActionButton ||
                widgets[j].kind != SidebarWidgetKind::ActionButton)
            {
                continue;
            }
            const auto &a = widgets[i].rect;
            const auto &b = widgets[j].rect;
            EXPECT_TRUE(
                a.x + a.w <= b.x || b.x + b.w <= a.x || a.y + a.h <= b.y ||
                b.y + b.h <= a.y
            );
        }
    }

    for (const SidebarAction action : {
             SidebarAction::ToggleSleep,
             SidebarAction::OpenPort,
             SidebarAction::ClosePort,
             SidebarAction::Touch,
             SidebarAction::Reset,
             SidebarAction::ResetHoldingButton,
             SidebarAction::PowerCycle,
             SidebarAction::ReadInfo,
             SidebarAction::RebootToApp,
             SidebarAction::StayInBootloader,
             SidebarAction::PreviousPackage,
             SidebarAction::NextPackage,
             SidebarAction::PreviousFault,
             SidebarAction::NextFault,
             SidebarAction::EarlierFault,
             SidebarAction::LaterFault,
             SidebarAction::ToggleHostChecks,
             SidebarAction::StartUpdate,
         })
    {
        EXPECT_TRUE(
            std::ranges::any_of(
                widgets,
                [action](const SidebarWidget &w) { return w.action == action; }
            )
        );
    }
}

TEST(
    BenchSidebarTest,
    EnablesWhatStateAllowsAndClicksHitButtons
)
{
    const embr::sim::PanelLayout lay =
        embr::sim::computePanelLayout(320U, 240U, 2U, true);
    const BenchSidebar sidebar(lay.sidebar, {"01-good-1.0.0"});
    const auto         find = [](const std::vector<SidebarWidget> &widgets,
                                 SidebarAction action) -> const SidebarWidget &
    {
        return *std::ranges::find_if(
            widgets,
            [action](const SidebarWidget &w) { return w.action == action; }
        );
    };

    auto widgets = sidebar.widgets(embr::sim::UsbHostState{}, BenchState{});
    EXPECT_FALSE(find(widgets, SidebarAction::Reset).bEnabled);
    EXPECT_FALSE(find(widgets, SidebarAction::StartUpdate).bEnabled);
    const auto &reset = find(widgets, SidebarAction::Reset);
    EXPECT_EQ(
        BenchSidebar::actionAt(widgets, reset.rect.x + 1, reset.rect.y + 1),
        SidebarAction::None
    );

    embr::sim::UsbHostState usb;
    usb.bConnected    = true;
    widgets           = sidebar.widgets(usb, BenchState{});
    const auto &start = find(widgets, SidebarAction::StartUpdate);
    EXPECT_TRUE(start.bEnabled);
    EXPECT_EQ(
        BenchSidebar::actionAt(widgets, start.rect.x + 2, start.rect.y + 2),
        SidebarAction::StartUpdate
    );
    EXPECT_EQ(BenchSidebar::actionAt(widgets, 0, 0), SidebarAction::None);
    EXPECT_FALSE(find(widgets, SidebarAction::NextPackage).bEnabled);
    EXPECT_FALSE(find(widgets, SidebarAction::LaterFault).bEnabled);

    BenchState busy;
    busy.bBusy   = true;
    busy.job     = "UPDATE";
    busy.percent = 40;
    widgets      = sidebar.widgets(usb, busy);
    EXPECT_FALSE(find(widgets, SidebarAction::StartUpdate).bEnabled);
    EXPECT_FALSE(find(widgets, SidebarAction::ReadInfo).bEnabled);
    EXPECT_TRUE(find(widgets, SidebarAction::PowerCycle).bEnabled);
    const auto bar = std::ranges::find_if(
        widgets, [](const SidebarWidget &w)
        { return w.kind == SidebarWidgetKind::ProgressBar; }
    );
    ASSERT_NE(bar, widgets.end());
    EXPECT_EQ(bar->percent, 40);

    usb.bSuspended = true;
    widgets        = sidebar.widgets(usb, BenchState{});
    EXPECT_EQ(find(widgets, SidebarAction::ToggleSleep).text, "WAKE");
    EXPECT_TRUE(find(widgets, SidebarAction::ToggleSleep).bLatched);
}

TEST(
    BenchSidebarTest,
    ChoosesPackageFaultTimingAndCustomLabels
)
{
    BenchSidebarLabels labels;
    labels.resetHoldButton  = "RESET+KEY";
    labels.deviceOnlyChecks = "UNIT ONLY";
    BenchSidebar sidebar(
        embr::sim::PanelRect{.x = 0, .y = 0, .w = 300, .h = 600},
        {"a", "b", "c"}, labels
    );
    EXPECT_EQ(sidebar.packageIndex(), 0);
    EXPECT_TRUE(sidebar.choose(SidebarAction::PreviousPackage));
    EXPECT_EQ(sidebar.packageIndex(), 2);
    EXPECT_TRUE(sidebar.choose(SidebarAction::NextPackage));
    EXPECT_EQ(sidebar.packageIndex(), 0);

    EXPECT_EQ(sidebar.faultPlan().fault, UpdateFault::None);
    EXPECT_TRUE(sidebar.choose(SidebarAction::NextFault));
    EXPECT_EQ(sidebar.faultPlan().fault, UpdateFault::ResetDevice);
    EXPECT_TRUE(sidebar.choose(SidebarAction::PreviousFault));
    EXPECT_TRUE(sidebar.choose(SidebarAction::PreviousFault));
    EXPECT_EQ(sidebar.faultPlan().fault, UpdateFault::CorruptData);

    EXPECT_FALSE(sidebar.faultPlan().bSkipHostChecks);
    EXPECT_TRUE(sidebar.choose(SidebarAction::ToggleHostChecks));
    EXPECT_TRUE(sidebar.faultPlan().bSkipHostChecks);

    EXPECT_EQ(sidebar.faultPlan().atPercent, 50);
    for (int i = 0; i < 8; ++i)
    {
        EXPECT_TRUE(sidebar.choose(SidebarAction::LaterFault));
    }
    EXPECT_EQ(sidebar.faultPlan().atPercent, 100);
    for (int i = 0; i < 12; ++i)
    {
        EXPECT_TRUE(sidebar.choose(SidebarAction::EarlierFault));
    }
    EXPECT_EQ(sidebar.faultPlan().atPercent, 0);
    EXPECT_FALSE(sidebar.choose(SidebarAction::Reset));

    const auto widgets =
        sidebar.widgets(embr::sim::UsbHostState{}, BenchState{});
    EXPECT_TRUE(
        std::ranges::any_of(
            widgets,
            [](const SidebarWidget &w) { return w.text == "RESET+KEY"; }
        )
    );
    EXPECT_TRUE(
        std::ranges::any_of(
            widgets,
            [](const SidebarWidget &w) { return w.text == "UNIT ONLY"; }
        )
    );

    EXPECT_EQ(sidebarActionFromName("touch"), SidebarAction::Touch);
    EXPECT_EQ(
        sidebarActionFromName("reset-hold"), SidebarAction::ResetHoldingButton
    );
    EXPECT_EQ(
        sidebarActionFromName("reset-key", "reset-key"),
        SidebarAction::ResetHoldingButton
    );
    EXPECT_EQ(sidebarActionFromName("nonsense"), SidebarAction::None);

    BenchSidebar none(
        embr::sim::PanelRect{.x = 0, .y = 0, .w = 300, .h = 600}, {}
    );
    EXPECT_EQ(none.packageIndex(), -1);
    EXPECT_TRUE(none.choose(SidebarAction::NextPackage));
    EXPECT_EQ(none.packageIndex(), -1);
}

TEST(
    BenchSidebarTest,
    BenchHostHoldsAndReleasesResetButton
)
{
    BenchHostConfig cfg;
    cfg.usbCommandPort = 1U;
    cfg.usbDataPort    = 2U;
    cfg.sidebarArea  = embr::sim::PanelRect{.x = 0, .y = 0, .w = 300, .h = 600};
    cfg.holdButtonId = 2U;
    cfg.holdDurationMs = 500U;
    BenchHost host(cfg);

    EXPECT_FALSE(host.widgets().empty());
    EXPECT_TRUE(host.execute(SidebarAction::NextFault, 100U).empty());
    EXPECT_EQ(host.sidebar().faultPlan().fault, UpdateFault::ResetDevice);

    const auto pressed = host.execute(SidebarAction::ResetHoldingButton, 1000U);
    ASSERT_EQ(pressed.size(), 1U);
    EXPECT_EQ(
        pressed[0],
        (embr::sim::PanelCommand{embr::sim::PanelCommand::Kind::Button, 2U, 1})
    );
    EXPECT_TRUE(host.tick(1499U).empty());

    const auto released = host.tick(1500U);
    ASSERT_EQ(released.size(), 1U);
    EXPECT_EQ(
        released[0],
        (embr::sim::PanelCommand{embr::sim::PanelCommand::Kind::Button, 2U, 0})
    );
    EXPECT_TRUE(host.tick(2000U).empty());
}

} // namespace

} // namespace embr::boot
