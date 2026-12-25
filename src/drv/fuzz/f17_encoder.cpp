/**
 * @file f17_encoder.cpp
 * @brief F-17 fuzzer: rotary encoder quadrature accumulator across
 *        wrap-around, button debouncer, and `maxEvents` bound.
 */

/* ==== Application Includes ================================================ */
#include "DriverFakes.h"

/* ==== Library Includes ==================================================== */
#include <embr/drv/encoder/encoder.h>
#include <fuzzer/FuzzedDataProvider.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace
{

using embr::drv::test::FakeGpio;
using embr::drv::test::FakeQuadTimer;

constexpr size_t kEventCap = 8U;

struct EncoderModel
{
    int32_t  countsPerDetent  = 4;
    uint32_t debounceMs       = 20U;
    uint32_t longPressMs      = 700U;
    bool     bButtonActiveLow = true;
    bool     bEnableLongPress = false;
    bool     bHasButton       = true;

    uint16_t lastCnt         = 0U;
    int32_t  accum           = 0;
    int64_t  totalCounts     = 0;
    int64_t  totalDetents    = 0;
    bool     bRawPrev        = false;
    bool     bStablePressed  = false;
    bool     bLongFired      = false;
    uint32_t debounceElapsed = 0U;
    uint32_t holdMs          = 0U;
};

void
runCleanPressCheck
(
    bool bActiveLow
)
{
    FakeQuadTimer tim;
    FakeGpio      btn;
    btn.bLevel = bActiveLow;
    embrDrvEncoderDev_t          dev{};
    const embrDrvEncoderConfig_t cfg = {
        .pTimerCfg        = nullptr,
        .pButtonCfg       = nullptr,
        .timer            = tim.asHal(),
        .button           = btn.asHal(),
        .countsPerDetent  = 4,
        .debounceMs       = 20U,
        .longPressMs      = 700U,
        .bButtonActiveLow = bActiveLow,
        .bEnableLongPress = true,
    };
    if (!embrDrvEncoderInit(&dev, &cfg))
    {
        std::abort();
    }
    embrDrvEncoderEvent_t ev[4]{};
    // Press, hold 20 ms to debounce, then release and hold 20 ms: exactly 1 short press.
    btn.bLevel         = !bActiveLow;
    int        shorts  = 0;
    int        longs   = 0;
    const auto collect = [&](size_t n)
    {
        for (size_t i = 0U; i < n; ++i)
        {
            if (ev[i].kind == EMBR_DRV_ENCODER_EVENT_SHORT_PRESS)
            {
                ++shorts;
            }
            else if (ev[i].kind == EMBR_DRV_ENCODER_EVENT_LONG_PRESS)
            {
                ++longs;
            }
        }
    };
    collect(embrDrvEncoderPoll(&dev, 5U, ev, 4U));
    collect(embrDrvEncoderPoll(&dev, 20U, ev, 4U));
    btn.bLevel = bActiveLow;
    collect(embrDrvEncoderPoll(&dev, 5U, ev, 4U));
    collect(embrDrvEncoderPoll(&dev, 20U, ev, 4U));
    if ((shorts != 1) || (longs != 0))
    {
        std::abort();
    }
}

void
advanceEncoderOracle
(
    EncoderModel                       &model,
    int32_t                             effCounts,
    uint32_t                            effDebounce,
    uint32_t                            effLong,
    uint16_t                            timCount,
    bool                                bBtnLevel,
    uint32_t                            dt,
    size_t                              cap,
    std::vector<embrDrvEncoderEvent_t> &expected
)
{
    const auto hwDelta  = static_cast<int16_t>(timCount - model.lastCnt);
    model.lastCnt       = timCount;
    model.totalCounts  += hwDelta;
    model.accum        += hwDelta;
    const auto detents  = static_cast<int16_t>(model.accum / effCounts);
    model.accum        -= static_cast<int32_t>(detents) * effCounts;
    model.totalDetents += detents;
    if ((detents != 0) && (expected.size() < cap))
    {
        expected.push_back(
            {.kind = EMBR_DRV_ENCODER_EVENT_ROTATE, .delta = detents}
        );
    }

    if (!model.bHasButton)
    {
        return;
    }

    const bool bRawPressed = (bBtnLevel != model.bButtonActiveLow);
    if (bRawPressed != model.bRawPrev)
    {
        model.bRawPrev        = bRawPressed;
        model.debounceElapsed = 0U;
    }
    else if (model.debounceElapsed < effDebounce)
    {
        model.debounceElapsed += dt;
    }
    if ((model.debounceElapsed >= effDebounce) &&
        (bRawPressed != model.bStablePressed))
    {
        model.bStablePressed = bRawPressed;
        if (bRawPressed)
        {
            model.holdMs     = 0U;
            model.bLongFired = false;
        }
        else
        {
            if (!model.bLongFired && (expected.size() < cap))
            {
                expected.push_back(
                    {
                        .kind  = EMBR_DRV_ENCODER_EVENT_SHORT_PRESS,
                        .delta = 0,
                    }
                );
            }
            model.holdMs     = 0U;
            model.bLongFired = false;
        }
    }
    if (model.bStablePressed && !model.bLongFired && model.bEnableLongPress)
    {
        model.holdMs += dt;
        if (model.holdMs >= effLong)
        {
            model.bLongFired = true;
            if (expected.size() < cap)
            {
                expected.push_back(
                    {
                        .kind  = EMBR_DRV_ENCODER_EVENT_LONG_PRESS,
                        .delta = 0,
                    }
                );
            }
        }
    }
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput // NOLINT(readability-identifier-naming)
    (
        const uint8_t *pData,
        size_t         size
    )
{
    FuzzedDataProvider fdp(pData, size);

    EncoderModel model;
    model.countsPerDetent  = fdp.ConsumeIntegralInRange<int32_t>(0, 16);
    model.debounceMs       = fdp.ConsumeIntegralInRange<uint32_t>(0U, 100U);
    model.longPressMs      = fdp.ConsumeIntegralInRange<uint32_t>(0U, 1500U);
    model.bButtonActiveLow = fdp.ConsumeBool();
    model.bEnableLongPress = fdp.ConsumeBool();
    model.bHasButton       = fdp.ConsumeBool();

    FakeQuadTimer tim;
    FakeGpio      btn;
    btn.bLevel = model.bButtonActiveLow;

    embrDrvEncoderDev_t          dev{};
    const embrDrvEncoderConfig_t cfg = {
        .pTimerCfg        = nullptr,
        .pButtonCfg       = nullptr,
        .timer            = tim.asHal(),
        .button           = model.bHasButton ? btn.asHal() : embrHalGpio_t{},
        .countsPerDetent  = model.countsPerDetent,
        .debounceMs       = model.debounceMs,
        .longPressMs      = model.longPressMs,
        .bButtonActiveLow = model.bButtonActiveLow,
        .bEnableLongPress = model.bEnableLongPress,
    };
    if (!embrDrvEncoderInit(&dev, &cfg))
    {
        std::abort();
    }

    const int32_t effCounts =
        (model.countsPerDetent > 0) ? model.countsPerDetent : 4;
    const uint32_t effDebounce =
        (model.debounceMs > 0U) ? model.debounceMs : 20U;
    const uint32_t effLong =
        (model.longPressMs > 0U) ? model.longPressMs : 700U;

    const auto steps = fdp.ConsumeIntegralInRange<size_t>(0U, 64U);
    for (size_t s = 0U; (s < steps) && (fdp.remaining_bytes() > 0U); ++s)
    {
        const auto stepDelta = fdp.ConsumeIntegralInRange<int16_t>(-1000, 1000);
        tim.count =
            static_cast<uint16_t>(static_cast<int32_t>(tim.count) + stepDelta);
        btn.bLevel     = fdp.ConsumeBool();
        const auto dt  = fdp.ConsumeIntegralInRange<uint32_t>(0U, 2000U);
        const auto cap = fdp.ConsumeIntegralInRange<size_t>(0U, kEventCap);

        std::vector<embrDrvEncoderEvent_t> events(
            kEventCap + 2U, embrDrvEncoderEvent_t{
                                .kind  = EMBR_DRV_ENCODER_EVENT_LONG_PRESS,
                                .delta = 0x7777,
                            }
        );
        const size_t n = embrDrvEncoderPoll(
            &dev, dt, cap == 0U ? nullptr : events.data(), cap
        );
        if (n > cap)
        {
            std::abort();
        }
        // Canary check past cap.
        for (size_t i = cap; i < events.size(); ++i)
        {
            if ((events[i].kind != EMBR_DRV_ENCODER_EVENT_LONG_PRESS) ||
                (events[i].delta != 0x7777))
            {
                std::abort();
            }
        }

        if (cap == 0U)
        {
            continue;
        }

        // Advance independent model and compare event-for-event.
        std::vector<embrDrvEncoderEvent_t> expected;
        advanceEncoderOracle(
            model, effCounts, effDebounce, effLong, tim.count, btn.bLevel, dt,
            cap, expected
        );

        if (n != expected.size())
        {
            std::abort();
        }
        for (size_t i = 0U; i < n; ++i)
        {
            if ((events[i].kind != expected[i].kind) ||
                (events[i].delta != expected[i].delta))
            {
                std::abort();
            }
        }
        if (((model.totalDetents * effCounts) + model.accum) !=
            model.totalCounts)
        {
            std::abort();
        }
        if (std::abs(model.accum) >= effCounts)
        {
            std::abort();
        }
    }

    runCleanPressCheck(model.bButtonActiveLow);
    return 0;
}
