# OS Backend: Zephyr

**Backend** (C11, firmware; `embr_os_zephyr`). The [OS interface](../README.md) inside a
Zephyr application, as a Zephyr module. Your application, its board and its build stay
Zephyr's; only `embr::os` comes along, none of Embr's HAL.

Tested with Zephyr 4.4.3, and by hand with 4.5.1.

## Use it

In your `west.yml`:

```yaml
manifest:
  projects:
    - name: embr
      url: https://github.com/kohsh/embr
      revision: v4.3.0
      path: modules/lib/embr
```

Without west, name a checkout in your `CMakeLists.txt`, before `find_package(Zephyr)`:
`list(APPEND ZEPHYR_EXTRA_MODULES /path/to/embr)`.

In your `prj.conf`: `CONFIG_EMBR_OS=y`. Then include `<embr/os/os.h>` anywhere. The kernel runs
before `main()`, which is a task like any other: start the others there. embrOsKernelRun() just
returns.

| Option | What for |
| :-- | :-- |
| `CONFIG_EMBR_OS_OTHER_THREADS` | How many threads that Embr hasn't started, `main()` among them, may wait and be signalled (4) |
| `CONFIG_EMBR_OS_FATAL` | embrOsOnFatal(), by a `k_sys_fatal_error_handler()` of Embr's. Without it, a program that calls embrOsOnFatal() doesn't link |
| `CONFIG_EMBR_OS_TASK_STORAGE_SIZE`, `CONFIG_EMBR_OS_MUTEX_STORAGE_SIZE` | The size of the objects that hold the kernel's own. The build fails if one is too small |
| `CONFIG_THREAD_NAME` | Names in embrOsTaskList() and for embrOsOnFatal() |
| `CONFIG_THREAD_MONITOR` | embrOsTaskList() |
| `CONFIG_INIT_STACKS`, `CONFIG_THREAD_STACK_INFO` | How much stack is left |
| `CONFIG_THREAD_RUNTIME_STATS` | The tasks' shares of the time |
| `CONFIG_SCHED_THREAD_USAGE_ANALYSIS`, with the one above | embrOsIdleInfo() |
| `CONFIG_SCHED_CPU_MASK` | EMBR_OS_CORE() on a chip with several |

## Beside Zephyr's own threads

- An `embrOsTaskRef_t` is a `k_tid_t`. Every thread may use Embr's objects, also a cooperative
  one, and each may be signalled.
- The first time that such a thread waits for one, or is signalled, it takes one of
  `CONFIG_EMBR_OS_OTHER_THREADS` places, and keeps it. If none is left, it still waits, but looks
  once in each tick, and embrOsTaskSignal() to it returns `EMBR_OS_NO_MEMORY`. A new thread in
  the memory of an ended one has its place, with the signals that it hasn't taken and a request
  to stop: don't ask such a thread to stop if you use its memory for another.
- Don't call `k_thread_abort()` for a thread that waits for one of Embr's objects: it would stay
  in line. embrOsTaskRequestStop() works for each thread that has a place.
- Threads in user mode (`CONFIG_USERSPACE`) can't call Embr.
- Priorities: 0, the lowest, is `K_LOWEST_APPLICATION_THREAD_PRIO`, and each step up is one less
  in Zephyr's numbers. A cooperative thread is above all tasks. `embrOsTaskStart()` makes none.
- Tasks of one priority take turns if `CONFIG_TIMESLICING` and `CONFIG_TIMESLICE_SIZE` say so.

## Stacks

A stack from EMBR_OS_STACK() will do. Embr aligns it as Zephyr needs it and uses what is left;
the guard of `CONFIG_HW_STACK_PROTECTION` comes out of it, too: up to 128 bytes on a Cortex-M3,
more than 1 KB on RISC-V, and a page on x86.

## What it can't do

| | |
| :-- | :-- |
| embrOsHeapInfo() | `EMBR_OS_UNSUPPORTED`: a program may have many heaps, and none tells its largest block |
| embrOsTaskSetPriority() for a task that holds one of Embr's mutexes | `EMBR_OS_UNSUPPORTED`: Zephyr would undo it at the unlock. It does so, without a word, for a `k_mutex` of your own |
| embrOsTaskList() | An ended task isn't in it any more, also before it is joined |
| embrOsIdleInfo() | Counts how often a core has become idle, and interrupts that wake no task are in the idle time |
| Before `main()` | From `SYS_INIT()` at `PRE_KERNEL_1` or `PRE_KERNEL_2`, embrOsTaskStart() returns `EMBR_OS_CONTEXT`. Later levels are fine |
| `<embr/os/legacy.h>` | Doesn't link |
| `CONFIG_SPIN_VALIDATE` on a 64-bit chip with several cores | Doesn't build: Zephyr's lock is then bigger than an `embrOsSpinLock_t`. The same goes for `CONFIG_TICKET_SPINLOCKS` there |
| `CONFIG_KERNEL_COHERENCE` | Can't be chosen: Embr's waits need stacks that all cores see alike |

`<embr/os/os.hpp>` hasn't been tried with Zephyr yet.

## Tests

`python3 embr.py --run zephyr --install` fetches Zephyr into `.zephyr/` and runs the contract of
`embr::os`, and what is Zephyr's alone ([`tests/contract/`](tests/contract/main.c)), in QEMU: on
a Cortex-M3 and an M4F, and on two RISC-V cores if there is a compiler for them. The cases run
twice, once from `main()` and once from a task of Embr's.

A compiler without thread-local storage, as Arm's own is, will do. Don't turn on
`CONFIG_THREAD_LOCAL_STORAGE` with one: Zephyr then crashes before `main()`.
