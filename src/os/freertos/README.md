# OS Backend: FreeRTOS

**Backend** (C11, firmware; `embr::os_freertos`). The [OS interface](../README.md)
on the FreeRTOS kernel (V11.3.3, `heap_4`), which it fetches. The kernel's
headers stay private to this module.

The product's `FreeRTOSConfig.h` comes from `EMBR_FREERTOS_CONFIG_DIR`
(default: `config/`, the one Embr's own builds use). The port comes from the
firmware target (`EMBR_FREERTOS_PORT`, e.g. `GCC_ARM_CM4F`,
`GCC_ARM_CM33_NTZ_NONSECURE`, or `RP2350_RISC-V`). Stack overflow
and allocation failure are reported to the handler named with `embrOsOnFatal()`,
then the chip halts. The config needs `INCLUDE_xSemaphoreGetMutexHolder` 1 and
`configTASK_NOTIFICATION_ARRAY_ENTRIES` of 2 or more.

Nothing in `<embr/os/os.h>` allocates. For a kernel without a heap, set
`configSUPPORT_DYNAMIC_ALLOCATION` to 0 in the config and `EMBR_FREERTOS_HEAP=OFF` in CMake;
`<embr/os/legacy.h>` then doesn't link.

While no task is ready, the core stops until the next interrupt, if the config has
`configUSE_IDLE_HOOK` 1. Define `vApplicationIdleHook()` to do something else there.

`EMBR_OS_CORES=2` in CMake (`embr.py --run examples --cores 2`) runs tasks on both cores of the
RP2350, with Embr's own config; a task's `core` pins it. In an interrupt, don't call
`xTaskGetSchedulerState()` then: it takes the kernel's lock for tasks. While one core erases or
programs the flash, nothing can be read from it: the HAL, the updater and all else that uses the
Pico SDK's `flash_safe_execute()` have the other core wait in RAM meanwhile, for which there is
one more task.

On RP2350 Hazard3 (`RP2350_RISC-V`) this module also supplies the tick
(`rp2350_riscv_tick.c`): the community port's single-core tick handler never
switches context, so its weak `vPortSetupTimerInterrupt()` is replaced by one
whose SIO machine-timer interrupt calls `vTaskSwitchContext()` when
`xTaskIncrementTick()` asks for it.
