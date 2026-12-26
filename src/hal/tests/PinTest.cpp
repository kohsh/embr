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
    for (uint32_t port = 0U; port < 256U; port += 51U)
    {
        for (uint32_t number = 0U; number < 256U; number += 51U)
        {
            for (uint32_t function = 0U; function < 256U; function += 51U)
            {
                const auto pin = EMBR_HAL_PIN_MAKE(port, number, function);
                EXPECT_TRUE(embrHalPinIsWired(pin));
                EXPECT_EQ(embrHalPinPort(pin), port);
                EXPECT_EQ(embrHalPinNumber(pin), number);
                EXPECT_EQ(embrHalPinFunction(pin), function);
            }
        }
    }
}
