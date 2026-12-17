/**
 * @file PanelLayout.cpp
 * @brief Front-panel window geometry derived from LCD size and knob count.
 * @ingroup embr_sim_panel
 */

/* ==== Library Includes ==================================================== */
#include <embr/sim/panel/PanelLayout.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <cstddef>

namespace embr::sim
{

namespace
{

constexpr int kMinDeckW    = 700; /**< Room for the status strip and knobs. */
constexpr int kSideMargin  = 30;  /**< Gap either side of the LCD bezel. */
constexpr int kLcdTop      = 36;  /**< Below the status strip. */
constexpr int kKnobBelow   = 70;  /**< LCD bottom to knob centres. */
constexpr int kWindowBelow = 176; /**< LCD bottom to window bottom (knobs). */
constexpr int kNoKnobBelow = 40; /**< LCD bottom to window bottom (no knobs). */
constexpr int kKnobSpread  = 165; /**< Offset from centre for a 2-knob pair. */
constexpr int kKnobEdgePad = 80;  /**< Margin for 3+ evenly spaced knobs. */
constexpr int kMax2xWidth  = 400; /**< Widest panel still shown at 2x. */
constexpr int kMax2xHeight = 300; /**< Tallest panel still shown at 2x. */
constexpr int kSidebarW    = 320; /**< The sidebar strip width. */
constexpr int kSidebarPad  = 10;  /**< Inner horizontal margin of sidebar. */

} // namespace

PanelLayout
computePanelLayout
(
    uint16_t lcdWidth,
    uint16_t lcdHeight,
    size_t   knobCount,
    bool     bSidebar
)
{
    PanelLayout layout;
    layout.scale =
        ((lcdWidth <= kMax2xWidth) && (lcdHeight <= kMax2xHeight)) ? 2 : 1;

    layout.lcd.w = static_cast<int>(lcdWidth) * layout.scale;
    layout.lcd.h = static_cast<int>(lcdHeight) * layout.scale;

    layout.deckW = std::max(kMinDeckW, layout.lcd.w + (2 * kSideMargin));
    layout.lcd.x = (layout.deckW - layout.lcd.w) / 2;
    layout.lcd.y = kLcdTop;

    const int lcdBottom = layout.lcd.y + layout.lcd.h;
    if (knobCount > 0U)
    {
        layout.windowH = lcdBottom + kWindowBelow;
        layout.knobY   = lcdBottom + kKnobBelow;
        layout.knobXs.reserve(knobCount);
        if (knobCount == 1U)
        {
            layout.knobXs.push_back(layout.deckW / 2);
        }
        else if (knobCount == 2U)
        {
            layout.knobXs.push_back((layout.deckW / 2) - kKnobSpread);
            layout.knobXs.push_back((layout.deckW / 2) + kKnobSpread);
        }
        else
        {
            const int span = std::max(0, layout.deckW - (2 * kKnobEdgePad));
            const int last = static_cast<int>(knobCount - 1U);
            for (size_t i = 0U; i < knobCount; ++i)
            {
                const int offset = (span * static_cast<int>(i)) / last;
                layout.knobXs.push_back(kKnobEdgePad + offset);
            }
        }
    }
    else
    {
        layout.windowH = lcdBottom + kNoKnobBelow;
    }

    layout.windowW = layout.deckW;
    if (bSidebar)
    {
        layout.sidebar = PanelRect{
            .x = layout.deckW + kSidebarPad,
            .y = kLcdTop - 4,
            .w = kSidebarW - (2 * kSidebarPad),
            .h = layout.windowH - kLcdTop,
        };
        layout.windowW += kSidebarW;
    }
    return layout;
}

} // namespace embr::sim
