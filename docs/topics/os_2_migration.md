# Moving to OS 2.0

Embr 4.0 has a new OS interface. The calls lose their first argument, objects are memory of
yours, and there is a status where there was a `bool`. VMX Deck's firmware moved with 200
changed lines in nine files.

You needn't move at once: include `<embr/os/legacy.h>` in place of `<embr/os/os.h>`, and
everything is as it was. One file can't include both; one program may use both. The old
calls go in `os` 3.0.

**The drivers have moved.** `drv_serial_uart`, `drv_serial_usb`, `drv_st7789` and `os_hal`
2.0 take no `os` any more, nor semaphores and mutexes.

## Calls

| Before | After |
| :-- | :-- |
| `embrOsCreate(&config)` | Nothing. `onFatal` is `embrOsOnFatal(handler, pCtx)`, and gets the task's name beside the reason |
| `embrOsStartScheduler(&os)` | `embrOsKernelRun()`. On ESP-IDF it returns `EMBR_OS_OK`: return from `main()` then |
| `embrOsIsSchedulerRunning(&os)` | `embrOsCanWait()`: false in an interrupt, too |
| `embrOsNowMs(&os)` | `embrOsNowMs()`, or `embrOsNowMs64()`, which doesn't start over |
| `embrOsDelayMs(&os, ms)` | `embrOsSleepMs(ms)`. Before the kernel runs it returns `EMBR_OS_CONTEXT` at once: use `embrHalSystemDelayMs()` there |
| `embrOsDelayUntilMs(&os, &last, period)` | `embrOsSleepUntilNext(&next, period)`, with 64 bits |
| `embrOsEnterCritical(&os)` | `state = embrOsSpinLockTake(&lock)`, with a lock for each piece of data |
| `embrOsMutexCreate(&os)` | `embrOsMutexInit(&mutex, EMBR_OS_MUTEX_PLAIN)` |
| `embrOsMutexLock(&os, pMutex, ms)` | `embrOsMutexLock(&mutex, ms) == EMBR_OS_OK` |
| `embrOsSemCreateBinary(&os)` | `embrOsSemaphoreInit(&semaphore, 0U, 1U)` |
| `embrOsSemGive()`, `embrOsSemGiveFromIsr()` | `embrOsSemaphoreGive(&semaphore)` |
| `embrOsQueueCreate(&os, 8, sizeof(item_t))` | `EMBR_OS_QUEUE_TYPE(items, item_t, 8)`, then `itemsInit()`, `itemsSend()` and `itemsReceive()` |
| `embrOsTaskCreate(&os, entry, "name", words, pArg, priority)` | `EMBR_OS_STACK(stack, bytes)` and `embrOsTaskStart(&task, &config, stack, sizeof stack)`. **Bytes, not words** |
| `embrOsTaskCurrent(&os)` | `embrOsTaskSelf()` |
| `embrOsTaskNotifyGive()`, `...FromIsr()` | `embrOsTaskSignal(task, bits)` |
| `embrOsTaskNotifyTake(&os, ms)` | `embrOsTaskWaitSignal(bits, NULL, ms)`. Bits, not a count |
| `embrOsGetHeapStats()`, `embrOsGetTaskStackHwm()` | `embrOsHeapInfo()`, `embrOsTaskStackLeft()`, in bytes |

A status that mustn't be ignored gives a warning if it is.

## Drivers

| Before | After |
| :-- | :-- |
| `.os`, `.pTxDoneSem`, `.pTxMutex`, `.pDmaDoneSem` | gone |
| `.pRxNotifyTask = pTask` | `.rxTask = embrOsTaskSelf(), .rxSignal = 1U`, and the task waits with `embrOsTaskWaitSignal(1U, ...)` |
| `embrDrvSerialUartSetRxTask(&uart, pTask)` | `embrDrvSerialUartSetRxTask(&uart, task, 1U)` |
| `embrOsHalWaiterInit(&waiter, os)` | `embrOsHalWaiterInit(&waiter)` |

## A `FreeRTOSConfig.h` of your own

- `INCLUDE_xSemaphoreGetMutexHolder` 1.
- `configTASK_NOTIFICATION_ARRAY_ENTRIES` 2 or more: Embr uses the second slot.
- `configTOTAL_HEAP_SIZE` can go down. Embr doesn't use the heap any more; stacks and
  objects are static, and show in the linker's map.

Each missing setting stops the build with a message.

## Tests

A fake `embrOs_t` for a driver's tests isn't needed: link `embr::os_host`. Its clock can be
moved by hand, and `embrOsHostOnWait()` is the place to answer for the hardware. See the
[host backend](../../src/os/host/README.md).
