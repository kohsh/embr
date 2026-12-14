# Renode

**Test support.** Embr's [Renode](https://renode.io) machine for the
STM32F411CE and the peripheral models it needs beyond Renode's own, for
firmware that writes flash, survives resets or talks USB.

| File | What it is |
| :-- | :-- |
| `boards/stm32f411ce_blackpill.repl` | the bare Black Pill: sizes, 96 MHz clocks, the KEY button on PA0 |
| `embr_stm32f411.resc` | that board with the stricter flash, reset causes kept across resets, option bytes and a unique ID |
| `embr_stm32f411_usb.resc` | ...plus USB OTG_FS and an emulated computer; loads `$elf` |
| `models/EmbrStm32F4Flash.cs` | the F411's sector map, asynchronous erases, key sequences, option bytes and write protection |
| `models/EmbrUsbOtgFs.cs` | OTG_FS device controller and the USB host: enumeration, the serial port and its 1200-baud touch, suspend, reset and power cycles, over two TCP ports |

File names in the scripts are relative to Embr's root: run Renode there, or
add the root to Renode's search path first (`path add @<embr>`).

Embr Boot's end-to-end suite (`python/embr/renode/boot_e2e.py`) runs the
[reference bootloader](../reference/README.md) here through nine scenarios,
from a fresh board to recovery from a crash loop:
`python3 embr.py --run renode-boot`.
