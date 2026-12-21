# HAL Interface

**Interface** (C11, host and firmware; `embr::hal`). The peripherals drivers
use, each an object behind an operations table: GPIO, PWM, quadrature
timers, SPI (with DMA), the system clock and tick, a timebase, UART and the
USB device controller (PCD). `embr::hal_backend` is the backend
`EMBR_HAL_BACKEND` selects.

| Backend | Module | `EMBR_HAL_BACKEND` | Where |
| :-- | :-- | :-- | :-- |
| STM32F4 | [`embr::hal_stm32f4`](stm32f4/README.md) | `stm32f4` | firmware (Arm Cortex-M4F) |
| STM32G4 | [`embr::hal_stm32g4`](stm32g4/README.md) | `stm32g4` | firmware (Arm Cortex-M4F) |
| RP2350 | [`embr::hal_rp2350`](rp2350/README.md) | `rp2350` | firmware (Arm Cortex-M33 & Hazard3 RISC-V) |
| ESP-IDF | [`embr::hal_espidf`](espidf/README.md) | `espidf` | firmware (ESP32-P4 RISC-V & ESP32-S3 Xtensa) |
| host | [`embr::hal_host`](host/README.md) | `host` | host builds and tests |

API: [`embr_hal`](https://kohsh.github.io/embr/group__embr__hal.html).
