# Third-Party Notices

Embr fetches these at configure time (FetchContent) or uses an external
install. None is copied into this repository except the documentation theme,
`doxygen-awesome-css`. Each keeps its own licence.

| Project | Used by | Licence |
| :-- | :-- | :-- |
| [Monocypher](https://github.com/LoupVaillant/Monocypher) | Embr Boot: image signatures (Ed25519, SHA-512) | BSD 2-Clause or CC0 |
| [Standalone Asio](https://github.com/chriskohlhoff/asio) | Embr Boot Update: TCP transport (host) | Boost Software License 1.0 |
| [CLI11](https://github.com/CLIUtils/CLI11) | Embr Boot Tool (host) | BSD 3-Clause |
| [GoogleTest](https://github.com/google/googletest) | Unit tests (host) | BSD 3-Clause |
| [FreeRTOS Kernel](https://github.com/FreeRTOS/FreeRTOS-Kernel) | `embr::os_freertos` (STM32F4, STM32G4, RP2350 firmware) | MIT |
| [stm32-cmake](https://github.com/ObKo/stm32-cmake), [STM32CubeF4](https://github.com/STMicroelectronics/STM32CubeF4), [STM32CubeG4](https://github.com/STMicroelectronics/STM32CubeG4) | STM32F4 & STM32G4 HAL / board modules | MIT, BSD 3-Clause, Apache 2.0 |
| [Raspberry Pi Pico SDK](https://github.com/raspberrypi/pico-sdk) | RP2350 HAL / board / bootloader modules | BSD 3-Clause |
| [ESP-IDF](https://github.com/espressif/esp-idf) | ESP32-P4 & ESP32-S3 HAL / OS / bootloader modules (external install) | Apache 2.0 |
| [doxygen-awesome-css](https://github.com/jothepro/doxygen-awesome-css) | The documentation site's theme (`docs/theme/`, copied) | MIT (`docs/theme/LICENSE`) |

## For products that ship firmware built with Embr

Firmware also links the C and runtime libraries of its toolchain, which Embr
doesn't distribute: `newlib` (a collection of BSD-style and similar notices)
and `libgcc` (GPL-3.0 with the GCC Runtime Library Exception 3.1). Include the
toolchain's licence texts, and those of the projects above that the firmware
uses, with the binaries you publish.
