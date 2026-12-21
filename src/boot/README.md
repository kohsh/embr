# Embr Boot

**Component set** (C11 firmware, C++20 host; `EMBR_WITH_BOOT`). A signed,
single-slot USB bootloader and the host tools that update a device through
it. A product supplies its board's flash map and BSP, its USB identity and
its signing keys; nothing here names a product or a board.

| Module | What it is |
| :-- | :-- |
| [Embr Boot Image](image/README.md) | The image header, CRC, body hash and Ed25519 signature |
| [Embr Boot Protocol](protocol/README.md) | The frozen wire protocol |
| [Embr Boot Contract](contract/README.md) | The slot words, mailbox and info block the bootloader and apps share |
| [Embr Boot Core](core/README.md) | The boot decision and the update session, with no platform |
| [Embr Boot App](app/README.md) | The app's side of the contract: watchdog, confirmation, crashes, the touch |
| [Embr Boot App Port: STM32F4](app/stm32f4/README.md) (firmware) | The app side's platform on STM32F4 |
| [Embr Boot App Port: STM32G4](app/stm32g4/README.md) (firmware) | The app side's platform on STM32G4 |
| [Embr Boot App Port: RP2350](app/rp2350/README.md) (firmware) | The app side's platform on RP2350 (ARM & RISC-V) |
| [Embr Boot App Port: ESP-IDF](app/espidf/README.md) (firmware) | The app side's platform on ESP32-P4 & ESP32-S3 (ESP-IDF) |
| [Embr Boot Update](update/README.md) (host) | Packages, protocol client, `Updater`, `DeviceUpdater`, `ReleaseCatalog`, `LinkByteTransport`, and `StreamTransport` |
| [Embr Boot Firmware Bench](bench/README.md) (host) | Updates an emulated board from a desktop simulator, with faults injected (`FirmwareBench`, `BenchHost`, `BenchSidebar`) |
| [Embr Boot Tool](tool/README.md) (host) | The command-line host: pack, info, update, touch |
| [Embr Boot Port: STM32F4](port/stm32f4/README.md) (firmware) | STM32F4 bootloader HAL, configured by a board's BSP |
| [Embr Boot Port: STM32F4 Display](port/stm32f4_display/README.md) (firmware) | Optional minimal ST7789 status display for the STM32F4 bootloader |
| [Embr Boot Port: STM32G4](port/stm32g4/README.md) (firmware) | STM32G4 bootloader HAL (64-bit ECC flash + USB FS PMA), configured by a board's BSP |
| [Embr Boot Port: STM32G4 Display](port/stm32g4_display/README.md) (firmware) | Optional minimal ST7789 status display for the STM32G4 bootloader |
| [Embr Boot Port: RP2350](port/rp2350/README.md) (firmware) | RP2350 bootloader HAL (QSPI flash + USB DPRAM, ARM & RISC-V), configured by a board's BSP |
| [Embr Boot Port: RP2350 Display](port/rp2350_display/README.md) (firmware) | Optional minimal ST7789 status display for the RP2350 bootloader |
| [Embr Boot Port: ESP-IDF](port/espidf/README.md) (firmware) | ESP-IDF 2nd-stage bootloader decision + `factory` update-mode app on ESP32-P4 & ESP32-S3 |

Its tests are in [Embr Boot Tests](tests/README.md); the design it was built
from, with the decision and test IDs the code refers to, is
[`docs/design/embr_boot_design.md`](../../docs/design/embr_boot_design.md).

## Building an app for the slot

On XIP bare-metal targets (STM32F4, STM32G4, RP2350 ARM & RISC-V), an app the
bootloader starts is linked `0x200` into the app slot, behind the image
header, with the mailbox in the top 64 bytes of RAM (and, on RP2350, a
dedicated 4 KB QSPI state sector). On ESP-IDF targets (ESP32-P4, ESP32-S3),
the app lives in the `ota_0` partition behind its Embr header and exchanges
the mailbox via retained RTC memory. In a firmware build,
`cmake/EmbrBootApp.cmake` handles linking and packaging:

```cmake
embr_boot_app_link(my_app
  SLOT_ADDRESS ${BOARD_SLOT_ADDRESS} SLOT_SIZE ${BOARD_SLOT_SIZE}
  RAM_ADDRESS ${BOARD_RAM_ADDRESS} RAM_SIZE ${BOARD_RAM_SIZE})
embr_boot_app_package(my_app BOARD_ID ${BOARD_ID} VERSION 1.2.0
  KEY ${CMAKE_SOURCE_DIR}/keys/dev.seed KEY_ID 0)
```

`embr_boot_app_link()` generates the app's linker script (or ESP-IDF image
rules) and marks the target, so bare-metal board packages
(`embr::board_stm32f411ce_blackpill`, `embr::board_stm32g474ce_weact`,
`embr::board_rp2350_pico2`) leave out their default scripts.
`embr_boot_app_package()` makes `my_app.embr` with
[Embr Boot Tool](tool/README.md); as that is a host program, the firmware
build takes it from `EMBR_BOOT_TOOL` (a host build's `embr_boot_tool`) and
skips the package without one. The reference test apps
(`reference/boot/test_app`) are linked this way across all six reference
boards.

Embr Boot is optional and stays so: no module outside `src/boot/` may
require a `boot_*` module, and the configure step enforces it.
