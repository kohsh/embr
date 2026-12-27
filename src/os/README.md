# OS Interface

**Interface** (C11, host and firmware; `embr::os`). What drivers and apps
need from an RTOS, behind an operations table: tasks, delays, critical
sections, binary semaphores, mutexes, queues and task notifications, with
ISR-safe gives. `embrOsCreate()` returns the backend `EMBR_OS_BACKEND`
selects; `embr::os_backend` aliases the active backend target, and no RTOS
header reaches the code that uses it.

| Backend | Module | Where |
| :-- | :-- | :-- |
| FreeRTOS | [`embr::os_freertos`](freertos/README.md) | firmware (`EMBR_OS_BACKEND=freertos`; STM32F4, STM32G4, RP2350 ARM & RISC-V) |
| ESP-IDF | [`embr::os_espidf`](espidf/README.md) | firmware (`EMBR_OS_BACKEND=espidf`; ESP32-P4 & ESP32-S3 SMP FreeRTOS) |
| none | | host builds: drivers take an `embrOs_t` the tests fake |

A wait lasts at least as long as asked, and at most two ticks more. A task ends when its
function returns. [`os_contract`](../../examples/os_contract/main.c) checks this and the
rest on each kernel, and `common/ticks.h` is the arithmetic that the backends share.

API: [`embr_os`](https://kohsh.github.io/embr/group__embr__os.html).
