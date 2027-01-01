# <img src="docs/logo.svg" alt="" height="40" align="top"> Embr

[![Ubuntu CI](https://github.com/kohsh/embr/actions/workflows/ci-ubuntu.yml/badge.svg)](https://github.com/kohsh/embr/actions/workflows/ci-ubuntu.yml)
[![macOS CI](https://github.com/kohsh/embr/actions/workflows/ci-macos.yml/badge.svg)](https://github.com/kohsh/embr/actions/workflows/ci-macos.yml)
[![Windows CI](https://github.com/kohsh/embr/actions/workflows/ci-windows.yml/badge.svg)](https://github.com/kohsh/embr/actions/workflows/ci-windows.yml)
[![Docs](https://github.com/kohsh/embr/actions/workflows/docs.yml/badge.svg)](https://kohsh.github.io/embr/)

*Embedded reuse.* Firmware building blocks for small microcontrollers, and the
host tooling to build, test and update them, free of any one product or
board. A product fetches Embr with CMake, supplies its board's wiring and
memory map, and keeps only its own application code.

Every module is versioned on its own, and states the oldest version of each
module it needs; the configure step checks them
([Versioning](docs/topics/versioning.md)).

## Supported Boards & Platforms

Embr supports six reference targets across four MCU families and four ISAs as
first-class equals, each with HAL/OS backends, Embr Boot support, CMake
presets, and a full Renode digital twin:

| Reference Board | MCU | ISA | HAL / OS | Presets |
| :-- | :-- | :-- | :-- | :-- |
| WeAct Black Pill (`stm32f411ce_blackpill`) | STM32F411CEU6 | Arm Cortex-M4F | `embr::hal_stm32f4` / `embr::os_freertos` | `firmware-debug` / `firmware-release` |
| WeAct STM32G474CE (`stm32g474ce_weact`) | STM32G474CEU6 | Arm Cortex-M4F | `embr::hal_stm32g4` / `embr::os_freertos` | `firmware-g474-*` |
| Raspberry Pi Pico 2, ARM (`rp2350_pico2_arm`) | RP2350 | Arm Cortex-M33 | `embr::hal_rp2350` / `embr::os_freertos` | `firmware-pico2-arm-*` |
| Raspberry Pi Pico 2, RISC-V (`rp2350_pico2_riscv`) | RP2350 | Hazard3 RISC-V (`rv32imac`) | `embr::hal_rp2350` / `embr::os_freertos` | `firmware-pico2-riscv-*` |
| Waveshare ESP32-P4-Pico (`esp32p4_pico`) | ESP32-P4 | RISC-V (2 cores) | `embr::hal_espidf` / `embr::os_espidf` | `firmware-esp32p4-*` |
| Adafruit ESP32-S3 Feather (`esp32s3_feather`) | ESP32-S3 | Xtensa LX7 (2 cores) | `embr::hal_espidf` / `embr::os_espidf` | `firmware-esp32s3-*` |

## Modules

| Module | What it is |
| :-- | :-- |
| [`embr::codec`](src/codec/README.md) | COBS, CRC-16 and the frame layer for serial links |
| [`embr::hal`](src/hal/README.md) and its backends [`hal_stm32f4`](src/hal/stm32f4/README.md), [`hal_stm32g4`](src/hal/stm32g4/README.md), [`hal_rp2350`](src/hal/rp2350/README.md), [`hal_espidf`](src/hal/espidf/README.md), [`hal_host`](src/hal/host/README.md) | One C11 interface to each chip's pins, timers, I2C, SPI, UART, ADC, DAC, CAN, USB, flash, watchdog, random numbers and sleep |
| [`embr::os`](src/os/README.md) with [`os_freertos`](src/os/freertos/README.md), [`os_espidf`](src/os/espidf/README.md), [`os_zephyr`](src/os/zephyr/README.md) and [`os_host`](src/os/host/README.md) | One interface to every kernel, without a heap: tasks, locks, semaphores, events, queues, streams, pools, work and timers. On FreeRTOS, ESP-IDF, Zephyr, and a computer |
| [`embr::os_hal`](src/os_hal/README.md) | HAL objects shared between tasks, and tasks that sleep during a transfer |
| [Drivers](src/drv/README.md) (`embr::drv_*`) | Backlight, encoder, LED, serial over UART and USB CDC, ST7789, BME280, SPI NOR flash |
| Board packages (firmware): [`board_stm32f411ce_blackpill`](src/board/stm32f411ce_blackpill/README.md), [`board_stm32g474ce_weact`](src/board/stm32g474ce_weact/README.md), [`board_rp2350_pico2`](src/board/rp2350_pico2/README.md) | Bare-metal board support: start-up, faults, system calls, clock tree (ESP-IDF targets use ESP-IDF's own start-up) |
| Lite HALs (firmware): [`lite_dwc2`](src/lite/dwc2/README.md), [`lite_stm32f4`](src/lite/stm32f4/README.md), [`lite_stm32g4`](src/lite/stm32g4/README.md) | Small register-level peripherals and shared Synopsys DWC2 USB core for bootloaders |
| [`embr::sim_panel`](src/sim/panel/README.md), [`embr::sim_test_support`](src/sim/test_support/README.md) (host) | The panel simulator's engine, and helpers for unit tests |
| [Embr Link](src/link/README.md) (`embr::link_*`; host, `EMBR_WITH_LINK`) | Byte streams to a device (TCP, serial ports found by their USB identity, the 1200-baud touch), and an encrypted channel and pairing for network clients (the channel also for WebAssembly) |
| [Embr Boot](src/boot/README.md) (`EMBR_WITH_BOOT`) | A signed single-slot USB bootloader, its host updater, release catalog, tool and firmware bench, and ports for STM32F4, STM32G4, RP2350 (ARM & RISC-V) and ESP-IDF (ESP32-P4 & ESP32-S3) |

Each module has a version of its own; the [changelog](CHANGELOG.md) lists them for every
release. [`examples/`](examples/README.md) has a small program for each peripheral.

Beside them: [Renode models](renode/README.md) (multi-MCU digital twins across
STM32F4, STM32G4, RP2350 ARM/RISC-V, ESP32-P4 and ESP32-S3 — flash, USB,
ST7789, quadrature encoders and a front panel bridge; see
[Digital Twins](docs/topics/digital_twins.md) for the 1:1 driver-to-simulator
mapping) and [Python modules](python/README.md)
for the reusable workbench framework (`embr.workbench`), bootloader packaging,
image validation and flashing over SWD / UF2 / `esptool` (`embr.boot`),
end-to-end Renode tests, the emulator, tours, docs, versioning and releases.

## Start with it

[`template/`](template/README.md) is a small program that runs on six boards and on your computer.
Copy the folder, and build:

```sh
cmake --preset computer && cmake --build --preset computer
```

[Your First Program](docs/topics/first_program.md) goes through it in a quarter of an hour.

## Use it in a project that you have

```cmake
include(FetchContent)
FetchContent_Declare(
  embr
  GIT_REPOSITORY https://github.com/kohsh/embr.git
  GIT_TAG        v5.3.0
)
set(EMBR_MODULES codec drv_st7789)  # what you use; Embr adds what those need
FetchContent_MakeAvailable(embr)

embr_require(codec 1.0)             # optional: fail early if the tag is too old
target_link_libraries(my_firmware PRIVATE embr::codec embr::drv_st7789)
```

With `EMBR_MODULES`, Embr fetches, configures and builds those modules and what
they need, and nothing else
([Module selection](docs/topics/versioning.md#module-selection)). Without it you
get every module; Embr Link and Embr Boot, with the libraries they fetch, only
with `EMBR_WITH_LINK` or `EMBR_WITH_BOOT`.

## Work on it

```sh
python3 embr.py --run gate        # format-check, build + test (+ Ninja), lint, docs, versioning
python3 embr.py --run test        # host-debug build and unit tests
python3 embr.py --menu            # interactive TUI workbench
python3 embr.py --check           # check toolchain prerequisites
```

Prerequisites, presets and the recipes are in
[Development](docs/topics/development.md); releasing is in
[Releasing](docs/topics/releasing.md).

## Documentation

[kohsh.github.io/embr](https://kohsh.github.io/embr/): every module's page
and API, and the topics in [`docs/topics/`](docs/topics/).

## Contributing and security

See [CONTRIBUTING.md](CONTRIBUTING.md). Please report vulnerabilities in
private, as [SECURITY.md](SECURITY.md) describes.

## Licence

MIT ([LICENSE](LICENSE)). Fetched dependencies keep their own licences
([THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)). Each release comes with a
software bill of materials (`embr-<version>.spdx.json`, SPDX 2.3) and signed
build provenance: `gh attestation verify embr-<version>.tar.gz -R kohsh/embr`.
