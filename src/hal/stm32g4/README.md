# HAL Backend: STM32G4

**Backend** (C11, firmware; `embr::hal_stm32g4`). The [HAL](../README.md) on
ST's STM32CubeG4 HAL, fetched through stm32-cmake. ST's headers stay private
to this module. The product's `stm32g4xx_hal_conf.h` comes from
`EMBR_STM32_HAL_CONF_DIR` (default: `config/`).

`embrHalSystemInit()` first points `VTOR` at the executable's own vector
table (`g_pfnVectors`), so the same code runs from the start of flash or
from an [Embr Boot](../../boot/README.md) app slot.

The microsecond clock and its timers run on TIM2 or TIM5, which have 32 bits; pin
interrupts come through EXTI. The program's vector table calls
`embrHalClockIrqHandler()` and `embrHalGpioIrqHandler()`.

API: [`embr_hal_stm32g4`](https://kohsh.github.io/embr/group__embr__hal__stm32g4.html).
