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
| [Embr Boot Update](update/README.md) (host) | Packages, protocol client, `Updater`, `DeviceUpdater`, `ReleaseCatalog`, `LinkByteTransport`, and `StreamTransport` |
| [Embr Boot Firmware Bench](bench/README.md) (host) | Updates an emulated board from a desktop simulator, with faults injected (`FirmwareBench`, `BenchHost`, `BenchSidebar`) |
| [Embr Boot Tool](tool/README.md) (host) | The command-line host: pack, info, update, touch |
| [Embr Boot Port: STM32F4](port/stm32f4/README.md) (firmware) | The lite HAL, configured by a board's BSP |
| [Embr Boot Port: STM32F4 Display](port/stm32f4_display/README.md) (firmware) | Optional minimal ST7789 status display for the STM32F4 bootloader |

Its tests are in [Embr Boot Tests](tests/README.md); the design it was built
from, with the decision and test IDs the code refers to, is
[`docs/design/embr_boot_design.md`](../../docs/design/embr_boot_design.md).

## Building an app for the slot

An app the bootloader starts is linked 0x200 into the app slot, behind the
image header, with the mailbox in the top 64 bytes of RAM. In a firmware
build, `cmake/EmbrBootApp.cmake` does both halves:

```cmake
embr_boot_app_link(my_app
  SLOT_ADDRESS 0x08010000 SLOT_SIZE 0x70000
  RAM_ADDRESS 0x20000000 RAM_SIZE 0x20000)
embr_boot_app_package(my_app BOARD_ID 0x0F411E01 VERSION 1.2.0
  KEY ${CMAKE_SOURCE_DIR}/keys/dev.seed KEY_ID 0)
```

`embr_boot_app_link()` generates the app's linker script and marks the
target, so a bare board such as `embr::board_stm32f411ce_blackpill` leaves
out its default script. `embr_boot_app_package()` makes `my_app.embr` with
[Embr Boot Tool](tool/README.md); as that is a host program, the firmware
build takes it from `EMBR_BOOT_TOOL` (a host build's `embr_boot_tool`) and
skips the package without one. The reference test apps
(`reference/boot/test_app`) are linked this way.

Embr Boot is optional and stays so: no module outside `src/boot/` may
require a `boot_*` module, and the configure step enforces it.
