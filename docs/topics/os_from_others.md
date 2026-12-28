# Coming From Another RTOS

The calls of [`embr::os`](../../src/os/README.md) beside those that you may know. What
**behaves** differently comes after the table; it matters more than the names.

| To | FreeRTOS | CMSIS-RTOS2 | Zephyr | Embr |
| :-- | :-- | :-- | :-- | :-- |
| start a task | `xTaskCreateStatic()` | `osThreadNew()` | `k_thread_create()` | `embrOsTaskStart()` |
| wait for its end | not there | `osThreadJoin()` | `k_thread_join()` | `embrOsTaskJoin()` |
| ask it to stop | not there | not there | not there | `embrOsTaskRequestStop()` |
| sleep | `vTaskDelay()` | `osDelay()` | `k_msleep()` | `embrOsSleepMs()` |
| run at a steady pace | `xTaskDelayUntil()` | `osDelayUntil()` | a `k_timer` | `embrOsSleepUntilNext()` |
| wake one task | `xTaskNotify()` | `osThreadFlagsSet()` | `k_wakeup()`, a semaphore | `embrOsTaskSignal()` |
| wait to be woken | `xTaskNotifyWait()` | `osThreadFlagsWait()` | a semaphore | `embrOsTaskWaitSignal()` |
| lock data | `xSemaphoreTake()` on a mutex | `osMutexAcquire()` | `k_mutex_lock()` | `embrOsMutexLock()` |
| lock out interrupts | `taskENTER_CRITICAL()` | not there | `k_spin_lock()` | `embrOsSpinLockTake()` |
| count | `xSemaphoreGive()` | `osSemaphoreRelease()` | `k_sem_give()` | `embrOsSemaphoreGive()` |
| wait for a count | `xSemaphoreTake()` | `osSemaphoreAcquire()` | `k_sem_take()` | `embrOsSemaphoreTake()` |
| set flags | `xEventGroupSetBits()` | `osEventFlagsSet()` | `k_event_post()` | `embrOsEventSet()` |
| wait for flags | `xEventGroupWaitBits()` | `osEventFlagsWait()` | `k_event_wait()` | `embrOsEventWait()` |
| send an item | `xQueueSend()` | `osMessageQueuePut()` | `k_msgq_put()` | `embrOsQueueSend()` |
| receive an item | `xQueueReceive()` | `osMessageQueueGet()` | `k_msgq_get()` | `embrOsQueueReceive()` |
| send bytes | `xStreamBufferSend()` | not there | `k_pipe_write()` | `embrOsStreamWrite()` |
| send messages of any length | `xMessageBufferSend()` | not there | not there | `embrOsMessageSend()` |
| do it later, in a task | `xTimerPendFunctionCall()` | not there | `k_work_submit()` | `embrOsWorkSubmit()` |
| do it at a time | `xTimerStart()` | `osTimerStart()` | `k_timer_start()` | `embrOsTimerStart()` |
| take a block of memory | not there | `osMemoryPoolAlloc()` | `k_mem_slab_alloc()` | `embrOsPoolTake()` |
| list the tasks | `uxTaskGetSystemState()` | `osThreadEnumerate()` | `k_thread_foreach()` | `embrOsTaskList()` |

## What is different

**From all of them**

- **You own the memory.** Each object, and each stack, is a variable of yours. No call allocates,
  so none fails for want of memory once the program is up.
- **Milliseconds, never ticks.** A wait lasts at least as long as you say, and at most two ticks
  more.
- **A task ends by returning,** and somebody joins it. Nobody can end it from outside, as it may
  hold a lock: `embrOsTaskRequestStop()` asks, and that task's sleeps and waits then return
  `EMBR_OS_DELETED`. Only a wait for a mutex goes on.
- **The compiler warns** if you ignore what a lock or a wait returns.

**From FreeRTOS**

- **No `FromISR()` calls.** The same function finds out where it is. In an interrupt it takes
  `EMBR_OS_NO_WAIT`, and one that would have to wait returns `EMBR_OS_CONTEXT`. There is no
  `portYIELD_FROM_ISR()` either.
- **Stacks are in bytes,** not in words.
- **A critical section has a lock** of its own, one for each piece of data. So the same code is
  right on two cores.
- **Timers run in a task that you start** with `embrOsWorkQueueStart()`, with a priority and a
  stack that you choose. They may wait, and hold up only what shares their queue.
- **Stopping a timer or a piece of work waits** until its function is over. After that its memory
  is yours.

**From CMSIS-RTOS2**

- A higher number is a higher priority there, too, but there are seven: use
  `EMBR_OS_PRIORITY_LOW` to `EMBR_OS_PRIORITY_REALTIME`.
- `osEventFlagsWait()` clears the flags that it waited for unless you say otherwise. Here it takes
  `EMBR_OS_EVENT_CLEAR`.

**From Zephyr**

- A higher number is a **higher** priority here. In Zephyr it is a lower one.
- A mutex may be locked again by its holder only if you say so: `EMBR_OS_MUTEX_RECURSIVE`.
- There are no cooperative tasks, and no `SYS_INIT()`: `main()` starts what you want.

## Beside the kernel

Embr runs on the kernel, it doesn't replace it. A library that wants FreeRTOS or ESP-IDF works
next to it, and its tasks show up in `embrOsTaskList()`. In a Zephyr application, Embr is
[a module like any other](../../src/os/zephyr/README.md).
