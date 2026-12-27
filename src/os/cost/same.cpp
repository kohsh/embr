/**
 * @file same.cpp
 * @brief same.c in C++, for `embr.py --run os-cost`.
 */

/* ==== Library Includes ==================================================== */
#include <embr/os/os.hpp>

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <cstdint>

using namespace std::chrono_literals;
namespace os = embr::os;

namespace
{

struct Reading
{
    std::uint32_t number;
    std::uint32_t value;
};

enum class Lamp : std::uint32_t
{
    Red   = 1U,
    Green = 2U,
};

os::Queue<Reading, 4U> s_readings;
os::Mutex              s_mutex;
os::Semaphore          s_done;
os::EventFlags<Lamp>   s_lamp;
std::uint32_t          s_sum;

} // namespace

/* ==== Function Implementations ============================================ */

extern "C" bool
costSend
(
    std::uint32_t value
)
{
    return s_readings.send({.number = value, .value = value}, 10ms) ==
           EMBR_OS_OK;
}

extern "C" void
costReceive()
{
    Reading reading;
    if (s_readings.receive(reading) != EMBR_OS_OK)
    {
        return;
    }
    const os::Guard held(s_mutex);
    s_sum += reading.value;
    (void)s_done.give();
}

extern "C" std::uint32_t
costWait()
{
    return s_lamp.takeAny(s_lamp.flags(Lamp::Red, Lamp::Green), 5ms)
        .value_or(0U);
}
