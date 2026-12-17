/**
 * @file BenchHost.h
 * @brief Drop-in controller combining `embr::sim::UsbHostLink`,
 *        `FirmwareBench` and `BenchSidebar` for a front-panel simulator.
 * @ingroup embr_boot_bench
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/boot/bench/BenchSidebar.h>
#include <embr/boot/bench/FirmwareBench.h>
#include <embr/sim/panel/PanelLayout.h>
#include <embr/sim/panel/PanelProtocol.h>
#include <embr/sim/panel/UsbHostLink.h>

/* ==== Standard Library Includes =========================================== */
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace embr::boot
{

/**
 * @addtogroup embr_boot_bench
 * @{
 */

/**
 * @brief Configuration for `BenchHost`: emulated USB ports, package
 *        directory, sidebar geometry and bootloader hold button.
 * @since boot_bench 1.1.0
 */
struct BenchHostConfig
{
    std::string host           = "127.0.0.1"; /**< Renode host. */
    uint16_t    usbCommandPort = 0U;   /**< `EmbrUsbOtgFs` command port. */
    uint16_t    usbDataPort    = 0U;   /**< `EmbrUsbOtgFs` data port. */
    std::filesystem::path packageDir;  /**< Folder scanned for `.embr` files. */
    embr::sim::PanelRect  sidebarArea; /**< Sidebar bounding rectangle. */
    std::string           consentPrompt = "PRESS THE BOARD BUTTON TO ACCEPT";
    BenchSidebarLabels    labels; /**< Product-specific sidebar labels. */
    uint8_t               holdButtonId =
        0U; /**< Button channel held on `ResetHoldingButton` (0: none). */
    uint32_t holdDurationMs =
        8000U; /**< Hold duration for `ResetHoldingButton` (ms). */
};

/**
 * @brief Drop-in host-side bench controller wiring `embr::sim::UsbHostLink`,
 *        `FirmwareBench` and `BenchSidebar` together.
 *
 * Digital twin host counterpart to `embr::drv_serial_usb` +
 * `renode/models/EmbrUsbOtgFs.cs` + Embr Boot: owns the USB link, package
 * list, sidebar selection state, fault-injected update runner and timed
 * reset-while-holding-button release.
 *
 * @since boot_bench 1.1.0
 */
class BenchHost
{
  public:
    /** @brief Creates a bench host configured by @p config (not started yet). */
    explicit BenchHost(BenchHostConfig config);
    ~BenchHost();
    BenchHost(const BenchHost &)            = delete;
    BenchHost &operator=(const BenchHost &) = delete;

    /** @brief Starts the USB host command link. */
    void start();

    /** @brief Waits for any running bench job and stops the USB host link. */
    void stop();

    /** @brief Current sidebar widgets for rendering and hit testing. */
    [[nodiscard]] std::vector<SidebarWidget> widgets() const;

    /** @brief Toggles emulated USB host sleep/wake (no-op when disconnected). */
    void toggleSleep();

    /**
     * @brief Executes a sidebar @p action (local selector, USB command, bench
     *        job or reset-while-holding-button).
     * @param action Action from a click or scripted `--press`.
     * @param nowMs  Current monotonic host timestamp in milliseconds.
     * @return Zero or more @ref embr::sim::PanelCommand values to forward to
     *         the panel bridge (e.g. pressing `holdButtonId`).
     */
    [[nodiscard]] std::vector<embr::sim::PanelCommand>
    execute(SidebarAction action, uint32_t nowMs);

    /**
     * @brief Resolves the enabled sidebar button at (@p x, @p y) and executes
     *        its action.
     */
    [[nodiscard]] std::vector<embr::sim::PanelCommand>
    handleClick(int x, int y, uint32_t nowMs);

    /**
     * @brief Releases any active `ResetHoldingButton` hold whose duration has
     *        elapsed at @p nowMs.
     */
    [[nodiscard]] std::vector<embr::sim::PanelCommand> tick(uint32_t nowMs);

    /** @brief Read-only access to the underlying sidebar model. */
    [[nodiscard]] const BenchSidebar &sidebar() const
    {
        return *m_pSidebar;
    }

  private:
    BenchHostConfig                         m_config;
    std::vector<std::filesystem::path>      m_packages;
    std::unique_ptr<embr::sim::UsbHostLink> m_pUsb;
    std::unique_ptr<FirmwareBench>          m_pBench;
    std::unique_ptr<BenchSidebar>           m_pSidebar;
    bool                                    m_bHoldingButton  = false;
    uint32_t                                m_releaseButtonAt = 0U;
};

/** @} */

} // namespace embr::boot
