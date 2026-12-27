# Where the HAL and the OS Meet

**Library** (C11, host and firmware; `embr::os_hal`). The [HAL](../hal/README.md)
and the [OS interface](../os/README.md) don't know about each other. What needs
both is here.

## Sharing HAL objects between tasks

Off by default: a HAL object belongs to one task at a time, and different objects
may be used from different tasks. With

```cmake
set(EMBR_HAL_THREAD_SAFE ON)
```

any task on any core may use any object. Each object then holds a lock in its own
memory, and `embrHalSpiTransmit()` and the like take it:

| Build | The lock | Waiting |
| :-- | :-- | :-- |
| FreeRTOS, ESP-IDF | a static mutex with priority inheritance | the task sleeps |
| No OS | an atomic flag, for code on two cores | polls |
| Host | a standard mutex, for tests | the thread sleeps |

- The time to wait for the lock is the call's own timeout. A call that only starts
  something doesn't wait.
- Interrupts never take a lock.
- `Create()` isn't covered: create an object before you share it.
- The option changes the objects' size, so it holds for the whole program.

## Sleeping during a transfer

`embr/os_hal/waiter.h`: a task starts a transfer and sleeps until its interrupt, so
that others can run. Name the waiter in the peripheral's config:

```c
static embrOsHalWaiter_t s_waiter;

embrOsHalWaiterInit(&s_waiter, os);
config.doneCb   = embrOsHalWaiterDone;
config.pDoneCtx = &s_waiter;
...
embrOsHalSpiTransfer(&s_waiter, &spi.iface, tx, rx, sizeof rx, 100U);
```

After a timeout the transfer is cancelled, and its interrupt can't wake the next wait.
`embrOsHalI2cTransfer()` and `embrOsHalAdcScans()` do the same for I2C and the ADC, and
`embrOsHalWaiterWait()` for whatever else calls back with a status. A UART has a waiter of
its own, `embrOsHalUartWaiter_t`, as one task may send with `embrOsHalUartTransmit()` while
another sleeps in `embrOsHalUartReceive()`. [`os_wait`](../../examples/os_wait/main.c) shows a second
task getting the CPU meanwhile.

API: [`embr_os_hal`](https://kohsh.github.io/embr/group__embr__os__hal.html), and
`embr/hal/lock.h` in [`embr_hal`](https://kohsh.github.io/embr/group__embr__hal.html).
