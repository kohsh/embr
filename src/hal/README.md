# HAL Interface

**Interface** (C11, host and firmware; `embr::hal`). The peripherals drivers
use, each an object behind an operations table: GPIO, PWM, quadrature
timers, SPI (with DMA), the system clock and tick, a timebase, UART and the
USB device controller (PCD), I2C, CAN, flash, the watchdog, random numbers and the DAC; and timers and pin interrupts that call back. `embr::hal_backend` is the backend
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
| `gpio_irq.h` | A callback when a pin changes | On STM32, pins with the same number share a line: one of them at a time |
| `timer.h` | A microsecond clock, and any number of timers that call back, once or periodically | One hardware timer for all: TIM2 or TIM5 on STM32, alarm 1 of TIMER0 on the RP2350, `esp_timer` on the ESP32s |
| `i2c.h` | I2C controller, 7-bit addresses | 400 kHz on the STM32F4, 1 MHz on the others |
| `spi.h` | SPI master, both directions, polled or by DMA | Declare receive buffers with `EMBR_HAL_DMA_BUFFER()` (`dma.h`) |
| `uart.h` | Serial ports: byte by byte, or in the background into a ring and from memory | On STM32 the background needs DMA streams in `pBackend`. Read the ring before it is full, or the oldest bytes go |
| `adc.h` | Analog inputs: one, all, or thousands of scans in the background. 0 to 65535 is zero to full scale on every chip | One batch holds up to 65535 values on STM32. ESP32: 83,000 values a second at most |
| `usb_pcd.h` | The USB device controller | |
| `can.h` | CAN, and CAN FD on the STM32G4 | STM32G4, ESP32s |
| `rng.h` | Random bytes, or none if the generator fails | Not on the STM32F411. On the ESP32s the noise comes from the ADC, so not while that is in use |
| `dac.h` | Analog output: a value, or a waveform by DMA | STM32G4 |
| `flash.h` | The program flash, a region at a time | An object can't touch anything outside its region |
| `watchdog.h` | The watchdog | Up to 32 s on STM32, 16 s on the RP2350, 1 h on the ESP32s |
| `system.h`, `timebase.h` | Clocks, the tick and delays, why the chip was reset, its number | |
| `sleep.h` | Stops the core until an interrupt or a time | Clocks and peripherals go on. For programs without an OS |
| `power.h` | Stops the clocks, too, or turns the chip off, until a time, a pin or a timer | After the first the program goes on where it was, with its tick and timers right; after the second it starts anew. Transfers, PWM, encoders and USB keep the clocks. [Low Power](../../docs/topics/low_power.md); what it saves hasn't been measured |
| `retained.h` | A few bytes that outlive resets and being off | At least 20, with a checksum. Gone without power |
| `status.h` | `embrHalStatus_t`, for calls that fail in more than one way | |

A chip without one of them still has the header: `Create()` returns false and calls
return `EMBR_HAL_UNSUPPORTED`. `EMBR_HAL_HAS_CAN` and its like are 1 or 0 for the
preprocessor. Naming such a peripheral in `EMBR_MODULES` stops CMake.

## Callbacks

A callback runs in the interrupt: keep it short. Once `embrHalTimerStop()`,
`embrHalGpioIrqDisable()` or a `Cancel()` has returned, the callback isn't running on any core and
won't again, so what it uses can go. A callback may start, stop, enable and disable
anything, itself included.

`irq/` holds what interrupts and tasks share, without vendor code: the timer list, the
callback slots, who may use a peripheral while a transfer runs or is cancelled
(`async_gate.h`), and on top of that whatever starts, ends with an interrupt and may be
cancelled (`async_op.h`): SPI, the ADC and the UART. A backend only starts and stops its
hardware and says whether it is done. Three kinds of test check it: with the interrupt at every step and
with a thread as the other core on the host, and in the real firmware with an interrupt
at every instruction ([`irq_sweep`](../../examples/irq_sweep/main.c)).

On STM32 the vector table is the program's: `TIM5_IRQHandler` (or `TIM2_`) calls
`embrHalClockIrqHandler()`, the `EXTI` handlers call `embrHalGpioIrqHandler()`, and a DMA
stream's handler calls its peripheral's, such as `embrHalUartDmaRxIrqHandler()`. The
[examples](../../examples/README.md) show each.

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
