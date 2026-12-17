/**
 * @file BenchSidebar.h
 * @brief Toolkit-free sidebar widget model for host USB, board reset/power
 *        and Embr Boot firmware updates with fault injection.
 * @ingroup embr_boot_bench
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/boot/bench/FirmwareBench.h>
#include <embr/sim/panel/PanelLayout.h>
#include <embr/sim/panel/UsbHostLink.h>

/* ==== Standard Library Includes =========================================== */
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace embr::boot
{

/**
 * @addtogroup embr_boot_bench
 * @{
 */

/**
 * @brief What a sidebar button does.
 * @since boot_bench 1.1.0
 */
enum class SidebarAction : uint8_t
{
    None,
    ToggleSleep,        /**< Put the emulated computer to sleep or wake it. */
    OpenPort,           /**< Open the emulated USB serial port. */
    ClosePort,          /**< Close the emulated USB serial port. */
    Touch,              /**< Perform the 1200-baud touch. */
    Reset,              /**< Assert the board reset button. */
    ResetHoldingButton, /**< Reset while holding the bootloader button. */
    PowerCycle,         /**< Power off and back on. */
    ReadInfo,           /**< Query bootloader `INFO`. */
    RebootToApp,        /**< Restart the device into its application. */
    StayInBootloader,   /**< Restart the device into the bootloader. */
    PreviousPackage,    /**< Select the previous firmware package. */
    NextPackage,        /**< Select the next firmware package. */
    PreviousFault,      /**< Select the previous fault mode. */
    NextFault,          /**< Select the next fault mode. */
    EarlierFault,       /**< Trigger the fault earlier in the upload. */
    LaterFault,         /**< Trigger the fault later in the upload. */
    ToggleHostChecks,   /**< Toggle computer-side pre-checks before upload. */
    StartUpdate,        /**< Start updating with the selected package/fault. */
};

/**
 * @brief Visual emphasis of a sidebar widget.
 * @since boot_bench 1.1.0
 */
enum class SidebarTone : uint8_t
{
    Normal,
    Heading,
    Dim,
    Good,
    Bad,
    Warn,
};

/**
 * @brief Widget kind laid out by @ref BenchSidebar.
 * @since boot_bench 1.1.0
 */
enum class SidebarWidgetKind : uint8_t
{
    Label,
    ActionButton,
    ProgressBar,
};

/**
 * @brief One widget to render in the bench sidebar.
 * @since boot_bench 1.1.0
 */
struct SidebarWidget
{
    SidebarWidgetKind    kind = SidebarWidgetKind::Label;
    embr::sim::PanelRect rect;
    std::string          text;
    SidebarAction        action   = SidebarAction::None;
    SidebarTone          tone     = SidebarTone::Normal;
    bool                 bEnabled = true;
    /** @brief True when a toggle button represents an active state (asleep). */
    bool bLatched = false;
    /** @brief Progress bar percentage (`0..100`), or `-1` when idle. */
    int percent = -1;
};

/**
 * @brief Product-customizable labels shown by @ref BenchSidebar.
 * @since boot_bench 1.1.0
 */
struct BenchSidebarLabels
{
    /** @brief Message shown when no USB host command port is connected. */
    std::string noUsbHint = "NO USB HOST (RUN ON USB-C)";
    /** @brief Label on the reset-holding-button control. */
    std::string resetHoldButton = "RESET+BTN";
    /** @brief Label for device-only verification checks. */
    std::string deviceOnlyChecks = "BOARD ONLY";
    /** @brief Label for computer + device verification checks. */
    std::string bothChecks = "COMPUTER, THEN BOARD";
};

/**
 * @brief Width of one sidebar character (5x7 bitmap font at scale 1).
 * @since boot_bench 1.1.0
 */
inline constexpr int kSidebarCharW = 6;

/**
 * @brief Maps a scripted action name (`touch`, `reset`, `update`, …) to its
 *        @ref SidebarAction, or `SidebarAction::None` if unknown.
 * @param name                Action name (e.g. from `--press`).
 * @param resetHoldActionName Product's name for `ResetHoldingButton`
 *                            (default `"reset-hold"`).
 * @since boot_bench 1.1.0
 */
[[nodiscard]] SidebarAction sidebarActionFromName(
    std::string_view name,
    std::string_view resetHoldActionName = "reset-hold"
);

/**
 * @brief Toolkit-free widget layout and selection state for a front-panel
 *        firmware bench sidebar.
 * @since boot_bench 1.1.0
 */
class BenchSidebar
{
  public:
    /**
     * @param area         Bounding rectangle (`embr::sim::PanelLayout::sidebar`).
     * @param packageNames Display names of available firmware packages.
     * @param labels       Optional product-specific labels.
     */
    BenchSidebar(
        embr::sim::PanelRect     area,
        std::vector<std::string> packageNames,
        BenchSidebarLabels       labels = {}
    );

    /** @brief Lays out every widget for the current USB host and bench state. */
    [[nodiscard]] std::vector<SidebarWidget>
    widgets(const embr::sim::UsbHostState &usb, const BenchState &bench) const;

    /** @brief Returns the action of the enabled button at (@p x, @p y), or `None`. */
    [[nodiscard]] static SidebarAction
    actionAt(const std::vector<SidebarWidget> &widgets, int x, int y);

    /**
     * @brief Applies a local selector action (package, fault, timing, checks).
     * @return False if @p action must be executed by the caller.
     */
    bool choose(SidebarAction action);

    /** @brief Index of the selected package, or `-1` if none are available. */
    [[nodiscard]] int packageIndex() const;

    /** @brief Selected fault mode, percentage and check toggle. */
    [[nodiscard]] FaultPlan faultPlan() const;

  private:
    embr::sim::PanelRect     m_area;
    std::vector<std::string> m_packages;
    BenchSidebarLabels       m_labels;
    int                      m_package = 0;
    FaultPlan                m_plan;
};

/** @} */

} // namespace embr::boot
