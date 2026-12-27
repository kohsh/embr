/**
 * @file os.hpp
 * @brief The OS interface for C++20: the same objects, set up by their constructors, with
 *        locks that `std::scoped_lock` takes and times of `std::chrono`.
 *
 * Only a header over the C functions, and as small: no object is bigger than the one in C, and
 * a call compiles to the same code (`python3 embr.py --run os-cost` compares). Nothing uses the
 * heap, and nothing throws. What can fail returns an `embrOsStatus_t`.
 *
 * Objects don't move, as others point to them, and their destructors do nothing: an object
 * has to outlive everyone who uses it, and a task has to be joined.
 * @addtogroup embr_os
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/os/os.h>

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <new>
#include <optional>
#include <ratio>
#include <span>
#include <type_traits>
#include <utility>

/* ==== Macros ============================================================== */

/** @brief For what is nothing but a C call, or nothing at all: `-Os` alone leaves it a call of its own. */
#if defined(__GNUC__)
#define EMBR_OS_CPP_INLINE [[gnu::always_inline]] inline
#else
#define EMBR_OS_CPP_INLINE inline
#endif

/** @brief The OS interface for C++. @since os 2.0.0 */
namespace embr::os
{

/* ==== Time ================================================================ */

/** @brief A wait without an end. @since os 2.0.0 */
struct Forever
{
};
inline constexpr Forever kForever{}; /**< @since os 2.0.0 */

/** @brief How long to wait: a duration, rounded up to milliseconds, or #kForever. @since os 2.0.0 */
class Wait
{
  public:
    /** @brief For ever. */
    constexpr Wait(
        Forever /*unused*/
    ) noexcept
    : m_ms(EMBR_OS_WAIT_FOREVER)
    {
    }

    /** @brief At least @p time; not at all if that is negative. */
    template <typename Rep, typename Period>
    EMBR_OS_CPP_INLINE constexpr Wait(
        std::chrono::duration<Rep, Period> time
    ) noexcept
    : m_ms(toMs<Period>(time.count()))
    {
    }

    /** @brief As the C functions take it. */
    [[nodiscard]] constexpr std::uint32_t ms() const noexcept
    {
        return m_ms;
    }

  private:
    // Not by std::chrono::ceil(), which stays a call of its own with -Os.
    template <typename Period, typename Rep>
    EMBR_OS_CPP_INLINE static constexpr std::uint32_t toMs(
        Rep count
    ) noexcept
    {
        using InMs = std::ratio_divide<Period, std::milli>;
        constexpr auto kMost =
            EMBR_OS_WAIT_FOREVER - 1U; // One more is for ever
        if (count <= 0)
        {
            return 0U;
        }
        if constexpr (std::is_floating_point_v<Rep>)
        {
            const auto ms    = count * static_cast<Rep>(InMs::num) /
                               static_cast<Rep>(InMs::den);
            const auto whole = ms < static_cast<Rep>(kMost)
                                   ? static_cast<std::uint32_t>(ms)
                                   : kMost;
            return static_cast<Rep>(whole) < ms && whole < kMost ? whole + 1U
                                                                 : whole;
        }
        else
        {
            const auto number = static_cast<std::uint64_t>(count);
            if (number > std::uint64_t{kMost} * InMs::den / InMs::num)
            {
                return kMost;
            }
            return static_cast<std::uint32_t>(
                (number * InMs::num + InMs::den - 1U) / InMs::den
            );
        }
    }

    std::uint32_t m_ms;
};

/** @brief The kernel's time, for `std::chrono`. @since os 2.0.0 */
struct Clock
{
    using duration                  = std::chrono::milliseconds;
    using rep                       = duration::rep;
    using period                    = duration::period;
    using time_point                = std::chrono::time_point<Clock>;
    static constexpr bool is_steady = true;

    [[nodiscard]] static time_point now() noexcept
    {
        return time_point(duration(static_cast<rep>(embrOsNowMs64())));
    }
};

/** @brief embrOsSleepMs(). @since os 2.0.0 */
inline embrOsStatus_t
sleepFor(
    Wait time
) noexcept
{
    return embrOsSleepMs(time.ms());
}

namespace detail
{

/** @brief A mistake in the program that a function without a result can't report. */
[[noreturn]] inline void
misuse() noexcept
{
#if defined(__GNUC__)
    __builtin_trap();
#else
    std::abort();
#endif
}

/** @brief What all objects have in common: they stay where they are. */
class Fixed
{
  public:
    Fixed(const Fixed &)            = delete;
    Fixed(Fixed &&)                 = delete;
    Fixed &operator=(const Fixed &) = delete;
    Fixed &operator=(Fixed &&)      = delete;

  protected:
    Fixed()  = default;
    ~Fixed() = default;
};

} // namespace detail

/* ==== Locks =============================================================== */

/** @brief A mutex for `std::scoped_lock` and `std::unique_lock`. @since os 2.0.0 */
template <embrOsMutexKind_t kKind> class BasicMutex : detail::Fixed
{
  public:
    BasicMutex() noexcept
    {
        (void)embrOsMutexInit(&m_mutex, kKind);
    }

    /** @brief Waits for it. From an interrupt, or twice in a plain mutex, the program stops. */
    void lock() noexcept
    {
        if (embrOsMutexLock(&m_mutex, EMBR_OS_WAIT_FOREVER) != EMBR_OS_OK)
        {
            detail::misuse();
        }
    }

    [[nodiscard]] bool try_lock() noexcept
    {
        return embrOsMutexLock(&m_mutex, 0U) == EMBR_OS_OK;
    }

    template <typename Rep, typename Period>
    [[nodiscard]] bool try_lock_for(
        std::chrono::duration<Rep, Period> time
    ) noexcept
    {
        return embrOsMutexLock(&m_mutex, Wait(time).ms()) == EMBR_OS_OK;
    }

    void unlock() noexcept
    {
        (void)embrOsMutexUnlock(&m_mutex);
    }

    /** @brief For the C functions. */
    [[nodiscard]] embrOsMutexObj_t *native() noexcept
    {
        return &m_mutex;
    }

  private:
    embrOsMutexObj_t m_mutex; // Its constructor sets all of it
};

using Mutex = BasicMutex<EMBR_OS_MUTEX_PLAIN>; /**< @since os 2.0.0 */
using RecursiveMutex =
    BasicMutex<EMBR_OS_MUTEX_RECURSIVE>; /**< @since os 2.0.0 */

/**
 * @brief Holds a mutex as long as it lives, like `std::scoped_lock`, which not every
 *        toolchain for chips has.
 * @since os 2.0.0
 */
template <typename AnyMutex> class [[nodiscard]] Guard : detail::Fixed
{
  public:
    explicit Guard(
        AnyMutex &mutex
    ) noexcept
    : m_mutex(mutex)
    {
        m_mutex.lock();
    }
    ~Guard()
    {
        m_mutex.unlock();
    }

    Guard(const Guard &)            = delete;
    Guard(Guard &&)                 = delete;
    Guard &operator=(const Guard &) = delete;
    Guard &operator=(Guard &&)      = delete;

  private:
    AnyMutex &m_mutex;
};

/** @brief Keeps interrupts and the other core out, for a few instructions. @since os 2.0.0 */
class SpinLock : detail::Fixed
{
  public:
    SpinLock() noexcept
    {
        embrOsSpinLockInit(&m_lock);
    }

    /** @brief Holds a SpinLock as long as it lives. */
    class [[nodiscard]] Guard : detail::Fixed
    {
      public:
        explicit Guard(
            SpinLock &lock
        ) noexcept
        : m_lock(lock.m_lock), m_state(embrOsSpinLockTake(&m_lock))
        {
        }
        ~Guard()
        {
            embrOsSpinLockGive(&m_lock, m_state);
        }

        Guard(const Guard &)            = delete;
        Guard(Guard &&)                 = delete;
        Guard &operator=(const Guard &) = delete;
        Guard &operator=(Guard &&)      = delete;

      private:
        embrOsSpinLock_t &m_lock;
        embrOsSpinState_t m_state;
    };

  private:
    embrOsSpinLock_t m_lock; // Its constructor sets all of it
};

/* ==== Semaphores and Events =============================================== */

/** @brief embrOsSemaphore_t. @since os 2.0.0 */
class Semaphore : detail::Fixed
{
  public:
    /** @param first How many it has to begin with. @param most And never more than this. */
    explicit Semaphore(
        std::uint32_t first = 0U,
        std::uint32_t most  = 1U
    ) noexcept
    {
        (void)embrOsSemaphoreInit(&m_sem, first, most);
    }

    embrOsStatus_t give() noexcept
    {
        return embrOsSemaphoreGive(&m_sem);
    }
    [[nodiscard]] embrOsStatus_t take(
        Wait wait = kForever
    ) noexcept
    {
        return embrOsSemaphoreTake(&m_sem, wait.ms());
    }
    void reset() noexcept
    {
        embrOsSemaphoreReset(&m_sem);
    }
    [[nodiscard]] std::uint32_t count() noexcept
    {
        return embrOsSemaphoreCount(&m_sem);
    }

    /** @brief For the C functions. */
    [[nodiscard]] embrOsSemaphore_t *native() noexcept
    {
        return &m_sem;
    }

  private:
    embrOsSemaphore_t m_sem; // Its constructor sets all of it
};

/**
 * @brief embrOsEvent_t on an enum whose values are single bits.
 * @tparam Flag Combine its values with flags().
 * @since os 2.0.0
 */
template <typename Flag>
    requires std::is_enum_v<Flag>
class EventFlags : detail::Fixed
{
  public:
    /** @brief One or more flags. */
    using Bits = std::uint32_t;

    EventFlags() noexcept
    {
        (void)embrOsEventInit(&m_event);
    }

    /** @brief Several flags at once. */
    template <typename... Flags>
        requires(std::is_same_v<Flag, Flags> && ...)
    [[nodiscard]] static constexpr Bits flags(
        Flags... all
    ) noexcept
    {
        return (static_cast<Bits>(all) | ... | 0U);
    }

    embrOsStatus_t set(
        Bits which
    ) noexcept
    {
        return embrOsEventSet(&m_event, which);
    }
    embrOsStatus_t set(
        Flag which
    ) noexcept
    {
        return set(flags(which));
    }
    embrOsStatus_t clear(
        Bits which
    ) noexcept
    {
        return embrOsEventClear(&m_event, which);
    }
    embrOsStatus_t clear(
        Flag which
    ) noexcept
    {
        return clear(flags(which));
    }
    [[nodiscard]] Bits get() noexcept
    {
        return embrOsEventGet(&m_event);
    }

    [[nodiscard]] static constexpr bool has(
        Bits seen,
        Flag which
    ) noexcept
    {
        return (seen & flags(which)) != 0U;
    }

    /** @brief Until one of @p which is set, and takes those; what it saw, or nothing. */
    [[nodiscard]] std::optional<Bits> takeAny(
        Bits which,
        Wait wait = kForever
    ) noexcept
    {
        return waitFor(which, EMBR_OS_EVENT_ANY | EMBR_OS_EVENT_CLEAR, wait);
    }
    /** @brief Until all of @p which are set, and takes them. */
    [[nodiscard]] std::optional<Bits> takeAll(
        Bits which,
        Wait wait = kForever
    ) noexcept
    {
        return waitFor(which, EMBR_OS_EVENT_ALL | EMBR_OS_EVENT_CLEAR, wait);
    }
    /** @brief Until one of @p which is set, and leaves them. */
    [[nodiscard]] std::optional<Bits> waitAny(
        Bits which,
        Wait wait = kForever
    ) noexcept
    {
        return waitFor(which, EMBR_OS_EVENT_ANY, wait);
    }
    /** @brief Until all of @p which are set, and leaves them. */
    [[nodiscard]] std::optional<Bits> waitAll(
        Bits which,
        Wait wait = kForever
    ) noexcept
    {
        return waitFor(which, EMBR_OS_EVENT_ALL, wait);
    }

    /** @brief For the C functions. */
    [[nodiscard]] embrOsEvent_t *native() noexcept
    {
        return &m_event;
    }

  private:
    std::optional<Bits> waitFor(
        Bits          which,
        std::uint32_t options,
        Wait          wait
    ) noexcept
    {
        Bits seen = 0U;
        if (embrOsEventWait(&m_event, which, options, &seen, wait.ms()) !=
            EMBR_OS_OK)
        {
            return std::nullopt;
        }
        return seen;
    }

    embrOsEvent_t m_event; // Its constructor sets all of it
};

/* ==== Queues, Streams and Pools =========================================== */

/** @brief Up to @p kSlots of a type that can be copied byte by byte. @since os 2.0.0 */
template <typename T, std::uint32_t kSlots>
    requires(std::is_trivially_copyable_v<T> && kSlots > 0U)
class Queue : detail::Fixed
{
  public:
    Queue() noexcept
    {
        (void)embrOsQueueInit(&m_queue, m_items, sizeof(T), kSlots);
    }

    [[nodiscard]] embrOsStatus_t send(
        const T &item,
        Wait     wait = kForever
    ) noexcept
    {
        return embrOsQueueSend(&m_queue, &item, wait.ms());
    }
    /** @brief Before all that wait in it. */
    [[nodiscard]] embrOsStatus_t sendFirst(
        const T &item,
        Wait     wait = kForever
    ) noexcept
    {
        return embrOsQueueSendFirst(&m_queue, &item, wait.ms());
    }
    /** @brief embrOsQueueOverwrite(), for a queue of one. */
    embrOsStatus_t overwrite(
        const T &item
    ) noexcept
        requires(kSlots == 1U)
    {
        return embrOsQueueOverwrite(&m_queue, &item);
    }
    /** @brief The next one into @p item, without the copy that the other one makes. */
    [[nodiscard]] embrOsStatus_t receive(
        T   &item,
        Wait wait = kForever
    ) noexcept
    {
        return embrOsQueueReceive(&m_queue, &item, wait.ms());
    }
    /** @brief The next one, or nothing after @p wait. */
    [[nodiscard]] std::optional<T> receive(
        Wait wait = kForever
    ) noexcept
    {
        return take([&](void *pItem)
                    { return embrOsQueueReceive(&m_queue, pItem, wait.ms()); });
    }
    /** @brief The next one, which stays. */
    [[nodiscard]] std::optional<T> peek() noexcept
    {
        return take([&](void *pItem)
                    { return embrOsQueuePeek(&m_queue, pItem); });
    }

    [[nodiscard]] std::uint32_t count() noexcept
    {
        return embrOsQueueCount(&m_queue);
    }
    [[nodiscard]] std::uint32_t room() noexcept
    {
        return embrOsQueueRoom(&m_queue);
    }
    [[nodiscard]] static constexpr auto capacity() noexcept
    {
        return kSlots;
    }
    void reset() noexcept
    {
        (void)embrOsQueueReset(&m_queue);
    }

    /** @brief For the C functions. */
    [[nodiscard]] embrOsQueueObj_t *native() noexcept
    {
        return &m_queue;
    }

  private:
    template <typename Get>
    EMBR_OS_CPP_INLINE static std::optional<T> take(
        Get get
    ) noexcept
    {
        if constexpr (std::is_trivially_default_constructible_v<T>)
        {
            std::optional<T> item(
                std::in_place
            ); // Straight to where the caller wants it
            if (get(&*item) != EMBR_OS_OK)
            {
                item.reset();
            }
            return item;
        }
        else
        {
            alignas(T) std::byte
                room[sizeof(T)]; // T may have no constructor without arguments
            return get(room) == EMBR_OS_OK
                       ? std::optional<T>(
                             *std::launder(reinterpret_cast<const T *>(room))
                         )
                       : std::nullopt;
        }
    }

    embrOsQueueObj_t m_queue; // Its constructor sets all of it
    alignas(T) std::byte m_items[sizeof(T) * kSlots];
};

/** @brief Bytes from one writer to one reader. @since os 2.0.0 */
template <std::uint32_t kBytes> class Stream : detail::Fixed
{
  public:
    Stream() noexcept
    {
        (void)embrOsStreamInit(&m_stream, m_buffer, kBytes);
    }

    /** @brief How many of @p data went in within @p wait. */
    [[nodiscard]] std::uint32_t write(
        std::span<const std::byte> data,
        Wait                       wait = kForever
    ) noexcept
    {
        std::uint32_t sent = 0U;
        (void)!embrOsStreamWrite(
            &m_stream, data.data(), static_cast<std::uint32_t>(data.size()),
            &sent, wait.ms()
        );
        return sent;
    }
    /** @brief What there is, as soon as there is something; empty after @p wait. */
    [[nodiscard]] std::span<std::byte> read(
        std::span<std::byte> into,
        Wait                 wait = kForever
    ) noexcept
    {
        std::uint32_t got = 0U;
        (void)!embrOsStreamRead(
            &m_stream, into.data(), static_cast<std::uint32_t>(into.size()),
            &got, wait.ms()
        );
        return into.first(got);
    }
    [[nodiscard]] std::uint32_t count() noexcept
    {
        return embrOsStreamCount(&m_stream);
    }

    /** @brief For the C functions, those for messages as well. */
    [[nodiscard]] embrOsStream_t *native() noexcept
    {
        return &m_stream;
    }

  private:
    embrOsStream_t m_stream; // Its constructor sets all of it
    std::byte      m_buffer[kBytes];
};

/* ==== Tasks =============================================================== */

/** @brief How a Task runs. @since os 2.0.0 */
struct TaskOptions
{
    const char  *pName    = "";
    std::uint8_t priority = EMBR_OS_PRIORITY_NORMAL;
    std::uint8_t core     = EMBR_OS_ANY_CORE;
};

/** @brief A task with a stack of @p kStackBytes. Join it before it goes away. @since os 2.0.0 */
template <std::size_t kStackBytes> class Task : detail::Fixed
{
  public:
    Task() = default;

    /** @brief Runs @p entry with @p pArg. */
    [[nodiscard]] embrOsStatus_t start(
        const TaskOptions &options,
        embrOsTaskEntry_t  entry,
        void              *pArg = nullptr
    ) noexcept
    {
        const embrOsTaskConfig_t config = {
            .pName    = options.pName,
            .entry    = entry,
            .pArg     = pArg,
            .priority = options.priority,
            .core     = options.core,
        };
        return embrOsTaskStart(&m_task, &config, m_stack, kStackBytes);
    }

    /** @brief Calls @p body, a lambda or anything else that can be called, which has to outlive the task. */
    template <typename Body>
        requires(
            std::is_invocable_v<Body &> &&
            !std::is_convertible_v<Body &, embrOsTaskEntry_t>
        )
    [[nodiscard]] embrOsStatus_t start(
        const TaskOptions &options,
        Body              &body
    ) noexcept
    {
        return start(
            options, [](void *pArg) { (*static_cast<Body *>(pArg))(); },
            const_cast<void *>(static_cast<const void *>(&body))
        );
    }

    [[nodiscard]] embrOsStatus_t join(
        Wait wait = kForever
    ) noexcept
    {
        return embrOsTaskJoin(&m_task, wait.ms());
    }
    embrOsStatus_t requestStop() noexcept
    {
        return embrOsTaskRequestStop(ref());
    }
    embrOsStatus_t signal(
        std::uint32_t bits
    ) noexcept
    {
        return embrOsTaskSignal(ref(), bits);
    }
    [[nodiscard]] embrOsTaskRef_t ref() noexcept
    {
        return embrOsTaskRef(&m_task);
    }

    /** @brief For the C functions. */
    [[nodiscard]] embrOsTaskObj_t *native() noexcept
    {
        return &m_task;
    }

  private:
    embrOsTaskObj_t m_task{};
    EMBR_OS_ALIGNED std::uint8_t m_stack[kStackBytes]{};
};

/** @brief What the task that calls it can do. @since os 2.0.0 */
namespace this_task
{

[[nodiscard]] inline bool
shouldStop() noexcept
{
    return embrOsTaskShouldStop();
}

inline void
yield() noexcept
{
    embrOsTaskYield();
}

/** @brief The signals of @p mask that came, or nothing after @p wait. */
[[nodiscard]] inline std::optional<std::uint32_t>
waitSignal(
    std::uint32_t mask = EMBR_OS_SIGNALS_ALL,
    Wait          wait = kForever
) noexcept
{
    std::uint32_t bits = 0U;
    if (embrOsTaskWaitSignal(mask, &bits, wait.ms()) != EMBR_OS_OK)
    {
        return std::nullopt;
    }
    return bits;
}

} // namespace this_task

/* ==== Work and Timers ===================================================== */

/** @brief embrOsWorkQueue_t with the stack of its task. @since os 2.0.0 */
template <std::size_t kStackBytes> class WorkQueue : detail::Fixed
{
  public:
    WorkQueue() = default;

    [[nodiscard]] embrOsStatus_t start(
        const TaskOptions &options
    ) noexcept
    {
        const embrOsTaskConfig_t config = {
            .pName    = options.pName,
            .entry    = nullptr,
            .pArg     = nullptr,
            .priority = options.priority,
            .core     = options.core,
        };
        return embrOsWorkQueueStart(&m_queue, &config, m_stack, kStackBytes);
    }
    [[nodiscard]] embrOsStatus_t stop(
        Wait wait = kForever
    ) noexcept
    {
        return embrOsWorkQueueStop(&m_queue, wait.ms());
    }

    /** @brief For Work, Timer and the C functions. */
    [[nodiscard]] embrOsWorkQueue_t *native() noexcept
    {
        return &m_queue;
    }

  private:
    embrOsWorkQueue_t m_queue{};
    EMBR_OS_ALIGNED std::uint8_t m_stack[kStackBytes]{};
};

/** @brief Something for a WorkQueue to do. @since os 2.0.0 */
class Work : detail::Fixed
{
  public:
    template <std::size_t kStackBytes>
    Work(
        WorkQueue<kStackBytes> &queue,
        embrOsWorkFn_t          fn,
        void                   *pCtx = nullptr
    ) noexcept
    {
        (void)embrOsWorkInit(&m_work, queue.native(), fn, pCtx);
    }

    embrOsStatus_t submit() noexcept
    {
        return embrOsWorkSubmit(&m_work);
    }
    embrOsStatus_t submitIn(
        Wait delay
    ) noexcept
    {
        return embrOsWorkSubmitIn(&m_work, delay.ms());
    }
    embrOsStatus_t cancel() noexcept
    {
        return embrOsWorkCancel(&m_work);
    }

    /** @brief For the C functions. */
    [[nodiscard]] embrOsWork_t *native() noexcept
    {
        return &m_work;
    }

  private:
    embrOsWork_t m_work; // Its constructor sets all of it
};

/** @brief Calls a function on a WorkQueue, once or again and again. @since os 2.0.0 */
class Timer : detail::Fixed
{
  public:
    template <std::size_t kStackBytes>
    Timer(
        WorkQueue<kStackBytes> &queue,
        embrOsWorkFn_t          fn,
        void                   *pCtx = nullptr
    ) noexcept
    {
        (void)embrOsTimerInit(&m_timer, queue.native(), fn, pCtx);
    }

    embrOsStatus_t startOnce(
        Wait delay
    ) noexcept
    {
        return embrOsTimerStart(&m_timer, delay.ms(), 0U);
    }
    embrOsStatus_t startPeriodic(
        Wait period
    ) noexcept
    {
        return embrOsTimerStart(&m_timer, period.ms(), period.ms());
    }
    embrOsStatus_t stop() noexcept
    {
        return embrOsTimerStop(&m_timer);
    }

    /** @brief For the C functions. */
    [[nodiscard]] embrOsTimer_t *native() noexcept
    {
        return &m_timer;
    }

  private:
    embrOsTimer_t m_timer; // Its constructor sets all of it
};

/* ==== What It Costs ======================================================= */

static_assert(
    sizeof(Mutex) == sizeof(embrOsMutexObj_t) &&
    sizeof(RecursiveMutex) == sizeof(embrOsMutexObj_t)
);
static_assert(sizeof(SpinLock) == sizeof(embrOsSpinLock_t));
static_assert(sizeof(Semaphore) == sizeof(embrOsSemaphore_t));
static_assert(
    sizeof(Work) == sizeof(embrOsWork_t) &&
    sizeof(Timer) == sizeof(embrOsTimer_t)
);
static_assert(sizeof(Task<1024U>) == sizeof(embrOsTaskObj_t) + 1024U);
static_assert(sizeof(WorkQueue<1024U>) == sizeof(embrOsWorkQueue_t) + 1024U);
static_assert(
    std::is_trivially_destructible_v<Mutex> &&
    std::is_trivially_destructible_v<Task<1024U>>
);

} // namespace embr::os

/** @} */ /* end of embr_os */
