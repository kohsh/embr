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

API: `embr/hal/lock.h` in [`embr_hal`](https://kohsh.github.io/embr/group__embr__hal.html).
