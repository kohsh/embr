/**
 * @file PanelLayout.h
 * @brief Toolkit-free window geometry for a virtual front panel, computed from
 *        the LCD size, knob count and optional sidebar.
 * @ingroup embr_sim_panel
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <cstddef>
#include <cstdint>
#include <vector>

namespace embr::sim
{

/**
 * @addtogroup embr_sim_panel
 * @{
 */

/**
 * @brief Axis-aligned rectangle in window pixels.
 * @since sim_panel 1.1.0
 */
struct PanelRect
{
    int x = 0; /**< Left edge. */
    int y = 0; /**< Top edge. */
    int w = 0; /**< Width. */
    int h = 0; /**< Height. */

    bool operator==(const PanelRect &) const = default;
};

/**
 * @brief Where a front-panel window places its LCD, rotary knobs and optional
 *        sidebar strip.
 *
 * Computed by @ref computePanelLayout() from the panel size so the window
 * scales with the board's LCD. For a 320x240 panel with two knobs it produces
 * a 700x692 enclosure (1020x692 with the sidebar).
 *
 * @since sim_panel 1.1.0
 */
struct PanelLayout
{
    int              scale   = 1; /**< Integer LCD upscaling factor (1 or 2). */
    int              windowW = 0; /**< Total window width. */
    int              windowH = 0; /**< Total window height. */
    int              deckW   = 0; /**< Panel width excluding the sidebar. */
    PanelRect        lcd;         /**< Scaled LCD viewport. */
    int              knobY = 0;   /**< Centre Y of the knob row (0 if none). */
    std::vector<int> knobXs;      /**< Centre X of each knob, left to right. */
    PanelRect        sidebar;     /**< Optional right sidebar; empty if off. */
};

/**
 * @brief Computes window, LCD, knob and optional sidebar geometry for an LCD
 *        of @p lcdWidth x @p lcdHeight pixels.
 *
 * Panels up to 400x300 are shown at 2x, larger ones at 1x. The panel area is
 * at least 700 px wide with a 30 px margin either side of the LCD; when
 * @p knobCount is non-zero the knob row sits 70 px below the LCD and the
 * window ends 176 px below it. With @p bSidebar the window grows by 320 px on
 * the right without shifting the panel area.
 *
 * @param lcdWidth  Panel width in pixels.
 * @param lcdHeight Panel height in pixels.
 * @param knobCount Number of knobs in the row below the LCD (default 2).
 * @param bSidebar  Whether to reserve the 320 px right sidebar strip.
 * @return Computed layout geometry.
 * @since sim_panel 1.1.0
 */
[[nodiscard]] PanelLayout computePanelLayout(
    uint16_t lcdWidth,
    uint16_t lcdHeight,
    size_t   knobCount = 2U,
    bool     bSidebar  = false
);

/** @} */

} // namespace embr::sim
