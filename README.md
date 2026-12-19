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

## Modules

| Module | Version | What it is |
| :-- | :-- | :-- |
| [`embr::codec`](src/codec/README.md) | 1.0.0 | COBS, CRC-16 and the frame layer for serial links |
| [`embr::os`](src/os/README.md), [`embr::os_freertos`](src/os/freertos/README.md) | 1.0.0 | The OS interface and its FreeRTOS backend |
| [`embr::hal`](src/hal/README.md), [`embr::hal_stm32f4`](src/hal/stm32f4/README.md) (`1.1.0`), [`embr::hal_host`](src/hal/host/README.md) | 1.0.0–1.1.0 | The HAL interface and its STM32F4 and host backends |
| [Drivers](src/drv/README.md) (`embr::drv_*`; `drv_serial_usb` `1.1.0`) | 1.0.0–1.1.0 | Backlight, encoder, LED, serial over UART and USB CDC, ST7789 |
| [`embr::board_stm32f411ce_blackpill`](src/board/stm32f411ce_blackpill/README.md) (firmware) | 1.2.0 | The bare Black Pill: start-up, faults, system calls, clock tree |
| [`embr::lite_stm32f4`](src/lite/stm32f4/README.md) (firmware) | 1.0.1 | A small register-level STM32F4 HAL for bootloaders |
| [`embr::sim_panel`](src/sim/panel/README.md) (`1.1.0`), [`embr::sim_test_support`](src/sim/test_support/README.md) (host) | 1.0.0–1.1.0 | The panel simulator's engine, and helpers for unit tests |
| [Embr Link](src/link/README.md) (`embr::link_transport`, `link_serial`, `link_channel`, `link_pairing`, `link_secure`; host, `EMBR_WITH_LINK`) | 1.0.0 | Byte streams to a device (TCP, serial ports found by their USB identity, the 1200-baud touch), and an encrypted channel and pairing for network clients (the channel also for WebAssembly) |
| [Embr Boot](src/boot/README.md) (`EMBR_WITH_BOOT`; `boot_update` `1.3.0`, `boot_bench` `1.1.0`) | 1.0.0–1.3.0 | A signed single-slot USB bootloader, its host updater, release catalog, tool and firmware bench, and its STM32F4 ports |

Beside them: [Renode models](renode/README.md) (flash, USB, the ST7789,
quadrature knobs and a front panel bridge — see
[Digital Twins](docs/topics/digital_twins.md) for the 1:1 driver-to-simulator
mapping) and [Python modules](python/README.md)
for the reusable workbench framework (`embr.workbench`), bootloader packaging
and SWD install (`embr.boot`), end-to-end Renode tests, the emulator, tours,
docs, versioning and releases.

## Use it

```cmake
include(FetchContent)
FetchContent_Declare(
  embr
  GIT_REPOSITORY https://github.com/kohsh/embr.git
  GIT_TAG        v1.9.0
)
set(EMBR_WITH_LINK ON)            # only if you want the host byte streams
set(EMBR_WITH_BOOT ON)            # only if you want the bootloader
FetchContent_MakeAvailable(embr)

embr_require(codec 1.0)           # optional: fail early if the tag is too old
target_link_libraries(my_firmware PRIVATE embr::codec)
```

A consumer gets every module's targets but fetches and configures only what
its options turn on: Embr Link (and Asio) only with `EMBR_WITH_LINK` or
`EMBR_WITH_BOOT`, Embr Boot (and Monocypher) only with `EMBR_WITH_BOOT`.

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

## Licence

MIT ([LICENSE](LICENSE)). Fetched dependencies keep their own licences
([THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)).
