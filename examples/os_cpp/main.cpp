/**
 * @file main.cpp
 * @brief The OS interface from C++: a sensor task, a filter, and a lamp that shows the result,
 *        all in memory that the linker has laid out.
 */

/* ==== Library Includes ==================================================== */
#include <embr/example/example.h>
#include <embr/hal/system.h>
#include <embr/os/os.hpp>

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <cstdint>

using namespace std::chrono_literals;
namespace os = embr::os;

namespace
{

/* ==== Types =============================================================== */

struct Reading
{
    std::uint32_t number;
    std::uint32_t value;
};

/* ==== Constants =========================================================== */

constexpr std::uint32_t kReadings   = 50U;
constexpr auto          kEvery      = 4ms;
constexpr std::size_t   kStackBytes = 2048U;

/* ==== Static Variables ==================================================== */

// Their constructors run before main(), and so before the kernel.
os::Queue<Reading, 4U> s_readings;
os::Mutex              s_mutex;
std::uint32_t          s_sum = 0U; // Under s_mutex
os::Clock::duration    s_took{};   // The sensor task's, until it has ended
os::Semaphore          s_done;
os::Task<kStackBytes>  s_sensor;
os::Task<kStackBytes>  s_filter;
os::Task<kStackBytes>  s_judge;

/* ==== Tasks =============================================================== */

void
sense
(
    void * /*pArg*/
)
{
    const auto start = os::Clock::now();
    auto       next  = start;
    for (std::uint32_t i = 0U; i < kReadings; ++i)
    {
        next += kEvery;
        (void)os::sleepFor(next - os::Clock::now());
        embrExampleRequire(
            s_readings.send({.number = i, .value = i * 2U}) == EMBR_OS_OK,
            "not sent"
        );
    }
    s_took = os::Clock::now() - start;
}

void
filter
(
    void * /*pArg*/
)
{
    std::uint32_t expected = 0U;
    while (const auto reading = s_readings.receive(1s))
    {
        embrExampleRequire(reading->number == expected, "out of order");
        const os::Guard held(s_mutex);
        s_sum += reading->value;
        if (++expected == kReadings)
        {
            break;
        }
    }
    (void)s_done.give();
}

void
judge
(
    void * /*pArg*/
)
{
    embrExampleRequire(s_done.take(5s) == EMBR_OS_OK, "never done");
    embrExampleRequire(
        s_sensor.join(1s) == EMBR_OS_OK && s_filter.join(1s) == EMBR_OS_OK,
        "still running"
    );
    const os::Guard held(s_mutex);
    embrExamplePrintValue("sum", s_sum);
    embrExamplePrintValue("ms", static_cast<std::uint32_t>(s_took.count()));
    embrExampleRequire(
        s_sum == kReadings * (kReadings - 1U), "a reading is missing"
    );
    embrExampleRequire(
        s_took >= kEvery * kReadings && s_took < kEvery * (kReadings + 3U),
        "the pace is wrong"
    );
    embrExamplePass();
}

} // namespace

/* ==== Function Implementations ============================================ */

// Built as freestanding, where main() is a function like any other.
extern "C" int
main()
{
    embrExampleInit("os_cpp");
    embrExampleRequire(
        s_judge.start(
            {.pName = "judge", .priority = EMBR_OS_PRIORITY_HIGH}, judge
        ) == EMBR_OS_OK &&
            s_filter.start({.pName = "filter"}, filter) == EMBR_OS_OK,
        "no tasks"
    );
    // For the bug where making a task, or a mutex, before the kernel runs stops the tick.
    const std::uint32_t before = embrHalSystemGetTickMs();
    embrHalSystemDelayMs(20U);
    embrExampleRequire(
        embrHalSystemGetTickMs() - before >= 19U, "the tick stands still"
    );
    embrExampleRequire(
        s_sensor.start({.pName = "sensor"}, sense) == EMBR_OS_OK, "no sensor"
    );
    embrExampleRequire(embrOsKernelRun() == EMBR_OS_OK, "no kernel");
    return 0;
}
