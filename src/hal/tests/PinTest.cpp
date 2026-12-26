/**
 * @file PinTest.cpp
 * @brief Unit tests for `embr/hal/pin.h`.
 */

/* ==== Library Includes ==================================================== */
#include <embr/hal/gpio.h>
#include <embr/hal/pin.h>
#include <gtest/gtest.h>

/* ==== Tests =============================================================== */

TEST(
    HalPinTest,
    PinZeroIsAPin
)
{
    const embrHalPin_t pin = EMBR_HAL_PIN(0);
    EXPECT_TRUE(embrHalPinIsWired(pin));
    EXPECT_NE(pin, EMBR_HAL_PIN_NONE);
    EXPECT_EQ(embrHalPinNumber(pin), 0U);
}

TEST(
    HalPinTest,
    AFieldLeftOutIsNoPin
)
{
    const embrHalGpioConfig_t cfg = {};
    EXPECT_FALSE(embrHalPinIsWired(cfg.pin));
    EXPECT_FALSE(embrHalPinIsWired(EMBR_HAL_PIN_NONE));
}

TEST(
    HalPinTest,
    KeepsPortNumberAndFunctionApart
)
{
    // Every value of each field, the others changing at other speeds.
    for (uint32_t i = 0U; i < 4096U; ++i)
    {
        const uint32_t port     = i & 0xFFU;
        const uint32_t number   = (i * 7U) & 0xFFU;
        const uint32_t function = (i >> 4U) & 0xFFU;
        const auto     pin      = EMBR_HAL_PIN_MAKE(port, number, function);
        ASSERT_TRUE(embrHalPinIsWired(pin));
        ASSERT_EQ(embrHalPinPort(pin), port);
        ASSERT_EQ(embrHalPinNumber(pin), number);
        ASSERT_EQ(embrHalPinFunction(pin), function);
    }
}
