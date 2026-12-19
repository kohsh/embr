# OS Interface

**Interface** (C11, host and firmware; `embr::os`). What drivers and apps
need from an RTOS, behind an operations table: tasks, delays, critical
sections, binary semaphores, mutexes, queues and task notifications, with
ISR-safe gives. `embrOsCreate()` returns the backend `EMBR_OS_BACKEND`
selects; `embr::os_backend` aliases the active backend target, and no RTOS
header reaches the code that uses it.

| Backend | Module | Where |
| :-- | :-- | :-- |
| FreeRTOS | [`embr::os_freertos`](freertos/README.md) | firmware (`EMBR_OS_BACKEND=freertos`) |
| none | | host builds: drivers take an `embrOs_t` the tests fake |

API: [`embr_os`](https://kohsh.github.io/embr/group__embr__os.html).
