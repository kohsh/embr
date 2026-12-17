/**
 * @file KnobController.cpp
 * @brief Virtual rotary-knob hit testing, drag-to-detent and timed long-press
 *        state machine.
 * @ingroup embr_sim_panel
 */

/* ==== Library Includes ==================================================== */
#include <embr/sim/panel/KnobController.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <cstdlib>
#include <utility>

namespace embr::sim
{

bool
hitKnob
(
    const KnobWidget &knob,
    int               mx,
    int               my
)
{
    const int dx = mx - knob.cx;
    const int dy = my - knob.cy;
    const int r  = knob.radius + kKnobHitPadding;
    return ((dx * dx) + (dy * dy)) <= (r * r);
}

KnobController::KnobController
(
    std::vector<KnobWidget> knobs
)
: m_knobs(std::move(knobs))
{
}

const KnobWidget *
KnobController::knob
(
    uint8_t id
) const
{
    for (const auto &item : m_knobs)
    {
        if (item.id == id)
        {
            return &item;
        }
    }
    return nullptr;
}

bool
KnobController::isTimedHoldActive() const
{
    return !m_holds.empty();
}

bool
KnobController::isTimedHoldActive
(
    uint8_t id
) const
{
    return std::ranges::any_of(
        m_holds, [id](const TimedHold &hold) { return hold.id == id; }
    );
}

std::vector<PanelCommand>
KnobController::tick
(
    uint32_t nowMs
)
{
    std::vector<PanelCommand> out;
    for (auto it = m_holds.begin(); it != m_holds.end();)
    {
        if (static_cast<int32_t>(nowMs - it->releaseAtMs) >= 0)
        {
            if (KnobWidget *pKnob = findKnob(it->id); pKnob != nullptr)
            {
                pKnob->bPressed = false;
                out.push_back(
                    PanelCommand{
                        .kind  = PanelCommand::Kind::Button,
                        .id    = pKnob->id,
                        .value = 0,
                    }
                );
            }
            it = m_holds.erase(it);
        }
        else
        {
            ++it;
        }
    }
    return out;
}

std::vector<PanelCommand>
KnobController::rotateEncoder
(
    uint8_t encId,
    int8_t  detents
)
{
    std::vector<PanelCommand> out;
    if (detents == 0)
    {
        return out;
    }
    KnobWidget *pKnob = findKnob(encId);
    if (pKnob == nullptr)
    {
        return out;
    }
    pKnob->angleRad += static_cast<float>(detents) * kRadiansPerDetent;
    out.push_back(
        PanelCommand{
            .kind  = PanelCommand::Kind::Encoder,
            .id    = pKnob->id,
            .value = detents,
        }
    );
    return out;
}

std::vector<PanelCommand>
KnobController::setButton
(
    uint8_t btnId,
    bool    bPressed
)
{
    std::vector<PanelCommand> out;
    KnobWidget               *pKnob = findKnob(btnId);
    if (pKnob == nullptr)
    {
        return out;
    }
    if (!bPressed)
    {
        clearHold(btnId);
    }
    pKnob->bPressed = bPressed;
    out.push_back(
        PanelCommand{
            .kind  = PanelCommand::Kind::Button,
            .id    = pKnob->id,
            .value = static_cast<int8_t>(bPressed ? 1 : 0),
        }
    );
    return out;
}

std::vector<PanelCommand>
KnobController::triggerLongPress
(
    uint8_t  btnId,
    uint32_t nowMs,
    uint32_t holdMs
)
{
    KnobWidget *pKnob = findKnob(btnId);
    if (pKnob == nullptr)
    {
        return {};
    }
    pKnob->bPressed = true;
    clearHold(btnId);
    m_holds.push_back(
        TimedHold{
            .id          = btnId,
            .releaseAtMs = nowMs + holdMs,
        }
    );
    return {
        PanelCommand{
            .kind  = PanelCommand::Kind::Button,
            .id    = pKnob->id,
            .value = 1,
        },
    };
}

std::vector<PanelCommand>
KnobController::onMouseWheel
(
    int mx,
    int my,
    int wheelY
)
{
    int8_t step = 0;
    if (wheelY > 0)
    {
        step = 1;
    }
    else if (wheelY < 0)
    {
        step = -1;
    }
    if (step == 0)
    {
        return {};
    }
    for (const auto &item : m_knobs)
    {
        if (hitKnob(item, mx, my))
        {
            return rotateEncoder(
                item.id, static_cast<int8_t>(step * item.wheelSign)
            );
        }
    }
    return {};
}

std::vector<PanelCommand>
KnobController::onMouseDown
(
    int      mx,
    int      my,
    bool     bLeftButton,
    bool     bRightButton,
    uint32_t nowMs
)
{
    if (bLeftButton)
    {
        for (auto &item : m_knobs)
        {
            if (hitKnob(item, mx, my))
            {
                item.bPressed  = true;
                item.bDragging = true;
                item.dragLastY = my;
                item.dragAccum = 0;
                return {
                    PanelCommand{
                        .kind  = PanelCommand::Kind::Button,
                        .id    = item.id,
                        .value = 1,
                    },
                };
            }
        }
    }
    else if (bRightButton)
    {
        for (const auto &item : m_knobs)
        {
            if (item.rightClickLongPressMs > 0U && hitKnob(item, mx, my))
            {
                return triggerLongPress(
                    item.id, nowMs, item.rightClickLongPressMs
                );
            }
        }
    }
    return {};
}

std::vector<PanelCommand>
KnobController::onMouseMove
(
    int my
)
{
    std::vector<PanelCommand> out;
    for (auto &item : m_knobs)
    {
        handleDrag(item, my, out);
    }
    return out;
}

std::vector<PanelCommand>
KnobController::onMouseUp
(
    bool bLeftButton
)
{
    std::vector<PanelCommand> out;
    if (!bLeftButton)
    {
        return out;
    }
    for (auto &item : m_knobs)
    {
        if (item.bPressed && !isTimedHoldActive(item.id))
        {
            item.bPressed = false;
            out.push_back(
                PanelCommand{
                    .kind  = PanelCommand::Kind::Button,
                    .id    = item.id,
                    .value = 0,
                }
            );
        }
        item.bDragging = false;
    }
    return out;
}

KnobWidget *
KnobController::findKnob
(
    uint8_t id
)
{
    for (auto &item : m_knobs)
    {
        if (item.id == id)
        {
            return &item;
        }
    }
    return nullptr;
}

void
KnobController::clearHold
(
    uint8_t id
)
{
    std::erase_if(
        m_holds, [id](const TimedHold &hold) { return hold.id == id; }
    );
}

void
KnobController::handleDrag
(
    KnobWidget                &knob,
    int                        my,
    std::vector<PanelCommand> &out
)
{
    if (!knob.bDragging)
    {
        return;
    }
    const int dy    = my - knob.dragLastY;
    knob.dragLastY  = my;
    knob.dragAccum += dy;

    if (std::abs(knob.dragAccum) >= kPixelsPerDetent)
    {
        if (knob.bPressed)
        {
            knob.bPressed = false;
            out.push_back(
                PanelCommand{
                    .kind  = PanelCommand::Kind::Button,
                    .id    = knob.id,
                    .value = 0,
                }
            );
        }
        const int rawDetents  = (knob.dragAccum / kPixelsPerDetent) *
                                static_cast<int>(knob.dragSign);
        knob.dragAccum       %= kPixelsPerDetent;
        const auto clamped =
            static_cast<int8_t>(std::clamp(rawDetents, -127, 127));
        if (clamped != 0)
        {
            knob.angleRad += static_cast<float>(clamped) * kRadiansPerDetent;
            out.push_back(
                PanelCommand{
                    .kind  = PanelCommand::Kind::Encoder,
                    .id    = knob.id,
                    .value = clamped,
                }
            );
        }
    }
}

} // namespace embr::sim
