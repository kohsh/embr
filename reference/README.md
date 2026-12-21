# Reference Boards

**Test support** (C11). Embr's six first-class reference targets, used by
Embr's tests and CI and as examples to copy when porting a board. Products
never link them. All six targets run the same bootloader and test apps in
Renode, and the host test suite models multiple flash geometries (STM32F4
sectors, STM32G4 64-bit ECC pages, and QSPI 4 KB sectors).

Each board's support package has the same parts: `board.h` / `board.c`, its
flash map for Embr Boot (pure data, so the host simulator in
[Embr Boot Tests](../src/boot/tests/README.md) models exactly the map the
firmware uses), `usb_identity.h`, its bootloader's USB identity, and, in
firmware builds, `bsp.c`, the board's `embrBootBsp_t`:

| Board (`EMBR_REF_BOARD`) | MCU / ISA | Package | Presets | Targets |
| :-- | :-- | :-- | :-- | :-- |
| WeAct Black Pill (`stm32f411ce_blackpill`) | STM32F411CEU6 (Cortex-M4F) | [`blackpill_bsp/`](blackpill_bsp/) | `firmware-{debug,release}` | `embr::reference_blackpill_board`, `embr::reference_blackpill_bsp` (25 MHz crystal, KEY on PA0, USB-C) |
| WeAct STM32G474CE (`stm32g474ce_weact`) | STM32G474CEU6 (Cortex-M4F) | [`weact_g474_bsp/`](weact_g474_bsp/) | `firmware-g474-{debug,release}` | `embr::reference_weact_g474_board`, `embr::reference_weact_g474_bsp` (8 MHz crystal, KEY on PC13, USB-C) |
| Raspberry Pi Pico 2, ARM (`rp2350_pico2_arm`) | RP2350 (Cortex-M33) | [`pico2_bsp/`](pico2_bsp/) | `firmware-pico2-arm-{debug,release}` | `embr::reference_pico2_board`, `embr::reference_pico2_bsp` (shared package for both RP2350 ISAs) |
| Raspberry Pi Pico 2, RISC-V (`rp2350_pico2_riscv`) | RP2350 (Hazard3 RISC-V) | [`pico2_bsp/`](pico2_bsp/) | `firmware-pico2-riscv-{debug,release}` | `embr::reference_pico2_board`, `embr::reference_pico2_bsp` (shared package for both RP2350 ISAs) |
| Waveshare ESP32-P4-Pico (`esp32p4_pico`) | ESP32-P4 (dual-core RISC-V) | [`esp_bsp/`](esp_bsp/) | `firmware-esp32p4-{debug,release}` | `embr::reference_esp32p4_board`, `embr::reference_esp32p4_bsp` (shared ESP sources + `esp32p4_pico/board_data.h`) |
| Adafruit ESP32-S3 Feather (`esp32s3_feather`) | ESP32-S3 (dual-core Xtensa LX7) | [`esp_bsp/`](esp_bsp/) | `firmware-esp32s3-{debug,release}` | `embr::reference_esp32s3_board`, `embr::reference_esp32s3_bsp` (shared ESP sources + `esp32s3_feather/board_data.h`) |

What they all share is in [`common/`](common/) (`embr::reference_common`):
the flash-map checks every `board.c` runs at compile time and the sector
table helper, the USB identity's common strings, and the test signing key.
`reference/CMakeLists.txt` picks the board `reference/boot` builds for and
reads its board ID, app slot and RAM (or, on ESP-IDF, its flash size and
bootloader offset) from the board's header; `python/embr/reference_boards.py`
maps each board to its presets for the workbench, the Renode suite and CI.

- [`boot/bootloader/`](boot/bootloader/): `embr_reference_bootloader`, Embr
  Boot on the board trusting the test signing key; the example to copy
  when writing a product's bootloader
- [`boot/test_app/`](boot/test_app/): `embr_test_app_<kind>`, the five test
  apps (good, nusb, hang, crsh, late) the Renode suite installs

The [Renode](../renode/README.md) machine for each board runs the reference
bootloader through Embr Boot's end-to-end suite:
`python3 embr.py --run renode-boot --board <board>`.
