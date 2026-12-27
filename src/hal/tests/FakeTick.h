/**
 * @file FakeTick.h
 * @brief The tick that the shared code under test measures by: it stands still unless a
 *        test moves it.
 */

#pragma once

/* ==== Standard Library Includes =========================================== */
#include <cstdint>

namespace embr::hal::test
{

/** @brief What embrHalSystemGetTickMs() returns. */
extern uint32_t nowMs;

} // namespace embr::hal::test
