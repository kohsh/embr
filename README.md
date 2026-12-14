# Embr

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
| [`embr::codec`](src/codec/README.md) | 0.1.0 | COBS, CRC-16 and the frame layer for serial links |
| [`embr::lite_stm32f4`](src/lite/stm32f4/README.md) (firmware) | 0.1.0 | A small register-level STM32F4 HAL for bootloaders |
| [Embr Boot](src/boot/README.md) (`EMBR_WITH_BOOT`) | 0.1.0 | A signed single-slot USB bootloader, its host updater and tool, and its STM32F4 port |

Still in [vmx-deck](https://github.com/kohsh/vmx-deck), and coming here
([the plan](https://github.com/kohsh/vmx-deck/blob/main/docs/future_work/embr_framework_plan.md)):
the OS interface and its FreeRTOS backend, the HAL interface and its STM32F4
backend, the drivers, the bare board, the board's Renode front panel, the panel
simulator and the Python workbench.

## Use it

```cmake
include(FetchContent)
FetchContent_Declare(
  embr
  GIT_REPOSITORY https://github.com/kohsh/embr.git
  GIT_TAG        v0.1.0
)
set(EMBR_WITH_BOOT ON)            # only if you want the bootloader
FetchContent_MakeAvailable(embr)

embr_require(codec 0.1)           # optional: fail early if the tag is too old
target_link_libraries(my_firmware PRIVATE embr::codec)
```

A consumer gets every module's targets but fetches and configures only what
its options turn on: Embr Boot (and Monocypher) only with `EMBR_WITH_BOOT`.

## Work on it

```sh
python3 embr.py --run gate        # format-check, build and test, lint, docs
python3 embr.py --run test        # host-debug build and unit tests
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
