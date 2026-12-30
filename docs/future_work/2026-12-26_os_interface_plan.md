# OS Interface Plan

**Status:** in progress (2026-12-28). Stages 1 to 7 are done, for Embr 4.0.0 and
4.1.0, and 9 and 10 for 4.2.0. The legacy header is gone in Embr 5.0.0 (`os` 3.0.0).
Left: somebody who didn't write it tries the first program (8).

`embr::os` was made for VMX Deck, and it shows. This plan turns it into an interface that
a stranger could pick for a new product: complete enough not to reach past it, the same on
every kernel, cheap when little of it is used, and tested against what it promises.

## Contents

- [Where it is today](#where-it-is-today)
- [What is wrong with what exists](#what-is-wrong-with-what-exists)
- [Decisions](#decisions)
- [Goals](#goals)
- [The shape](#the-shape)
- [Conventions](#conventions)
- [The parts](#the-parts)
- [Backends](#backends)
- [Tests](#tests)
- [Documentation and examples](#documentation-and-examples)
- [Compatibility](#compatibility)
- [Stages](#stages)
- [Left out on purpose](#left-out-on-purpose)
- [Risks](#risks)

## Where it is today

24 operations behind one table. VMX Deck uses 17 of them. Embr's own drivers and examples
use the other seven. Nothing is there that neither needed.

| | Has | Missing, and expected by anybody who knows an RTOS |
| :-- | :-- | :-- |
| Tasks | create, current, delay, delay until | end, join, priority, yield, core affinity, named settings, static stacks |
| Signals | binary semaphore, task notification count | counting semaphore, event flags, notification bits |
| Locks | mutex | recursive mutex, spinlock object, scheduler lock |
| Data | queue: send, receive | from an interrupt, to the front, peek, count, reset; byte streams; messages of any length |
| Time | milliseconds, 32 bits | 64 bits, deadlines, software timers |
| Work | | deferring work from an interrupt to a task |
| Memory | heap figures | static allocation, block pools |
| Insight | free heap, stack left | task list, CPU share, names, trace hooks |
| Errors | `bool` | why |
| Backends | FreeRTOS, ESP-IDF | the host, other kernels |
| Tests | none of its own | a suite that every backend must pass |

FreeRTOS offers most of the right column, and Embr's own kernel config already has
timers, counting and recursive locks turned on. The gap is the interface.

## What is wrong with what exists

To fix first, whatever else is decided. **Done in Embr 3.0.1,** apart from 6 and 8, which
need the new functions:

1. **Waits can be shorter than asked.** `pdMS_TO_TICKS()` rounds down. With a 100 Hz
   kernel, a common setting, a wait of 5 ms becomes no wait at all. Embr's own configs run
   at 1000 Hz, which hides it. A timeout must be at least what was asked: round up, and
   add one tick for the one that has already begun.
2. **`delayUntilMs` loses time.** It goes from milliseconds to ticks and back. Where a
   tick isn't a whole number of milliseconds, the period drifts.
3. **A missing mutex locks successfully.** `embrOsMutexLock()` returns true for a NULL
   mutex, which is also what `embrOsMutexCreate()` returns when memory runs out. Failed
   protection looks like protection.
4. **Stack figures are cut to 16 bits.**
5. **A task that returns** crashes on FreeRTOS. Nothing says that it mustn't.
6. **Everything comes from the heap.** Products that forbid it after start-up can't use
   `embr::os` at all, although the kernel config allows static objects.
7. **`onFatal` isn't called on ESP-IDF.** Documented, but a surprise all the same.
8. **Interrupt variants exist for two calls only,** and using the wrong one isn't caught.
9. **The clock is slow at odd tick rates.** `embrOsNowMs()` counted whole milliseconds per
   tick: 7 at 128 Hz, instead of 7.8. Found while fixing 2.

## Decisions

| Question | Decision |
| :-- | :-- |
| Names | The new functions get the good ones, in `os` 2.0.0. The handle-based calls move to `embr/os/legacy.h` |
| Memory | The caller's only. No new function allocates |
| Kernels | FreeRTOS, ESP-IDF and the host; Zephyr last |
| C++ | Part of this work, after the C parts |
| Order | Stage 1 here, then stages 0 to 3 of the [low-power plan](../agent_archive/2026-12-26_low_power_plan.md), then stages 2 to 5 here |

## Goals

1. **No reason to include a kernel header** in a normal application.
2. **One behaviour.** What a call promises holds on each backend, and a test shows it.
3. **Pay for what you use.** An unused part adds no byte.
4. **No heap required.** Each object can live in memory that the caller owns.
5. **Same feel as the HAL:** config structs, objects with their own storage, statuses with
   names, and a sentence on each call that says where it may be used.
6. **Easy to leave.** An application can use its kernel beside Embr, and get the native
   handle of an Embr object.

## The shape

**The table can't grow.** A table of function pointers keeps every function it names, so
each new operation would cost flash in each program. Today's backend is 879 bytes on the
STM32F411. All of the parts below might be ten times that.

So the new parts are plain functions, chosen when linking, as the HAL's backends already
are:

```
src/os/
  include/embr/os/  os.h  status.h  task.h  mutex.h  semaphore.h  event.h
                    queue.h  stream.h  timer.h  work.h  pool.h  time.h  info.h
  common/           what needs no kernel: pool.c, work.c, deadline arithmetic
  freertos/         task.c  mutex.c  semaphore.c ...   one file for each part
  espidf/           the same files, and what differs
  host/             the same, on the C++ standard library
```

- One file per part and backend, so the linker drops what nobody calls. The FreeRTOS and
  ESP-IDF backends share nearly all sources; the differences (words and bytes, spinlocks,
  cores) sit in one small private header.
- `EMBR_MODULES` stays one module, `os`. Parts are too small to be modules.
- **No handle:** `embrOsMutexLock(&mutex, 10)`. Embr's drivers, which take an `embrOs_t`
  today, move over with everything else. See [Compatibility](#compatibility).
- Fakes for the new parts come from the host backend, whose clock and failures a test
  controls.

## Conventions

**Objects** own their memory, like the HAL's:

```c
static embrOsMutexObj_t s_lock;               /* storage inside, checked at compile time */
embrOsStatus_t status = embrOsMutexInit(&s_lock);
...
embrOsMutexDeinit(&s_lock);
```

Storage sizes are fixed per backend by a header it provides, and a static assertion in the
backend checks each. Nothing here allocates: a program that wants the heap allocates the
object itself. A product may then build its kernel with
`configSUPPORT_DYNAMIC_ALLOCATION` 0, and CI does that once per kernel to keep it true.

**Statuses.** `embrOsStatus_t`: `OK`, `TIMEOUT`, `FULL`, `EMPTY`, `INVALID`, `CONTEXT`
(wrong place to call from), `NO_MEMORY`, `UNSUPPORTED`, `DELETED`. Marked
`warn_unused_result`, as an ignored lock failure is a bug.

**Where a call may be used** is one of three words in its comment: *task*, *interrupt*,
*any*. A call for *any* looks up the context itself. So there are no `FromIsr` twins to
forget. On Cortex-M that is one register read; a debug build also checks that the
interrupt's priority allows kernel calls, the hardest FreeRTOS mistake to find. A call
that would have to wait inside an interrupt returns `CONTEXT`.

**Time** is in milliseconds, at least as long as asked. `EMBR_OS_NO_WAIT` is 0.
Loops that wait several times use a deadline, which can't be stretched by each turn:

```c
const embrOsDeadline_t end = embrOsDeadlineIn(100U);
while (!done && embrOsEventWait(&event, BIT, &bits, embrOsDeadlineLeft(end)) == EMBR_OS_OK) { ... }
```

## The parts

### Tasks (`task.h`)

```c
static const embrOsTaskConfig_t kConfig = {
    .pName = "sensor", .entry = s_run, .pArg = &s_sensor,
    .priority = EMBR_OS_PRIORITY_NORMAL, .core = EMBR_OS_ANY_CORE,
};
EMBR_OS_STACK(s_stack, 2048);  /* bytes, aligned as the port needs */
embrOsTaskStart(&s_task, &kConfig, s_stack, sizeof s_stack);
```

- **Returning ends the task** on every backend. `embrOsTaskJoin(&task, timeoutMs)` waits
  for that, after which its memory is free.
- **Stopping is a request:** `embrOsTaskRequestStop()`, and the task asks
  `embrOsTaskShouldStop()`; waiting calls return `DELETED`. Killing another task leaks its
  locks, so it isn't offered.
- **Priorities have names:** `IDLE`, `LOW`, `NORMAL`, `HIGH`, `REALTIME`, and
  `EMBR_OS_PRIORITY(n)` for steps between, checked against the kernel's range.
- Get and set priority, yield, name, and the core it runs on.
- **Notification bits:** `embrOsTaskSignal(&task, bits)`, *any*, and
  `embrOsTaskWaitSignal()`. The cheapest way for an interrupt to wake a task: no object at
  all. The kernel config reserves three notification slots; Embr takes a fixed one, so an
  application's own notifications aren't disturbed.

### Locks (`mutex.h`)

- Mutex with priority inheritance, and a recursive kind chosen in `Init`.
- Unlocking somebody else's mutex is an error that is reported, not undefined.
- **`embrOsSpinLock_t`** for data shared with interrupts on two cores. Replaces the one
  global critical section, which on the ESP32s all callers fight over. On one core it only
  masks interrupts.
- `embrOsSchedulerLock()` for the rare short section that must not be switched away from.
- No read-write lock at first. It is slower than a mutex for the short sections that
  firmware has, and hard to give priority inheritance.

### Semaphores and events (`semaphore.h`, `event.h`)

- Counting semaphore with a highest count; binary is a count of one.
- **Event flags:** 24 bits (what FreeRTOS leaves of 32), wait for any or all, clear or
  keep, set from *any*.
- **Waiting for several things** is what event flags are for: each source sets its bit.
  FreeRTOS's queue sets have too many traps to be offered.

### Queues and streams (`queue.h`, `stream.h`)

- Queue: send, send to the front, receive, peek, count, room, reset, overwrite for a queue
  of one. All that can't wait work from *any*.
- **Typed wrappers in C:** `EMBR_OS_QUEUE_TYPE(sensorQueue, sensorReading_t, 8)` defines
  storage and functions that only take that type. Passing the wrong struct to a `void *`
  is the most common mistake with queues.
- **Byte stream** and **messages of any length**, for one writer and one reader, on
  FreeRTOS's stream buffers. A UART's ring fits straight into one.

### Time and timers (`time.h`, `timer.h`)

- `embrOsNowMs64()`, deadlines, `embrOsDelayUntil()` without drift.
- Software timers: once or periodic, start, stop, restart, change the period. Callbacks run
  in the kernel's timer task and must not wait; a debug build reports one that takes
  longer than a set time.
- They differ from `embrHalTimer_t`: that one calls back in an interrupt, to the
  microsecond. The documentation says which to take when.
- `embrOsTimerStop()` returns only when the callback isn't running and won't again. That is
  the HAL's promise too, and FreeRTOS alone doesn't give it.

### Deferred work (`work.h`)

```c
static embrOsWork_t s_work;
embrOsWorkInit(&s_work, s_handlePacket, &s_context);
embrOsWorkSubmit(&s_work);   /* from an interrupt: it runs in the work task */
```

- Portable code: a list and one signal, no allocation. Submitting twice runs it once.
- Any number of work queues with their own priority; one shared by default.
- Delayed work, and a cancel that waits for a running one.
- It is what most applications write themselves in their first week.

### Memory (`pool.h`)

- Pools of equal blocks: constant time, no fragmentation, get and give from *any*.
  Portable code under a spinlock.
- Debug builds find a block that is given back twice, belongs elsewhere, or was written to
  after it was given back.

### Insight (`info.h`)

- For each task: name, state, priority, stack left in bytes, CPU share since the last
  question. Where the kernel is built without statistics: `UNSUPPORTED`, not zeros.
- Heap: free, least ever, largest block.
- `embrOsAssertHook` and one fatal hook that also covers ESP-IDF, as far as it allows.
- Trace hooks for SystemView and Percepio: a setting that forwards to the kernel's own
  macros, no format of Embr's.

### C++ (`embr/os/os.hpp`)

A thin header over the C functions, C++20, no exceptions and no heap: `Mutex` with
`std::scoped_lock`, `Queue<T, N>`, `Task<StackBytes>`, `EventFlags` on an enum,
`std::chrono` durations. Everything `static_assert`ed to add no size.

## Backends

| Backend | For | Effort |
| :-- | :-- | :-- |
| FreeRTOS | STM32, RP2350 | the reference |
| ESP-IDF | ESP32 | shares the sources; two cores from the start |
| **Host** (`embr::os_host`) | tests, simulators, fuzzing | new, on `std::thread`; also with a clock the test moves |
| FreeRTOS on both RP2350 cores | RP2350 | configuration and the lock code; the RISC-V tick is Embr's own and needs work |
| Zephyr | people who already have a Zephyr product | new; the best proof that the interface isn't FreeRTOS in disguise |

- **The host backend comes first.** Applications then run on a computer with real
  threads and ThreadSanitizer, without a chip or Renode. Few embedded frameworks offer
  that, and it is the strongest reason to pick this one.
- **Zephyr** as a module that builds *inside* a Zephyr application. Embr doesn't take over
  its build. Only `embr::os` at first, no HAL.
- A backend that lacks a part doesn't define it: `EMBR_OS_HAS_<PART>` is 0 and using it
  fails when linking, as in the HAL.
- No cooperative scheduler of Embr's own. Without an OS there are `embrHalSleepUntil()`,
  timers and callbacks.

## Tests

There are none for `embr::os` today; its first users were its test.

- **One contract suite in C** (`src/os/contract/`), a list of cases with a small runner.
  The same source runs on the host under GoogleTest and ThreadSanitizer, and as a firmware
  example on the six Renode twins.
- **Each sentence of a promise is a case.** A wait is never too short, at 100, 128 and
  1000 Hz. The highest-priority waiter wakes first. A mutex lifts its holder's priority
  and gives it back. A timeout leaves nothing behind. Stop means stopped.
- **Races:** two tasks and an interrupt on each object for millions of rounds; on the
  target, the interrupt at every instruction (`EmbrIrqSweep.cs`) of send, give, set,
  submit and stop.
- **Misuse:** waiting in an interrupt, a wrong unlock, a full queue, a used-up pool, each
  with its status.
- **Planted bugs**, as in the HAL work: every race test has to fail once.
- **Size:** CI builds an empty program and one per part, and compares with recorded
  numbers. "Pay for what you use" is a claim that rots without a check.
- **Fuzzing:** random operations on queue, stream, pool and timers against a simple model,
  with the host's clock under control.

## Documentation and examples

Features don't attract people that can't find or judge them.

- **`docs/topics/os.md`:** which part for which job, on one page, with a table: "an
  interrupt has data for a task" and what to take.
- **Coming from FreeRTOS, CMSIS-RTOS2 or Zephyr:** a table of calls side by side, and what
  behaves differently.
- **What it costs:** flash and RAM per part and cycles for the common calls, generated by
  CI, on the STM32F411.
- **Examples that stand alone**, each also a twin test: `os_tasks`, `os_queue`,
  `os_events`, `os_timers`, `os_work`, `os_pool`, `os_cpp`, and one bigger program, a
  sensor logger with four tasks, that also runs on a computer.
- A template project: clone, choose a board, build.

## Compatibility

Two releases, so that the fixes don't wait for the new interface.

**`os` 1.0.x** has the faults fixed and no new function. One fix can be felt:
`embrOsMutexLock()` on a mutex that was never created returns false. A program that only
seemed to be protected may now stop, and the changelog says so.

**`os` 2.0.0** is the new interface, stages 2 to 5 at once:

- `<embr/os/os.h>` has the new functions. `<embr/os/legacy.h>` has the table, `embrOs_t`
  and today's calls with today's names and three parameters. A file includes one or the
  other; both together stop with an `#error` that names the guide.
- The legacy calls are written on top of the new ones, apart from creating objects, which
  still allocates. There is one implementation to test. The header is removed in `os` 3.0.
- **Embr's drivers, `embr::os_hal` and Embr Boot move in the same release.** Their configs
  lose the `os` member, which makes `drv_serial_uart`, `drv_serial_usb`, `drv_st7789` and
  `os_hal` 2.0.0 too. Driver tests that hand in a fake OS use the host backend instead.
- **VMX Deck moves on a branch while the interface is built,** as it did for HAL 3.0. It is
  the check that a real product can be ported in an afternoon.
- `docs/topics/os_2_migration.md`: each old call beside its new one, and a script for the
  mechanical part.
- Embr's repository version becomes 4.0.0, the biggest bump of any module.

## Stages

| # | Stage | Done when |
| :-- | :-- | :-- |
| 1 | Fix the faults; the contract suite for what exists. Release `os` 1.0.x | it passes on six twins at 100 and 1000 Hz (done, `examples/os_contract`) |
| 2 | Status, context check, storage, deadlines; the host backend | done: `embr::os_host`, `src/os/contract/` under ThreadSanitizer |
| 3 | Tasks and locks, static, with join and spinlocks | done: `examples/os_parts` on six twins |
| 4 | Semaphores, events, queues, streams | done, the same |
| 5 | Timers, deferred work, pools; the legacy header, the drivers and VMX Deck on the new calls. Release `os` 2.0.0 | done with Embr 4.0.0, also at 100 Hz and with a kernel that has no heap; VMX Deck's six boards pass |
| 6 | Insight, trace hooks, size check in CI | done for Embr 4.1.0: `embrOsTaskList()`, `embrOsIdleInfo()`, `EMBR_OS_CPU_STATS` and `EMBR_OS_TRACE_HEADER`, on six twins; `embr.py --run os-cost` with the generated table |
| 7 | The C++ header | done: 200 bytes for the same program in both (`src/os/cost/`), `examples/os_cpp` on six twins |
| 8 | Documentation, examples, template | a newcomer's first program from the README alone, tried by somebody who didn't write it |
| 9 | RP2350 on both cores | done for Embr 4.2.0, in Renode: `EMBR_OS_CORES=2`; the suite on both Arm and both RISC-V cores, and `shared_flash` |
| 10 | Zephyr | done: `src/os/zephyr/`, a Zephyr module; the suite in QEMU on a Cortex-M3, an M4F and two RISC-V cores, `embr.py --run zephyr` |

1 is released by itself. 2 to 5 stay on a branch line until 2.0.0, as the names change
hands there. 6, 7, 9 and 10 follow in 2.x and don't depend on each other. Tickless idle belongs to the [low-power plan](../agent_archive/2026-12-26_low_power_plan.md), which needs
stage 1 here.

### Stage 9 in steps

Renode is the only place to test this, and Embr's RP2350 has one core there. So:

| Step | What | Done when |
| :-- | :-- | :-- |
| a | **The twin, Arm.** A second Cortex-M33, halted, with an NVIC of its own. SIO by core: `CPUID`, the two mailboxes, the doorbells with their interrupt (26), the spin locks as they are. The start as the boot ROM does it: core 1 answers `0, 0, 1, vector table, stack, entry` over the mailbox and goes. The two take turns on one thread, as on the ESP32-P4 | an example starts the second core with the SDK's call, and both count under a spin lock |
| b | **The twin, RISC-V.** The same with a second Hazard3, its external interrupts and its `MTIMECMP` | the same example |
| c | **The kernel.** `EMBR_OS_CORES=2` sets `configNUMBER_OF_CORES`, core affinity and the passive idle hook. `embrOsSpinLock_t` gets a real lock; `embrOsTaskConfig_t::core` pins a task; both idle tasks stop their core; `embrOsIdleInfo()` adds both up | `os_parts` passes on Arm with 1 and 2 cores, with the cases that hold for one core left out as on the ESP32s |
| d | **The tick on RISC-V.** The port's handler loses a switch when it is built for one core; whether for two as well has to be seen. Embr's own has to serve the core that has the tick, and leave the other to the doorbell | the same on RISC-V |
| e | **What shares data.** `embr::hal` with `EMBR_HAL_THREAD_SAFE` on two cores: a lock where one core only masks interrupts. Flash writes: the other core may not run from flash meanwhile | `shared_uart` and `flash` with tasks on both cores |

One core stays the default: it needs less memory, and nobody has to think of the other.

## Left out on purpose

| | Why |
| :-- | :-- |
| Suspending and killing tasks from outside | leaves locks taken and memory lost; a request to stop doesn't |
| Queue sets | events do it with fewer traps |
| Co-routines, active objects, state machines | frameworks to put on top, not part of an OS layer |
| Files, networking, a shell | other modules, if ever |
| A POSIX or CMSIS-RTOS2 interface | they exist; Embr's reasons are its own backends and tests. The migration table helps instead |
| Embr's own kernel | nobody needs another one |

## Risks

| Risk | Answer |
| :-- | :-- |
| It becomes a second FreeRTOS API with other names | A part goes in only if it promises something more: safe to stop, no heap, checked context, the same on all backends |
| Too large for one maintainer | The release after stage 5 is complete without 6 to 10; the contract suite catches what changes in a new kernel version |
| 2.0.0 is a long branch | `main` keeps the old interface until stage 5, and takes the host backend and the suite early, as neither changes a name |
| Automatic interrupt detection costs time in hot paths | Measured in stage 2. If it matters, a macro removes the check in release builds |
| Static storage sizes change with the kernel's config | Checked at compile time, with a message that names the setting |
| Host threads hide priority bugs | The host's controlled scheduler runs one task at a time by priority; free-running threads are the second mode |
| Nobody comes | The host backend, the cost table and the template are useful to Embr's own products regardless |
