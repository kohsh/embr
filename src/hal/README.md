# HAL Interface

**Interface** (C11, host and firmware; `embr::hal`). The peripherals drivers
use, each an object behind an operations table: GPIO, PWM, quadrature
timers, SPI (with DMA), the system clock and tick, a timebase, UART and the
USB device controller (PCD). `embr::hal_backend` is the backend
`EMBR_HAL_BACKEND` selects.

| Backend | Module | Where |
| :-- | :-- | :-- |
| STM32F4 | [`embr::hal_stm32f4`](stm32f4/README.md) | firmware |
| host | [`embr::hal_host`](host/README.md) | host builds and tests |

API: [`embr_hal`](https://kohsh.github.io/embr/group__embr__hal.html).
