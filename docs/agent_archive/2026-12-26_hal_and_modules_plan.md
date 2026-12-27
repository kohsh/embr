# HAL and Module Selection Plan

**Status:** done (2026-12-26). Embr 3.0.0 and VMX Deck 0.7.3 have all of it. What
comes next is in the [low-power plan](../future_work/2026-12-26_low_power_plan.md) and the
[OS interface plan](../future_work/2026-12-26_os_interface_plan.md).

Two goals:

1. A HAL that covers what the supported chips have in common, with the same
   call meaning the same thing on each of them.
2. Builds that compile only what a product uses.

Every peripheral comes with an implementation for each chip that has it, a
Renode twin, an example app, and tests. Nobody has bench-tested the newer
boards: until someone does, "works" means "works in Renode", and the docs say so.

## Decisions

Settled with the maintainer on 2026-12-26:

| Question | Decision |
| :-- | :-- |
| Old, STM32-shaped settings | Replaced in one go in 3.0.0; VMX Deck moves right after |
| Transfers | Blocking, with a callback, and OS-aware waiting on top |
| Thread safety | A build option; when on, every object holds its own static lock |
| No modules listed | Everything is built, as today |
| Releases | One: 3.0.0, when all stages are done |
| CI | Pull requests run blink and the examples they affect; `main` runs them all |
| Examples | Without an OS, and one on FreeRTOS for the OS-aware waiting |
| Device drivers | A BME280 sensor (I2C) and a SPI NOR flash, with twins |
| CAN | Classic and FD; FD reports "unsupported" on the ESP32s |
| Boards | None on the bench for now. Everything is fully covered in Renode |

## Where Embr is today

- The HAL has GPIO, PWM, quadrature, SPI (transmit only), UART, USB device,
  timebase and system.
- Its types follow the STM32: ports, alternate functions, timer prescalers and
  DMA streams. The other backends reinterpret them.
- Flash, watchdog, chip ID and reset cause exist, but inside Embr Boot.
- The linker already drops unused functions. Compile time is the cost, and it is
  mostly vendor code (measured on VMX Deck's firmware, compile work summed):

| Build | Total | Vendor | Largest waste |
| :-- | --: | --: | :-- |
| Pico 2, Arm | 94 s | 94 % | 70 s compiling the same SDK files again (747 objects, 134 sources) |
| ESP32-P4 | 115 s | 95 % | mbedTLS, 29 s |
| STM32G474 | 10 s | 52 % | small; the CMSIS download is 340 MB |

## What each chip has

| Peripheral | F411 | G474 | RP2350 | ESP32-P4 | ESP32-S3 |
| :-- | :-: | :-: | :-: | :-: | :-: |
| Flash, watchdog, reset cause, chip ID | yes | yes | yes | yes | yes |
| Microsecond clock, timers | yes | yes | yes | yes | yes |
| GPIO interrupts | yes | yes | yes | yes | yes |
| I2C controller | yes | yes | yes | yes | yes |
| SPI, both directions | yes | yes | yes | yes | yes |
| ADC | yes | yes | yes | yes | yes |
| UART with DMA | yes | yes | yes | yes | yes |
| Sleep until an interrupt or a time | yes | yes | yes | yes | yes |
| Random numbers | no | yes | yes | yes | yes |
| CAN | no | yes (FDCAN) | no | yes (TWAI) | yes (TWAI) |
| DAC | no | yes | no | no | no |

A backend without a peripheral doesn't define its target, and
`EMBR_HAL_HAS_<NAME>` is 0. Using it anyway fails when CMake configures, not on
the device.

## API rules (HAL 3.0)

- **Say what is meant.** SPI takes a highest clock in Hz, PWM a frequency and a
  duty cycle, timers a time. The backend picks prescalers, and can report what
  it chose.
- **A pin is one opaque value** that the backend makes. Alternate functions and
  DMA streams go into a backend's own config, reached by one pointer.
- **Same shape as now:** a config struct, an object with fixed storage, an
  operations table, no heap, no global state in drivers.
- **Errors have names:** `embrHalStatus_t` (ok, busy, timeout, invalid, nack,
  bus error, unsupported) and not `bool`, wherever there is more than one way to
  fail.
- **Every function says where it may be called:** task, interrupt, or both.

### Waiting

| Call | Waits by | Needs |
| :-- | :-- | :-- |
| `embrHal<Name>Transfer(..., timeoutMs)` | polling | nothing |
| `embrHal<Name>Start(..., callback)` | not at all; the callback runs in the interrupt | nothing |
| `embrOsHal<Name>Transfer(..., timeoutMs)` | sleeping, so other tasks run | an OS backend |

The third is its own module on top of the HAL and OS interfaces. The HAL itself
still knows nothing about an OS.

### Thread safety

`EMBR_HAL_THREAD_SAFE` (CMake, off by default) decides for the whole build.

- **Off:** one task owns an object. Different objects can be used from different
  tasks and cores at once. No cost.
- **On:** any task on any core may call any object. Each object holds an
  `embrHalLock_t` in its own storage, so nothing is allocated. The OS backend
  supplies the lock (on FreeRTOS, a static mutex with priority inheritance).
  Without an OS it is an atomic flag that waiting code polls; interrupts stay on, as they never take it.
- Both: stopping is safe while the object's interrupt runs on the other core, and
  functions marked for interrupts never take the lock.

The option changes the objects' size, so it is a public definition of
`embr::hal`, and a program can't mix the two.

### Interrupts

- A callback runs in the interrupt. Its comment says so, and what it may call.
- After `stop` or `disable` returns, the callback doesn't run again, from any core.
- Starting an operation in its own completion callback works.
- State shared with an interrupt goes through `embr/hal/atomic.h` or a critical
  section, never through plain variables.

## Tests

| Level | What | Where |
| :-- | :-- | :-- |
| Unit | Argument checks and arithmetic (clock dividers, PWM periods, I2C timing) against each chip's limits | host |
| Contract | One suite per peripheral for the promises above, run against the fake | host |
| Concurrency, threads | The shared interrupt logic with a thread as the interrupt | host, ThreadSanitizer |
| Concurrency, exhaustive | The same logic with the interrupt placed at every step of the other side | host |
| Concurrency, on target | An interrupt raised after every single instruction of the critical window, in the real firmware | Renode |
| End to end | The example app on each board, checked over UART and through the twin | Renode |

Everything runs with `EMBR_HAL_THREAD_SAFE` off and on. With it on, tasks on both
cores also share one object, and the test checks that no transfer is mixed up or
lost.

The logic that interrupts share with tasks (queues, the timer list, edge
counts) is written once, without vendor code, so the host tests test what the
device runs. Every concurrency test is checked by planting the bug it is for:
a test that can't fail proves nothing.

## Example apps

One folder per peripheral in `examples/`, with one `main.c` for all boards and
the pins in the board's package. Each prints what it does over UART and ends
with `PASS` or `FAIL <reason>`. People use them as examples, and
`embr.py --run examples --board <board>` runs the same files in Renode.

## Module selection

```cmake
set(EMBR_MODULES drv_st7789 drv_encoder hal_i2c)
```

- Each `module.cmake` already lists what it needs. Embr reads all of them first,
  adds up what the list needs, and only enters those folders.
- Drivers name the HAL peripherals they call, and a product can list `hal_spi` and
  the like. Only those are compiled, with only their vendor files. An encoder alone
  compiles 17 files and not 113 on STM32, 65 and not 553 on the Pico 2, but 478 and
  not 540 on the ESP32-S3, as ESP-IDF's base brings most of itself along.
- Without `EMBR_MODULES`, everything is built, as today.
- No on/off option per feature: their combinations can't all be tested.
- CI builds a minimal blink on each board and fails when it compiles more files,
  or gets larger, than its recorded budget.

## Stages

Each stage is its own pull request or more, and leaves `main` passing.

| # | Stage | Done when | State |
| --: | :-- | :-- | :-- |
| 1 | Pico libraries link SDK headers only | One copy of each SDK file per program; both Pico 2 boards pass the Renode suite | done |
| 2 | `EMBR_MODULES`; smaller downloads | Any single module builds alone on each backend, checked by CI | done |
| 3 | `examples/`, the Renode runner; blink | Blink passes on six boards | done |
| 4 | HAL 3.0: the API rules, thread safety, only the peripherals in use | VMX Deck builds and passes on it, with the option off and on | done |
| 5 | Flash, watchdog, reset cause, chip ID | The `flash` and `reset` examples pass on six boards | done |
| 6 | Microsecond clock, timers; GPIO interrupts; the interrupt-sweep harness | The sweep passes on six boards, and finds a planted race | done |
| 7 | I2C and BME280; SPI in both directions and SPI NOR flash; OS-aware waiting | Both drivers pass against their twins | done |
| 8 | ADC; UART with DMA | Values fed to the twin arrive; no byte is lost at full rate | done |
| 9 | Sleep | The twin shows the core stopped, and each wake-up source works | done |
| 10 | Random numbers, CAN and CAN FD, DAC | On the chips that have them | done |
| 11 | Release 3.0.0; VMX Deck moves to it | Both released | done |

Embr Boot keeps its own flash and watchdog code: it has to stay small, and on the
ESP32s it writes where ESP-IDF's own calls refuse to.

Sleep stops the core, not the clocks. Each chip also has modes that stop those: STOP on
STM32, dormant on the RP2350, light sleep on the ESP32s. What matters there is current,
oscillators and regulators, which a twin can't show, so they wait for the boards.

Nothing is released before stage 11. Stage 4 breaks the API; the others only add.

## Risks

- **The twin and the driver can share a mistake,** when one person writes both.
  Models are written from the reference manual and not from the driver, cite its
  sections, and refuse what the manual forbids. Where Renode has its own model,
  it is used.
- **Renode doesn't model time inside a bus transfer exactly.** Timing limits are
  checked by arithmetic in unit tests, not by emulation.
- **CI time.** Six boards times about ten apps. All apps of a board run in one
  job, from one build.
