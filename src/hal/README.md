# HAL Interface

**Interface** (C11, host and firmware; `embr::hal`). The peripherals drivers
use, each an object behind an operations table: GPIO, PWM, quadrature
timers, SPI (with DMA), the system clock and tick, a timebase, UART and the
USB device controller (PCD), flash and the watchdog. `embr::hal_backend` is the backend
`EMBR_HAL_BACKEND` selects.

| Backend | Module | `EMBR_HAL_BACKEND` | Where |
| :-- | :-- | :-- | :-- |
| STM32F4 | [`embr::hal_stm32f4`](stm32f4/README.md) | `stm32f4` | firmware (Arm Cortex-M4F) |
| STM32G4 | [`embr::hal_stm32g4`](stm32g4/README.md) | `stm32g4` | firmware (Arm Cortex-M4F) |
| RP2350 | [`embr::hal_rp2350`](rp2350/README.md) | `rp2350` | firmware (Arm Cortex-M33 & Hazard3 RISC-V) |
| ESP-IDF | [`embr::hal_espidf`](espidf/README.md) | `espidf` | firmware (ESP32-P4 RISC-V & ESP32-S3 Xtensa) |
| host | [`embr::hal_host`](host/README.md) | `host` | host builds and tests |

## What there is

| Header | What | Notes |
| :-- | :-- | :-- |
| `gpio.h`, `pwm.h`, `quad_timer.h` | Pins, PWM outputs, encoders | |
| `spi.h`, `uart.h`, `usb_pcd.h` | Buses and the USB device controller | SPI sends only, so far |
| `flash.h` | The program flash, a region at a time | An object can't touch anything outside its region |
| `watchdog.h` | The watchdog | Up to 32 s on STM32, 16 s on the RP2350, 1 h on the ESP32s |
| `system.h`, `timebase.h` | Clocks, the tick and delays, why the chip was reset, its number | |
| `status.h` | `embrHalStatus_t`, for calls that fail in more than one way | |

## Configs say what is meant

| Setting | How |
| :-- | :-- |
| A pin | `EMBR_HAL_PIN(25)` where pins are numbered (RP2350, ESP32), `EMBR_HAL_STM32_PIN(C, 13)` or, for a peripheral, `EMBR_HAL_STM32_PIN_AF(A, 9, 7)` on STM32. A field left out is no pin |
| SPI speed | `.maxHz`: the fastest the device takes. The bus runs at that or just below |
| PWM | `.frequencyHz`, then `embrHalPwmSetDuty()` from 0 to `EMBR_HAL_PWM_DUTY_FULL`. `embrHalPwmGetFrequencyHz()` says what the hardware really makes |
| Encoder noise | `.glitchNs`: shorter pulses don't count |

Dividers, prescalers and register values are the backend's business; the
arithmetic they share is in `embr/hal/timing.h`. What only one family has, such as
the STM32's DMA streams, goes in the config's `pBackend`
(`embr/hal/stm32/dma.h`).

[Moving to HAL 3.0](../../docs/topics/hal_3_migration.md) lists what to change in a
board's files.

API: [`embr_hal`](https://kohsh.github.io/embr/group__embr__hal.html).
