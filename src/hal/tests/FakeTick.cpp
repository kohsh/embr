/**
 * @file FakeTick.cpp
 * @brief The HAL's tick, as the tests set it.
 */

/* ==== Application Includes ================================================ */
#include "FakeTick.h"

/* ==== Library Includes ==================================================== */
#include <embr/hal/system.h>

namespace embr::hal::test
{

uint32_t nowMs = 0U;

} // namespace embr::hal::test

uint32_t
embrHalSystemGetTickMs()
{
    return embr::hal::test::nowMs;
}
