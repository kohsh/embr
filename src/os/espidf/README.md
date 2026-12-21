# OS Backend: ESP-IDF

**Backend** (C11, firmware; `embr::os_espidf`). The [OS interface](../README.md)
on ESP-IDF's own FreeRTOS (SMP across both cores of the ESP32-P4 and
ESP32-S3), for `EMBR_OS_BACKEND=espidf` / `EMBR_HAL_BACKEND=espidf`. ESP-IDF's
headers stay private to this module.

What differs from [`embr::os_freertos`](../freertos/README.md):

- ESP-IDF starts the scheduler before `app_main()`. `embrOsStartScheduler()`
  therefore ends the calling task; the tasks created before it keep running.
- `enterCritical`/`exitCritical` take a spinlock, so they hold off the other
  core too.
- `taskCreate` takes its stack in words, like everywhere else; ESP-IDF is
  given bytes. `getTaskStackHwm` answers in words too.
- Heap figures come from `heap_caps` (`MALLOC_CAP_DEFAULT`).
- ESP-IDF owns the stack-overflow and allocation-failure hooks. They panic
  and restart, so the `onFatal` hook passed to `embrOsCreate()` is not called
  for them.
