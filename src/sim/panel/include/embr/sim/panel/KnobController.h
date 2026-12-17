/**
 * @file KnobController.h
 * @brief Toolkit-free rotary-knob geometry, drag-to-detent conversion and
 *        timed long-press state machine.
 * @ingroup embr_sim_panel
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/sim/panel/PanelProtocol.h>

/* ==== Standard Library Includes =========================================== */
#include <cstdint>
#include <string>
#include <vector>

namespace embr::sim
{

/**
 * @addtogroup embr_sim_panel
 * @{
 */

/**
 * @brief Default angular step per rotary detent (radians) for visual rotation.
 * @since sim_panel 1.1.0
 */
inline constexpr float kRadiansPerDetent = 0.35F;

/**
 * @brief Vertical drag distance (pixels) required to emit one encoder detent.
 * @since sim_panel 1.1.0
 */
inline constexpr int kPixelsPerDetent = 12;

/**
 * @brief Extra circular hit-testing padding (pixels) around a knob's radius.
 * @since sim_panel 1.1.0
 */
inline constexpr int kKnobHitPadding = 8;

/**
 * @brief Default hold duration (ms) for a timed long-press shortcut.
 * @since sim_panel 1.1.0
 */
inline constexpr uint32_t kDefaultLongPressMs = 850U;

/**
 * @brief Geometry, configuration and interaction state of a virtual rotary
 *        encoder knob with an integrated pushbutton.
 * @since sim_panel 1.1.0
 */
struct KnobWidget
{
    uint8_t     id     = 1U;    /**< Encoder/button channel id. */
    int         cx     = 0;     /**< Centre X in window pixels. */
    int         cy     = 0;     /**< Centre Y in window pixels. */
    int         radius = 42;    /**< Cap radius in pixels. */
    std::string title;          /**< Primary label beneath knob. */
    std::string subtitle;       /**< Secondary hint beneath knob. */
    int8_t      wheelSign = 1;  /**< Detent sign for wheel-up (+1/-1). */
    int8_t      dragSign  = -1; /**< Detent sign for drag-down (+1/-1). */
    uint32_t rightClickLongPressMs = 0U; /**< Right-click hold ms (0 = off). */
    float    angleRad              = -1.5707963F; /**< Pointer angle (rad). */
    bool     bPressed              = false;       /**< Pushbutton asserted. */
    bool     bDragging             = false;       /**< Vertical drag active. */
    int      dragLastY             = 0;           /**< Previous drag Y. */
    int      dragAccum             = 0;           /**< Sub-detent drag px. */
};

/**
 * @brief Circular hit test against @p knob (including @ref kKnobHitPadding).
 * @since sim_panel 1.1.0
 */
[[nodiscard]] bool hitKnob(const KnobWidget &knob, int mx, int my);

/**
 * @brief Deterministic input controller for any number of virtual front-panel
 *        rotary knobs.
 *
 * Host-side digital twin counterpart to `embr::drv_encoder`
 * (`src/drv/encoder/`) and `renode/models/EmbrQuadEncoder.cs`: translates
 * wheel, click-and-drag, direct keyboard commands and timed long-press holds
 * into ordered @ref PanelCommand lists ready for @ref RenodeBridgeClient.
 *
 * @since sim_panel 1.1.0
 */
class KnobController
{
  public:
    /** @brief Creates a controller managing @p knobs. */
    explicit KnobController(std::vector<KnobWidget> knobs = {});

    /** @brief Read-only view of all managed knobs, in construction order. */
    [[nodiscard]] const std::vector<KnobWidget> &knobs() const
    {
        return m_knobs;
    }

    /** @brief Finds a knob by channel @p id, or nullptr if absent. */
    [[nodiscard]] const KnobWidget *knob(uint8_t id) const;

    /** @brief True while any knob has a timed long-press counting down. */
    [[nodiscard]] bool isTimedHoldActive() const;

    /** @brief True while channel @p id has a timed long-press counting down. */
    [[nodiscard]] bool isTimedHoldActive(uint8_t id) const;

    /**
     * @brief Advances timed long-press holds and releases any whose deadline
     *        has elapsed at @p nowMs.
     */
    [[nodiscard]] std::vector<PanelCommand> tick(uint32_t nowMs);

    /**
     * @brief Rotates channel @p encId by @p detents and updates its visual
     *        angle.
     */
    [[nodiscard]] std::vector<PanelCommand>
    rotateEncoder(uint8_t encId, int8_t detents);

    /**
     * @brief Asserts or releases channel @p btnId's pushbutton (cancelling any
     *        active timed hold on release).
     */
    [[nodiscard]] std::vector<PanelCommand>
    setButton(uint8_t btnId, bool bPressed);

    /**
     * @brief Presses channel @p btnId and schedules its release after
     *        @p holdMs milliseconds (via @ref tick()).
     */
    [[nodiscard]] std::vector<PanelCommand> triggerLongPress(
        uint8_t  btnId,
        uint32_t nowMs,
        uint32_t holdMs = kDefaultLongPressMs
    );

    /**
     * @brief Handles a mouse wheel event at (@p mx, @p my) with vertical delta
     *        @p wheelY, applying the hit knob's `wheelSign`.
     */
    [[nodiscard]] std::vector<PanelCommand>
    onMouseWheel(int mx, int my, int wheelY);

    /**
     * @brief Handles a mouse button press at (@p mx, @p my).
     *
     * Left-click starts a press + potential vertical drag on the hit knob;
     * right-click triggers @ref triggerLongPress() if the hit knob sets
     * `rightClickLongPressMs > 0`.
     */
    [[nodiscard]] std::vector<PanelCommand> onMouseDown(
        int      mx,
        int      my,
        bool     bLeftButton,
        bool     bRightButton,
        uint32_t nowMs
    );

    /**
     * @brief Handles vertical mouse motion while dragging a knob. Once drag
     *        reaches @ref kPixelsPerDetent, any pending click press is released
     *        first so the gesture acts purely as rotation.
     */
    [[nodiscard]] std::vector<PanelCommand> onMouseMove(int my);

    /** @brief Handles mouse button release. */
    [[nodiscard]] std::vector<PanelCommand> onMouseUp(bool bLeftButton);

  private:
    /** @brief Pending timed button release. @since sim_panel 1.1.0 */
    struct TimedHold
    {
        uint8_t  id          = 0U;
        uint32_t releaseAtMs = 0U;
    };

    KnobWidget *findKnob(uint8_t id);
    void        clearHold(uint8_t id);
    static void
    handleDrag(KnobWidget &knob, int my, std::vector<PanelCommand> &out);

    std::vector<KnobWidget> m_knobs;
    std::vector<TimedHold>  m_holds;
};

/** @} */

} // namespace embr::sim
