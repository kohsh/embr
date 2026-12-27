# OS Interface
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |

| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
**Interface** (C11, host and firmware; `embr::os`). What a program needs from an RTOS,
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
the same on every kernel. Include `<embr/os/os.h>`, or only the parts you use.
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |

| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
```c
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
#include <embr/os/os.h>
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |

| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
static embrOsTaskObj_t   s_task;
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
static embrOsSemaphore_t s_ready;
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
EMBR_OS_STACK(s_stack, 1024);
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |

| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
static void
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
s_run
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
(
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
    void *pArg
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
)
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
{
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
    while (embrOsSemaphoreTake(&s_ready, EMBR_OS_WAIT_FOREVER) == EMBR_OS_OK)
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
    {
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
        /* ... an interrupt has called embrOsSemaphoreGive(&s_ready) */
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
    }
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
} /* returning ends the task */
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
```
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |

| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
- **Nothing here uses a heap.** Each object is memory of yours.
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
- **A call says where it may be used,** and returns `EMBR_OS_CONTEXT` where it would have to
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
  wait and can't. There are no variants for interrupts to forget.
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
- **A wait lasts at least as long as asked,** and at most two ticks more.
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
- **What you don't call isn't linked.**
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |

| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
## Which part for which job
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |

| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
| You want to | Take | Header |
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
| :-- | :-- | :-- |
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
| run something beside the rest | a task | `task.h` |
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
| wake one task from an interrupt | a signal: no object at all | `task.h` |
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
| protect data that tasks share | a mutex | `mutex.h` |
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
| protect data that an interrupt uses too | a spin lock, for microseconds | `mutex.h` |
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
| count what happened, or limit how many do something | a semaphore | `semaphore.h` |
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
| wait for one or several of many things | event flags | `event.h` |
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
| hand over items of one size, or the latest value | a queue | `queue.h` |
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
| hand over bytes, or messages of any length | a stream | `stream.h` |
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
| get out of an interrupt and do the rest later | a work queue | `work.h` |
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
| do something every so often | a timer | `timer.h` |
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
| have memory come and go without a heap | a pool | `pool.h` |
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
| wait several times, but not longer than so much | a deadline | `time.h` |
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
| know how much stack and heap is left | | `info.h` |
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
| write it in C++ | [the same in C++](include/embr/os/os.hpp) | `os.hpp` |
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |

| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
`embrOsTimer_t` counts milliseconds in a task and may wait. For microseconds, in an
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
interrupt, take the HAL's `embrHalTimer_t`.
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |

| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
## In C++
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |

| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
`<embr/os/os.hpp>` has the same objects for C++20, set up by their constructors, with times
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
of `std::chrono` and mutexes that `std::scoped_lock` takes
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
([an example](../../examples/os_cpp/main.cpp)):
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |

| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
```cpp
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
embr::os::Queue<Reading, 4> readings;
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
embr::os::Task<2048>        filter;
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |

| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
while (const auto reading = readings.receive(1s)) { ... }
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
```
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |

| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
It uses neither the heap nor exceptions, and compiles to the same code as the C calls. Only
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
`receive()` that returns an `optional` copies the item once more; `receive(item)` doesn't.
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |

| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
## What it costs
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |

| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
On a Cortex-M4 with FreeRTOS, with `-Os`. What a program doesn't call isn't linked, and of a
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
part only the functions that it does call. The kernel itself comes on top.
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |

| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
<!-- os-cost begin -->
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
<!-- os-cost end -->
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |

| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
`python3 embr.py --run os-cost` measures it and fails if a part has grown by a tenth, or if
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
C++ costs more than C; `--write` updates the table.
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |

| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
## Backends
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |

| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
| Backend | Module | Where |
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
| :-- | :-- | :-- |
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
| FreeRTOS | [`embr::os_freertos`](freertos/README.md) | firmware (`EMBR_OS_BACKEND=freertos`; STM32F4, STM32G4, RP2350 ARM & RISC-V) |
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
| ESP-IDF | [`embr::os_espidf`](espidf/README.md) | firmware (`EMBR_OS_BACKEND=espidf`; ESP32-P4 & ESP32-S3, both cores) |
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
| A computer | [`embr::os_host`](host/README.md) | host builds: real threads, and a clock that a test may move |
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
| None | `embr::os_none` | firmware (`EMBR_OS_BACKEND=none`): nothing can wait; the rest works between interrupts and the program |
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |

| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
Tasks and the mutex are each kernel's own. Everything else is one implementation
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
(`common/`), which needs three things from a kernel: a spin lock, waking a task, and
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
waiting. So it behaves the same everywhere, and ThreadSanitizer checks on a computer what
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
runs on the chips.
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |

| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
What each header promises is a list of cases in `contract/`. They run on the host
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
(`tests/ContractTest.cpp`) and on every board
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
([`os_parts`](../../examples/os_parts/main.c)).
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |

| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
`<embr/os/legacy.h>` has the calls of `os` 1.x until `os` 3.0:
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
[Moving to OS 2.0](../../docs/topics/os_2_migration.md).
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |

| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
API: [`embr_os`](https://kohsh.github.io/embr/group__embr__os.html).
| Part | Flash, bytes | An object, bytes |
| :-- | --: | --: |
| Time, status, context | 864 | |
| Tasks and signals | 1073 | 320 |
| Mutexes | 348 | 112 |
| Waiting, for all below | 548 | |
| Semaphores | 380 | 20 |
| Event flags | 476 | 20 |
| Queues | 1316 | 36 |
| Streams and messages | 2152 | 36 |
| Pools | 588 | 36 |
| Work queues | 1472 | 352 |
| Timers, on a work queue | 348 | 64 |
