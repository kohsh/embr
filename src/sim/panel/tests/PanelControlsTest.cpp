/**
 * @file PanelControlsTest.cpp
 * @brief Unit tests for `embr::sim` panel layout, multi-knob input controller
 *        and CLI/script helpers.
 */

/* ==== Library Includes ==================================================== */
#include <embr/sim/panel/KnobController.h>
#include <embr/sim/panel/PanelCli.h>
#include <embr/sim/panel/PanelLayout.h>

/* ==== Third-Party Includes ================================================ */
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <cstdint>
#include <string>
#include <vector>

namespace embr::sim
{

namespace
{

TEST(
    PanelControlsTest,
    LayoutMatchesReferenceTwoKnobEnclosure
)
{
    // 320x240 at 2x with two knobs is the reference 700x692 enclosure.
    const PanelLayout ref = computePanelLayout(320U, 240U, 2U, false);
    EXPECT_EQ(ref.scale, 2);
    EXPECT_EQ(ref.deckW, 700);
    EXPECT_EQ(ref.windowW, 700);
    EXPECT_EQ(ref.windowH, 692);
    EXPECT_EQ(ref.lcd, (PanelRect{.x = 30, .y = 36, .w = 640, .h = 480}));
    EXPECT_EQ(ref.knobY, 586);
    ASSERT_EQ(ref.knobXs.size(), 2U);
    EXPECT_EQ(ref.knobXs[0], 185);
    EXPECT_EQ(ref.knobXs[1], 515);
    EXPECT_EQ(ref.sidebar.w, 0);

    // Adding the sidebar widens the window without shifting the panel area.
    const PanelLayout side = computePanelLayout(320U, 240U, 2U, true);
    EXPECT_EQ(side.deckW, ref.deckW);
    EXPECT_EQ(side.windowW, 1020);
    EXPECT_EQ(side.windowH, ref.windowH);
    EXPECT_EQ(side.lcd, ref.lcd);
    EXPECT_EQ(side.knobXs, ref.knobXs);
    EXPECT_GE(side.sidebar.x, ref.windowW);
    EXPECT_LE(side.sidebar.x + side.sidebar.w, side.windowW);
    EXPECT_LE(side.sidebar.y + side.sidebar.h, side.windowH);
}

TEST(
    PanelControlsTest,
    LayoutAdaptsToLcdSizesAndKnobCounts
)
{
    struct Case
    {
        uint16_t w;
        uint16_t h;
        int      scale;
    };
    for (const Case &c : {
             Case{.w = 240U, .h = 240U, .scale = 2},
             Case{.w = 400U, .h = 300U, .scale = 2},
             Case{.w = 480U, .h = 320U, .scale = 1},
             Case{.w = 800U, .h = 480U, .scale = 1},
         })
    {
        const PanelLayout lay = computePanelLayout(c.w, c.h, 2U, false);
        EXPECT_EQ(lay.scale, c.scale);
        EXPECT_EQ(lay.lcd.w, c.w * c.scale);
        EXPECT_EQ(lay.lcd.h, c.h * c.scale);
        EXPECT_GE(lay.lcd.x, 30);
        EXPECT_EQ(lay.lcd.x, lay.deckW - (lay.lcd.x + lay.lcd.w));
        EXPECT_GE(lay.windowW, 700);
        const int r = 42 + kKnobHitPadding;
        EXPECT_GT(lay.knobY - r, lay.lcd.y + lay.lcd.h);
        EXPECT_LT(lay.knobY + r, lay.windowH);
        EXPECT_LT(lay.knobXs[0] + r, lay.knobXs[1] - r);
    }

    const PanelLayout zeroKnobs = computePanelLayout(320U, 240U, 0U, false);
    EXPECT_TRUE(zeroKnobs.knobXs.empty());
    EXPECT_EQ(zeroKnobs.knobY, 0);
    EXPECT_LT(zeroKnobs.windowH, 692);

    const PanelLayout oneKnob = computePanelLayout(320U, 240U, 1U, false);
    ASSERT_EQ(oneKnob.knobXs.size(), 1U);
    EXPECT_EQ(oneKnob.knobXs[0], oneKnob.deckW / 2);

    const PanelLayout threeKnobs = computePanelLayout(320U, 240U, 3U, false);
    ASSERT_EQ(threeKnobs.knobXs.size(), 3U);
    EXPECT_LT(threeKnobs.knobXs[0], threeKnobs.knobXs[1]);
    EXPECT_LT(threeKnobs.knobXs[1], threeKnobs.knobXs[2]);
}

TEST(
    PanelControlsTest,
    KnobControllerWheelDragClickAndLongPress
)
{
    const PanelLayout lay = computePanelLayout(320U, 240U, 2U, false);
    const KnobWidget  k1{
        .id                    = 1U,
        .cx                    = lay.knobXs[0],
        .cy                    = lay.knobY,
        .title                 = "K1",
        .subtitle              = "NAV",
        .wheelSign             = -1,
        .dragSign              = 1,
        .rightClickLongPressMs = kDefaultLongPressMs,
    };
    const KnobWidget k2{
        .id        = 2U,
        .cx        = lay.knobXs[1],
        .cy        = lay.knobY,
        .title     = "K2",
        .subtitle  = "VAL",
        .wheelSign = 1,
        .dragSign  = -1,
    };
    KnobController ctrl({k1, k2});

    // Hit testing inside vs outside padded radius.
    EXPECT_TRUE(hitKnob(k1, k1.cx, k1.cy));
    EXPECT_TRUE(hitKnob(k1, k1.cx + k1.radius + kKnobHitPadding, k1.cy));
    EXPECT_FALSE(hitKnob(k1, k1.cx + k1.radius + kKnobHitPadding + 1, k1.cy));

    // Wheel up applies each knob's wheelSign.
    const auto w1 = ctrl.onMouseWheel(k1.cx, k1.cy, 1);
    ASSERT_EQ(w1.size(), 1U);
    EXPECT_EQ(w1[0], (PanelCommand{PanelCommand::Kind::Encoder, 1U, -1}));

    const auto w2 = ctrl.onMouseWheel(k2.cx, k2.cy, 1);
    ASSERT_EQ(w2.size(), 1U);
    EXPECT_EQ(w2[0], (PanelCommand{PanelCommand::Kind::Encoder, 2U, 1}));

    // Pure click on K1: press on down, release on up.
    const auto down1 = ctrl.onMouseDown(k1.cx, k1.cy, true, false, 100U);
    ASSERT_EQ(down1.size(), 1U);
    EXPECT_EQ(down1[0], (PanelCommand{PanelCommand::Kind::Button, 1U, 1}));
    ASSERT_NE(ctrl.knob(1U), nullptr);
    EXPECT_TRUE(ctrl.knob(1U)->bPressed);

    const auto up1 = ctrl.onMouseUp(true);
    ASSERT_EQ(up1.size(), 1U);
    EXPECT_EQ(up1[0], (PanelCommand{PanelCommand::Kind::Button, 1U, 0}));
    EXPECT_FALSE(ctrl.knob(1U)->bPressed);

    // Click-and-drag upward on K2 cancels press first, then emits detents.
    const auto down2 = ctrl.onMouseDown(k2.cx, k2.cy, true, false, 200U);
    ASSERT_EQ(down2.size(), 1U);
    EXPECT_EQ(down2[0], (PanelCommand{PanelCommand::Kind::Button, 2U, 1}));

    const auto drag2 = ctrl.onMouseMove(k2.cy - (kPixelsPerDetent * 2));
    ASSERT_EQ(drag2.size(), 2U);
    EXPECT_EQ(drag2[0], (PanelCommand{PanelCommand::Kind::Button, 2U, 0}));
    EXPECT_EQ(drag2[1], (PanelCommand{PanelCommand::Kind::Encoder, 2U, 2}));
    EXPECT_FALSE(ctrl.knob(2U)->bPressed);
    EXPECT_TRUE(ctrl.onMouseUp(true).empty());

    // Right-click triggers timed hold only on knobs configured for it.
    EXPECT_TRUE(ctrl.onMouseDown(k2.cx, k2.cy, false, true, 900U).empty());
    const auto hold = ctrl.onMouseDown(k1.cx, k1.cy, false, true, 1000U);
    ASSERT_EQ(hold.size(), 1U);
    EXPECT_EQ(hold[0], (PanelCommand{PanelCommand::Kind::Button, 1U, 1}));
    EXPECT_TRUE(ctrl.isTimedHoldActive());
    EXPECT_TRUE(ctrl.isTimedHoldActive(1U));
    EXPECT_FALSE(ctrl.isTimedHoldActive(2U));
    EXPECT_TRUE(ctrl.tick(1849U).empty());

    const auto rel = ctrl.tick(1850U);
    ASSERT_EQ(rel.size(), 1U);
    EXPECT_EQ(rel[0], (PanelCommand{PanelCommand::Kind::Button, 1U, 0}));
    EXPECT_FALSE(ctrl.isTimedHoldActive());
    EXPECT_FALSE(ctrl.knob(1U)->bPressed);

    // Direct setButton + invalid channel guard.
    EXPECT_EQ(ctrl.setButton(1U, true).size(), 1U);
    EXPECT_EQ(ctrl.setButton(1U, false).size(), 1U);
    EXPECT_TRUE(ctrl.setButton(9U, true).empty());
    EXPECT_EQ(ctrl.knob(9U), nullptr);
}

TEST(
    PanelControlsTest,
    ParsesCliOptionsTimedStepsAndWrapsText
)
{
    EXPECT_EQ(parsePortArg("9100", 80U), 9100U);
    EXPECT_EQ(parsePortArg("70000", 80U), 80U);
    EXPECT_EQ(parsePortArg("abc", 80U), 80U);

    std::string what;
    uint32_t    atMs = 0U;
    EXPECT_TRUE(parseTimedArg("touch@1200", what, atMs));
    EXPECT_EQ(what, "touch");
    EXPECT_EQ(atMs, 1200U);
    EXPECT_FALSE(parseTimedArg("@1200", what, atMs, false));
    EXPECT_TRUE(parseTimedArg("@1200", what, atMs, true));
    EXPECT_EQ(what, "");
    EXPECT_EQ(atMs, 1200U);

    const char *const kArgv[] = {
        "panel",      "--host",     "10.0.0.2",     "--port",    "9200",
        "--usb-port", "9102",       "--packages",   "/tmp/pkgs", "--press",
        "touch@500",  "--snapshot", "shot.bmp@700", "--caption", "hi@100",
        "--caption",  "@900",       "--quit-after", "1500",
    };
    PanelSimOptions opts;
    std::string     error;
    ASSERT_TRUE(parsePanelSimOptions(
        static_cast<int>(sizeof(kArgv) / sizeof(kArgv[0])), kArgv, opts, error
    )) << error;
    EXPECT_EQ(opts.host, "10.0.0.2");
    EXPECT_EQ(opts.port, 9200U);
    EXPECT_EQ(opts.usbPort, 9102U);
    EXPECT_EQ(opts.usbDataPort, 9101U);
    EXPECT_EQ(opts.packageDir, "/tmp/pkgs");
    ASSERT_EQ(opts.steps.size(), 5U);

    const auto due = takeDueSteps(opts.steps, 700U);
    ASSERT_EQ(due.size(), 3U);
    EXPECT_EQ(due[0].kind, TimedStep::Kind::Press);
    EXPECT_EQ(due[0].value, "touch");
    EXPECT_EQ(due[1].kind, TimedStep::Kind::Snapshot);
    EXPECT_EQ(due[2].kind, TimedStep::Kind::Caption);
    EXPECT_EQ(opts.steps.size(), 2U);

    const char *const kBadArgv[] = {"panel", "--press", "badformat"};
    PanelSimOptions   badOpts;
    EXPECT_FALSE(parsePanelSimOptions(3, kBadArgv, badOpts, error));
    EXPECT_FALSE(error.empty());

    const auto wrapped = wrapPanelText("alpha beta gamma delta", 10U, 2U);
    ASSERT_EQ(wrapped.size(), 2U);
    EXPECT_EQ(wrapped[0], "alpha beta");
    EXPECT_EQ(wrapped[1], "gamma");
}

} // namespace

} // namespace embr::sim
