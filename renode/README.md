# Renode

**Test support.** Embr's [Renode](https://renode.io) machine for the
STM32F411CE and the peripheral models it needs beyond Renode's own, for
firmware that writes flash, survives resets or talks USB.

| File | Firmware Driver | Host Simulator | What it is |
| :-- | :-- | :-- | :-- |
| `boards/stm32f411ce_blackpill.repl` | `embr::board_stm32f411ce_blackpill` | — | the bare Black Pill: sizes, 96 MHz clocks, the KEY button on PA0 |
| `boards/stm32g474ce_weact.repl` | `embr::board_stm32g474ce_weact` | — | the bare WeAct STM32G474CEU6: sizes, 170 MHz clocks, DMAMUX, dual-bank flash, KEY button on PC13 |
| `embr_stm32f411.resc` | `embr::board_stm32f411ce_blackpill` | — | that board with the stricter flash, reset causes kept across resets, option bytes and a unique ID |
| `embr_stm32g474.resc` | `embr::board_stm32g474ce_weact` | — | the G474CE board with dual-bank strict-ECC flash, RM0440 reset causes, option bytes (`BOR_LEV=3`, `WRP1AR`), and UID |
| `embr_stm32f411_usb.resc` | `embr::drv_serial_usb` | `UsbHostLink` / `BenchHost` | ...plus USB OTG_FS and an emulated computer; loads `$elf` |
| `embr_stm32g474_usb.resc` | `embr::drv_serial_usb` / `embr::lite_stm32g4` | `UsbHostLink` / `BenchHost` | ...plus RM0440 USB_FS + 1 KB PMA SRAM and an emulated computer; loads `$elf` |
| `models/EmbrStm32F4Flash.cs` | `embr::lite_stm32f4` / Embr Boot | `embr::boot::FirmwareBench` | the F411's sector map, asynchronous erases, key sequences, option bytes and write protection |
| `models/EmbrStm32G4Flash.cs` | `embr::lite_stm32g4` / Embr Boot | `embr::boot::FirmwareBench` | the G474's 256 x 2 KB dual-bank pages (`BKER`+`PNB`), async erases, WRP/OPTR, and strict 64-bit ECC validation |
| `models/EmbrSt7789.cs` | `embr::drv_st7789` | `RenodeBridgeClient` (`framebuffer`), `PanelLayout` | an ST7789 LCD on SPI: the window and RAMWR into a framebuffer; saves it as a PPM |
| `models/EmbrQuadEncoder.cs` | `embr::drv_encoder` | `KnobController` / `KnobWidget` | a quadrature knob with its push switch; adds its turns to a timer's CNT |
| `models/EmbrPanelBridge.cs` | `drv_st7789`, `drv_encoder`, `drv_backlight`, `drv_led` | `embr::sim_panel` | streams a panel's framebuffer, LED and backlight to `embr::sim_panel` over TCP and takes knob turns and presses back |
| `models/EmbrUsbHostServer.cs` | `embr::drv_serial_usb` | `UsbHostLink` / `BenchHost` | shared USB host TCP command/data server, CDC-ACM enumeration and descriptor validation, latest-writer-wins data port ownership, and reset/power-cycle control |
| `models/EmbrUsbOtgFs.cs` | `embr::drv_serial_usb` | `UsbHostLink` / `BenchHost` | Synopsys DWC2 OTG_FS device controller layered on `EmbrUsbHostServer.cs` |
| `models/EmbrStm32UsbFs.cs` | `embr::drv_serial_usb` / `embr::lite_stm32g4` | `UsbHostLink` / `BenchHost` | STM32G4 RM0440 §48 USB_FS + 1 KB PMA SRAM device controller layered on `EmbrUsbHostServer.cs` |

See [Digital Twins](../docs/topics/digital_twins.md) for the full 1:1 driver,
Renode twin and host UI simulator drop-in guide.

A product composes the panel models in its own `.repl` on top of the bare
board, for example:

```
using "renode/boards/stm32f411ce_blackpill.repl"

panel: Miscellaneous.EmbrSt7789 @ spi1
    width: 320
    height: 240

knob: Miscellaneous.EmbrQuadEncoder @ none
    counterAddress: 0x40000824  // TIM4->CNT
    2 -> gpioPortB@8            // its switch

bridge: Miscellaneous.EmbrPanelBridge @ none
    display: panel
    encoder1: knob
    backlightAddress: 0x40000038  // TIM2->CCR2, 0..100

gpioPortA:
    2 -> panel@0  // CS
    3 -> panel@1  // DC
    4 -> panel@2  // RST
```

File names in the scripts are relative to Embr's root: run Renode there, or
add the root to Renode's search path first (`path add @<embr>`).

Embr Boot's end-to-end suite (`python/embr/renode/boot_e2e.py`) runs the
[reference bootloader](../reference/README.md) here through nine scenarios,
from a fresh board to recovery from a crash loop:
`python3 embr.py --run renode-boot`.
