/**
 * @file CppTest.cpp
 * @brief `embr/os/os.hpp`: that it calls what it says, keeps to `std::chrono`, and works with
 *        the standard library's locks. What the objects themselves do is the contract's.
 */

/* ==== Library Includes ==================================================== */
#include <embr/os/os.hpp>
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <mutex>

using namespace std::chrono_literals;
namespace os = embr::os;

namespace
{

constexpr std::size_t kStack = 4096U;

/** @brief A value without a constructor that takes nothing. */
struct Reading
{
    constexpr explicit Reading(
        int number
    )
    : value(number)
    {
    }
    int value;
};

constexpr Reading kNone(-1);

enum class Flag : std::uint8_t
{
    Red   = 1U,
    Green = 2U,
    Blue  = 4U,
};

} // namespace

TEST(
    OsCpp,
    WaitsRoundUpAndNeverBecomeForEver
)
{
    EXPECT_EQ(os::Wait(0ms).ms(), 0U);
    EXPECT_EQ(os::Wait(-5ms).ms(), 0U);
    EXPECT_EQ(os::Wait(1us).ms(), 1U);
    EXPECT_EQ(os::Wait(1500us).ms(), 2U);
    EXPECT_EQ(os::Wait(2s).ms(), 2000U);
    EXPECT_EQ(os::Wait(999ns).ms(), 1U);
    EXPECT_EQ(os::Wait(std::chrono::duration<double>(0.0101)).ms(), 11U);
    EXPECT_EQ(
        os::Wait(std::chrono::duration<float>(1e30F)).ms(),
        EMBR_OS_WAIT_FOREVER - 1U
    );
    EXPECT_EQ(
        os::Wait(std::chrono::nanoseconds::max()).ms(),
        EMBR_OS_WAIT_FOREVER - 1U
    );
    static_assert(os::Wait(3min).ms() == 180000U);
    EXPECT_EQ(os::Wait(100h * 24 * 365).ms(), EMBR_OS_WAIT_FOREVER - 1U);
    EXPECT_EQ(os::Wait(os::kForever).ms(), EMBR_OS_WAIT_FOREVER);
    const auto before = os::Clock::now();
    EXPECT_EQ(os::sleepFor(20ms), EMBR_OS_OK);
    EXPECT_GE(os::Clock::now() - before, 20ms);
}

TEST(
    OsCpp,
    TheStandardLocksTakeAMutex
)
{
    static os::Mutex          first;
    static os::RecursiveMutex second;
    static os::Task<kStack>   other;
    static std::atomic<int>   tried{0};
    const auto                body = []
    {
        tried += first.try_lock() ? 100 : 1;
        tried += first.try_lock_for(5ms) ? 100 : 1;
    };
    {
        const std::scoped_lock held(first, second);
        const std::unique_lock again(second, std::try_to_lock);
        EXPECT_TRUE(again.owns_lock());
        ASSERT_EQ(other.start({.pName = "other"}, body), EMBR_OS_OK);
        ASSERT_EQ(other.join(5s), EMBR_OS_OK);
        EXPECT_EQ(tried, 2);
    }
    ASSERT_TRUE(first.try_lock());
    first.unlock();
}

TEST(
    OsCpp,
    AMutexTakenTwiceStopsTheProgram
)
{
    EXPECT_DEATH(
        {
            static os::Mutex mutex;
            mutex.lock();
            mutex.lock();
        },
        ""
    );
}

TEST(
    OsCpp,
    QueuesHandOutWhatWentIn
)
{
    static os::Queue<Reading, 2U> queue;
    EXPECT_FALSE(queue.receive(1ms).has_value());
    EXPECT_FALSE(queue.peek().has_value());
    EXPECT_EQ(queue.send(Reading(7)), EMBR_OS_OK);
    EXPECT_EQ(queue.sendFirst(Reading(6)), EMBR_OS_OK);
    EXPECT_EQ(queue.send(Reading(8), 1ms), EMBR_OS_TIMEOUT);
    EXPECT_EQ(queue.count(), 2U);
    EXPECT_EQ(queue.room(), 0U);
    EXPECT_EQ(queue.peek().value_or(kNone).value, 6);
    EXPECT_EQ(queue.receive().value_or(kNone).value, 6);
    EXPECT_EQ(queue.receive().value_or(kNone).value, 7);

    Reading into(0);
    EXPECT_EQ(queue.receive(into, 1ms), EMBR_OS_TIMEOUT);
    EXPECT_EQ(queue.send(Reading(9)), EMBR_OS_OK);
    EXPECT_EQ(queue.receive(into), EMBR_OS_OK);
    EXPECT_EQ(into.value, 9);

    static os::Queue<int, 1U> latest;
    EXPECT_EQ(latest.overwrite(1), EMBR_OS_OK);
    EXPECT_EQ(latest.overwrite(2), EMBR_OS_OK);
    EXPECT_EQ(latest.receive(), 2);
}

TEST(
    OsCpp,
    EventsAreFlagsOfAnEnum
)
{
    using Lamp = os::EventFlags<Flag>;
    static Lamp lamp;
    EXPECT_FALSE(lamp.waitAny(Lamp::flags(Flag::Red), 1ms).has_value());
    EXPECT_EQ(lamp.set(Lamp::flags(Flag::Red, Flag::Blue)), EMBR_OS_OK);
    EXPECT_FALSE(
        lamp.takeAll(Lamp::flags(Flag::Red, Flag::Green), 1ms).has_value()
    );
    const auto seen = lamp.waitAny(Lamp::flags(Flag::Red, Flag::Green));
    ASSERT_TRUE(seen.has_value());
    EXPECT_TRUE(Lamp::has(*seen, Flag::Red));
    EXPECT_FALSE(Lamp::has(*seen, Flag::Green));
    EXPECT_TRUE(lamp.takeAny(Lamp::flags(Flag::Red)).has_value());
    EXPECT_EQ(lamp.get(), Lamp::flags(Flag::Blue));
    EXPECT_EQ(lamp.clear(Flag::Blue), EMBR_OS_OK);
    EXPECT_EQ(lamp.get(), 0U);
}

TEST(
    OsCpp,
    ATaskGetsItsSignalsAndStops
)
{
    static os::Task<kStack>           task;
    static os::Semaphore              started;
    static os::Semaphore              signalled;
    static std::atomic<std::uint32_t> got{0U};
    ASSERT_EQ(
        task.start(
            {.pName = "signals", .priority = EMBR_OS_PRIORITY_HIGH},
            [](void *)
            {
                (void)started.give();
                got = os::this_task::waitSignal(0x3U).value_or(0U);
                (void)signalled.give();
                while (!os::this_task::shouldStop())
                {
                    (void)os::this_task::waitSignal();
                }
            }
        ),
        EMBR_OS_OK
    );
    ASSERT_EQ(started.take(5s), EMBR_OS_OK);
    EXPECT_EQ(task.signal(0x2U), EMBR_OS_OK);
    // Or the request to stop may come first, and ends the wait without a signal.
    ASSERT_EQ(signalled.take(5s), EMBR_OS_OK);
    EXPECT_EQ(task.join(1ms), EMBR_OS_TIMEOUT);
    EXPECT_EQ(task.requestStop(), EMBR_OS_OK);
    ASSERT_EQ(task.join(5s), EMBR_OS_OK);
    EXPECT_EQ(got, 0x2U);
}

TEST(
    OsCpp,
    StreamsTakeAndGiveBytes
)
{
    static os::Stream<8U>     stream;
    const std::array          data = {std::byte{1}, std::byte{2}, std::byte{3}};
    std::array<std::byte, 8U> buffer{};
    EXPECT_TRUE(stream.read(buffer, 1ms).empty());
    EXPECT_EQ(stream.write(data), 3U);
    EXPECT_EQ(stream.count(), 3U);
    const auto got = stream.read(buffer);
    ASSERT_EQ(got.size(), 3U);
    EXPECT_EQ(got[2], std::byte{3});
}

TEST(
    OsCpp,
    WorkAndTimersRunOnTheirQueue
)
{
    static os::WorkQueue<kStack> queue;
    static os::Semaphore         ran(0U, 100U);
    const auto                   give = [](void *pSem)
    {
        (void)static_cast<os::Semaphore *>(pSem)->give();
    };
    static os::Work  work(queue, give, &ran);
    static os::Timer timer(queue, give, &ran);
    ASSERT_EQ(queue.start({.pName = "work"}), EMBR_OS_OK);
    EXPECT_EQ(work.submit(), EMBR_OS_OK);
    EXPECT_EQ(ran.take(5s), EMBR_OS_OK);
    EXPECT_EQ(work.submitIn(1h), EMBR_OS_OK);
    EXPECT_EQ(work.cancel(), EMBR_OS_OK);
    EXPECT_EQ(timer.startPeriodic(2ms), EMBR_OS_OK);
    EXPECT_EQ(ran.take(5s), EMBR_OS_OK);
    EXPECT_EQ(ran.take(5s), EMBR_OS_OK);
    EXPECT_EQ(timer.stop(), EMBR_OS_OK);
    EXPECT_EQ(timer.startOnce(1ms), EMBR_OS_OK);
    EXPECT_EQ(ran.take(5s), EMBR_OS_OK);
    ASSERT_EQ(queue.stop(5s), EMBR_OS_OK);
}

TEST(
    OsCpp,
    ASpinLockGivesBackWhatItTook
)
{
    static os::SpinLock lock;
    int                 value = 0;
    {
        const os::SpinLock::Guard held(lock);
        value++;
    }
    const os::SpinLock::Guard again(lock);
    EXPECT_EQ(value, 1);
}
