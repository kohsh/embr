# Reference Board

**Test support** (C11). Embr's own boards, used by Embr's tests and CI and the
examples to copy when porting a board. Products never link them. The
STM32F411CE Black Pill is the reference board the host tests model; the
others run the same bootloader and test apps.

Each board's support package has the same parts: `board.h` / `board.c`, its
flash map for Embr Boot (pure data, so the host simulator in
[Embr Boot Tests](../src/boot/tests/README.md) models exactly the map the
firmware uses), `usb_identity.h`, its bootloader's USB identity, and, in
firmware builds, `bsp.c`, the board's `embrBootBsp_t`:

| Directory | Board (`EMBR_REF_BOARD`) | Targets |
| :-- | :-- | :-- |
| [`blackpill_bsp/`](blackpill_bsp/) | `stm32f411ce_blackpill` | `embr::reference_blackpill_board`, `embr::reference_blackpill_bsp` (25 MHz crystal, KEY on PA0, USB-C) |
| [`weact_g474_bsp/`](weact_g474_bsp/) | `stm32g474ce_weact` | `embr::reference_weact_g474_board`, `embr::reference_weact_g474_bsp` (8 MHz crystal, KEY on PC13, USB-C) |
| [`pico2_bsp/`](pico2_bsp/) | `rp2350_pico2_arm`, `rp2350_pico2_riscv` | `embr::reference_pico2_board`, `embr::reference_pico2_bsp` (one package for both ISAs) |
| [`esp_bsp/`](esp_bsp/) | `esp32p4_pico`, `esp32s3_feather` | `embr::reference_esp32p4_board` / `_bsp`, `embr::reference_esp32s3_board` / `_bsp` (one set of sources; each board's directory holds its own data, `board_data.h`, and sdkconfig defaults) |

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
