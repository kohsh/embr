# Changelog

What changed in each release of Embr, with every module's version. Newest
first; the source archives are on
[GitHub Releases](https://github.com/kohsh/embr/releases).

## 0.1.0 - Unreleased

The first release from this repository: Embr Boot and the codec, moved
from [vmx-deck](https://github.com/kohsh/vmx-deck) with their history.

| Module | Version |
| :-- | :-- |
| `codec` | 0.1.0 |
| `os` | 0.1.0 |
| `os_freertos` | 0.1.0 |
| `hal` | 0.1.0 |
| `hal_host` | 0.1.0 |
| `hal_stm32f4` | 0.1.0 |
| `drv_backlight`, `drv_encoder`, `drv_led`, `drv_serial_uart`, `drv_serial_usb`, `drv_st7789` | 0.1.0 |
| `board_stm32f411ce_blackpill` | 0.1.0 |
| `lite_stm32f4` | 0.1.0 |
| `sim_panel` | 0.1.0 |
| `sim_test_support` | 0.1.0 |
| `boot_image` | 0.1.0 |
| `boot_protocol` | 0.1.0 |
| `boot_contract` | 0.1.0 |
| `boot_core` | 0.1.0 |
| `boot_update` | 0.1.0 |
| `boot_bench` | 0.1.0 |
| `boot_port_stm32f4` | 0.1.0 |
| `boot_port_stm32f4_display` | 0.1.0 |

### Added

- **codec:** COBS, CRC-16/CCITT-FALSE and the frame layer (COBS of a packet and its CRC, with a delimiter)
- **boot:** Embr Boot, a signed single-slot USB bootloader: the image
  format, the wire protocol, the app contract, the boot decision and update
  session, the host updater and tool, and its STM32F4 port configured by a
  board's BSP, with an opt-in status screen
- **os, hal, drv, board:** the OS interface and its FreeRTOS backend, the
  HAL interface and its STM32F4 and host backends, six drivers and the bare
  Black Pill, moved from vmx-deck under Embr's names
- **lite_stm32f4:** a small register-level STM32F4 HAL (chip, clocks, flash,
  button, USB CDC, ST7789), split out of Embr Boot's port
- **reference:** the reference board's BSP, a reference bootloader and the
  five test apps, with Renode models (STM32F4 flash, USB OTG_FS) and Embr
  Boot's end-to-end suite (`embr.py --run renode-boot`)
- **renode:** models of an ST7789 panel, quadrature knobs with switches
  and a front panel bridge that streams the panel to a desktop simulator
- **sim:** the panel simulator's engine (`sim_panel`: the bridge client,
  its wire format and the emulated computer's command port) and test
  helpers (`sim_test_support`); **boot:** the firmware bench
  (`boot_bench`), updating an emulated board with faults injected
- **python:** end-to-end helpers, the emulator launcher, tours, board
  specs from C headers, Embr Boot's test packages, the build graph
  engine, and the workbench (terminal UI, toolchain finders and
  installers, and the recipe book `embr.py` now runs on)
- Module versions with configure-time requirement checks and generated
  version headers
