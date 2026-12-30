# OS Backend: ESP-IDF

**Backend** (C11, firmware; `embr::os_espidf`). The [OS interface](../README.md)
on ESP-IDF's own FreeRTOS (SMP across both cores of the ESP32-P4 and
ESP32-S3), for `EMBR_OS_BACKEND=espidf` / `EMBR_HAL_BACKEND=espidf`. ESP-IDF's
headers stay private to this module.

What differs from [`embr::os_freertos`](../freertos/README.md):

- ESP-IDF runs its kernel before `app_main()`, so embrOsKernelRun() returns at once; the
  tasks already started keep running.
- A spin lock is ESP-IDF's `portMUX_TYPE`, so it holds off the other core too.
- A task's stack is given in bytes, as everywhere; a task may be pinned to either core.
- The clock is `esp_timer`'s, 64 bits wide, so it reads the same from both cores.
- After a stack overflow the handler named with embrOsOnFatal() is called, then
  ESP-IDF restarts the chip. A failed allocation isn't fatal here.
