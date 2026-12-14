# OS Backend: FreeRTOS

**Backend** (C11, firmware; `embr::os_freertos`). The [OS interface](../README.md)
on the FreeRTOS kernel (V11.3.3, `heap_4`), which it fetches. The kernel's
headers stay private to this module.

The product's `FreeRTOSConfig.h` comes from `EMBR_FREERTOS_CONFIG_DIR`
(default: `config/`, the one Embr's own builds use). The port comes from the
firmware target (`EMBR_FREERTOS_PORT`, e.g. `GCC_ARM_CM4F`). Stack overflow
and allocation failure are reported through the hook the app passes to
`embrOsCreate()`, then halt.
