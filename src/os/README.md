# OS Interface

**Interface** (C11, host and firmware; `embr::os`). What a program needs from an RTOS,
the same on every kernel. Include `<embr/os/os.h>`, or only the parts you use.

```c
#include <embr/os/os.h>

static embrOsTaskObj_t   s_task;
static embrOsSemaphore_t s_ready;
EMBR_OS_STACK(s_stack, 1024);

static void
s_run
(
    void *pArg
)
{
    while (embrOsSemaphoreTake(&s_ready, EMBR_OS_WAIT_FOREVER) == EMBR_OS_OK)
    {
        /* ... an interrupt has called embrOsSemaphoreGive(&s_ready) */
    }
} /* returning ends the task */
```

- **Nothing here uses a heap.** Each object is memory of yours.
- **A call says where it may be used,** and returns `EMBR_OS_CONTEXT` where it would have to
  wait and can't. There are no variants for interrupts to forget.
- **A wait lasts at least as long as asked,** and at most two ticks more.
- **What you don't call isn't linked.**

## Which part for which job

| You want to | Take | Header |
| :-- | :-- | :-- |
| run something beside the rest | a task | `task.h` |
| wake one task from an interrupt | a signal: no object at all | `task.h` |
| protect data that tasks share | a mutex | `mutex.h` |
| protect data that an interrupt uses too | a spin lock, for microseconds | `mutex.h` |
| count what happened, or limit how many do something | a semaphore | `semaphore.h` |
| wait for one or several of many things | event flags | `event.h` |
| hand over items of one size, or the latest value | a queue | `queue.h` |
| hand over bytes, or messages of any length | a stream | `stream.h` |
| get out of an interrupt and do the rest later | a work queue | `work.h` |
| do something every so often | a timer | `timer.h` |
| have memory come and go without a heap | a pool | `pool.h` |
| wait several times, but not longer than so much | a deadline | `time.h` |
| know what the tasks do, and how much stack and heap is left | the task list, below | `info.h` |
| write it in C++ | [the same in C++](include/embr/os/os.hpp) | `os.hpp` |

`embrOsTimer_t` counts milliseconds in a task and may wait. For microseconds, in an
interrupt, take the HAL's `embrHalTimer_t`.

## In C++

`<embr/os/os.hpp>` has the same objects for C++20, set up by their constructors, with times
of `std::chrono` and mutexes that `std::scoped_lock` takes
([an example](../../examples/os_cpp/main.cpp)):

```cpp
embr::os::Queue<Reading, 4> readings;
embr::os::Task<2048>        filter;

while (const auto reading = readings.receive(1s)) { ... }
```

It uses neither the heap nor exceptions, and compiles to the same code as the C calls. Only
`receive()` that returns an `optional` copies the item once more; `receive(item)` doesn't.

## What the tasks do

embrOsTaskList() finds every task, the kernel's own, too: its state, priority, the stack that
it has left, and its share of the time since the last call.

```c
static embrOsTaskInfo_t s_tasks[8];
static embrOsTaskWork_t s_work[8];
static size_t           s_count = 0U;

if (embrOsTaskList(s_tasks, s_work, 8U, &s_count) == EMBR_OS_OK)
{
    for (size_t i = 0U; i < s_count; ++i)
    {
        print(s_tasks[i].name, s_tasks[i].cpuPermille, s_tasks[i].stackLeftBytes);
    }
}
```

The share is of one core, so on two the shares add up to 2000. It takes a kernel that measures
it: `EMBR_OS_CPU_STATS=ON` in CMake does that for Embr's own configuration, and on ESP-IDF, where
the list itself needs it, too. It costs a look at a timer at each switch. A program with
a FreeRTOSConfig.h of its own sets `configUSE_TRACE_FACILITY` for the list, and
`configGENERATE_RUN_TIME_STATS` for the shares, with `embrOsFreertosRunTime()` as the clock if it
likes; it needs no timer of its own.

embrOsIdleInfo() tells what the cores do in the rest of the time: how often they wake up, and how
long they stand still.

**A recorder,** such as SEGGER SystemView or Percepio Tracealyzer, hooks into the kernel's own
macros. `EMBR_OS_TRACE_HEADER=<file>` has Embr's FreeRTOSConfig.h include the header that defines
them (for SystemView `SEGGER_SYSVIEW_FreeRTOS.h`); the recorder's sources are your program's.
ESP-IDF brings SystemView support of its own.

## What it costs

On a Cortex-M4 with FreeRTOS, with `-Os`. What a program doesn't call isn't linked, and of a
part only the functions that it does call. The kernel itself comes on top.

<!-- os-cost begin -->
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 1036 | |
| Tasks and signals | 1085 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
| Task list, stack and heap left | 340 | 48 |
<!-- os-cost end -->

`python3 embr.py --run os-cost` measures it and fails if a part has grown by a tenth, or if
C++ costs more than C; `--write` updates the table.

## Backends

| Backend | Module | Where |
| :-- | :-- | :-- |
| FreeRTOS | [`embr::os_freertos`](freertos/README.md) | firmware (`EMBR_OS_BACKEND=freertos`; STM32F4, STM32G4, RP2350 ARM & RISC-V) |
| ESP-IDF | [`embr::os_espidf`](espidf/README.md) | firmware (`EMBR_OS_BACKEND=espidf`; ESP32-P4 & ESP32-S3, both cores) |
| Zephyr | [`embr_os_zephyr`](zephyr/README.md) | a Zephyr application, as a module of its (`CONFIG_EMBR_OS=y`); Embr's own build has no part in it |
| A computer | [`embr::os_host`](host/README.md) | host builds: real threads, and a clock that a test may move |
| None | `embr::os_none` | firmware (`EMBR_OS_BACKEND=none`): nothing can wait; the rest works between interrupts and the program |

Tasks and the mutex are each kernel's own. Everything else is one implementation
(`common/`), which needs three things from a kernel: a spin lock, waking a task, and
waiting. So it behaves the same everywhere, and ThreadSanitizer checks on a computer what
runs on the chips.

What each header promises is a list of cases in `contract/`. They run on the host
(`tests/ContractTest.cpp`) and on every board
([`os_parts`](../../examples/os_parts/main.c)).

`<embr/os/legacy.h>` has the calls of `os` 1.x until `os` 3.0:
[Moving to OS 2.0](../../docs/topics/os_2_migration.md). If you know FreeRTOS, CMSIS-RTOS2 or
Zephyr: [the calls side by side](../../docs/topics/os_from_others.md).

API: [`embr_os`](https://kohsh.github.io/embr/group__embr__os.html).
