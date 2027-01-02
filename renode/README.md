# Renode

**Test support.** Embr's [Renode](https://renode.io) machines and the
peripheral models they need beyond Renode's own, covering all six supported
boards (STM32F4, STM32G4, RP2350 ARM & RISC-V, ESP32-P4, ESP32-S3) for
firmware that writes flash, survives resets or talks USB.

## Supported Boards

| Board | MCU / ISA | Bare Board `.repl` | Runner / USB Scripts |
| :-- | :-- | :-- | :-- |
| WeAct Black Pill (`stm32f411ce_blackpill`) | STM32F411CE (Cortex-M4F) | `boards/stm32f411ce_blackpill.repl` | `embr_stm32f411.resc`, `embr_stm32f411_usb.resc` |
| WeAct STM32G474CE (`stm32g474ce_weact`) | STM32G474CE (Cortex-M4F) | `boards/stm32g474ce_weact.repl` | `embr_stm32g474.resc`, `embr_stm32g474_usb.resc` |
| Raspberry Pi Pico 2, ARM (`rp2350_pico2_arm`) | RP2350 (Cortex-M33) | `boards/rp2350_pico2_arm.repl` | `embr_rp2350_arm.resc`, `embr_rp2350_arm_cores.resc`, `embr_rp2350_arm_usb.resc` |
| Raspberry Pi Pico 2, RISC-V (`rp2350_pico2_riscv`) | RP2350 (Hazard3 RISC-V) | `boards/rp2350_pico2_riscv.repl` | `embr_rp2350_riscv.resc`, `embr_rp2350_riscv_cores.resc`, `embr_rp2350_riscv_usb.resc` |
| Waveshare ESP32-P4-Pico (`esp32p4_pico`) | ESP32-P4 (dual-core RISC-V) | `boards/esp32p4_pico.repl` | `embr_esp32p4.resc`, `embr_esp32p4_usb.resc` |
| Adafruit ESP32-S3 Feather (`esp32s3_feather`) | ESP32-S3 (dual-core Xtensa LX7) | `boards/esp32s3_feather.repl` | `embr_esp32s3.resc`, `embr_esp32s3_usb.resc` |

## Platforms and Models

| File | Firmware Driver | Host Simulator | What it is |
| :-- | :-- | :-- | :-- |
| `boards/stm32f411ce_blackpill.repl` | `embr::board_stm32f411ce_blackpill` | — | the bare Black Pill: sizes, 96 MHz clocks, the KEY button on PA0 |
| `boards/stm32g474ce_weact.repl` | `embr::board_stm32g474ce_weact` | — | the bare WeAct STM32G474CEU6: sizes, 170 MHz clocks, DMAMUX, dual-bank flash, KEY button on PC13 |
| `boards/rp2350_pico2_common.repl` | `embr::board_rp2350_pico2` | — | shared RP2350 SoC layout: 520 KB SRAM, 4 MB XIP flash, QMI/BootROM, `spi0`, `uart0`, `pwm`, `pio0`, `watchdog`, `powman`, button on GP22 |
| `boards/rp2350_pico2_arm.repl` | `embr::board_rp2350_pico2` | — | Pico 2 ARM: dual Cortex-M33 @ 150 MHz on top of `rp2350_pico2_common.repl` |
| `boards/rp2350_pico2_riscv.repl` | `embr::board_rp2350_pico2` | — | Pico 2 RISC-V: Hazard3 `rv32imac` @ 150 MHz on top of `rp2350_pico2_common.repl` |
| `boards/esp32p4_pico.repl` | `embr::hal_espidf` / `embr::boot_port_espidf` | — | ESP32-P4 rev v3.x: two HP RISC-V cores with per-hart CLICs, mask ROM, L2MEM/TCM/LP SRAM, flash XIP window + MMU, SPI0/SPI1 + NOR flash, SHA, TIMG, SYSTIMER, interrupt matrix, UART0 (`EmbrEspUart`), GPIO/IO_MUX, LEDC, PCNT, GPSPI2 + AXI GDMA; storage blocks elsewhere |
| `boards/esp32p4_pico_panel.repl` | — | — | example front panel on the ESP32-P4-Pico: ST7789 on SPI2, two rotary encoders on PCNT, status LED, EmbrPanelBridge on port 9100 |
| `boards/esp32p4_regs.resc` | — | — | GENERATED (`python3 -m embr.renode.esp_regs generate`): status-bit behaviour of the ESP32-P4 storage blocks from ESP-IDF register headers |
| `boards/esp32p4_presets.resc` | — | — | ESP32-P4 power-on values: reset cause, boot strapping, eFuse chip revision v3.1 and MAC, RNG |
| `boards/esp32s3_feather.repl` | `embr::hal_espidf` / `embr::boot_port_espidf` | — | Adafruit ESP32-S3 Feather: two Xtensa LX7 cores (Renode's `esp32s3` core), mask ROM + its data-bus view, SRAM0/1/2 and RTC FAST/SLOW, 4 MB flash with the MMU table (`0x600C5000`) over the IBUS/DBUS cache windows, RTC_CNTL, SYSTEM, analog I2C host, TIMG0/1, SYSTIMER, SHA, interrupt matrix (32 Xtensa lines per core), UART0 (`EmbrEspUart`), GPIO/IO_MUX, LEDC, PCNT, GPSPI2 + GDMA |
| `boards/esp32s3_regs.resc` | — | — | GENERATED (`python3 -m embr.renode.esp_regs generate --chip esp32s3`): status-bit behaviour of the ESP32-S3 storage blocks |
| `boards/esp32s3_presets.resc` | — | — | ESP32-S3 power-on values: SPI boot strapping, eFuse MAC, RTC time valid, BBPLL and ULP calibration done, idle caches, RNG |
| `embr_stm32f411.resc` | `embr::board_stm32f411ce_blackpill` | — | that board with the stricter flash, reset causes kept across resets, option bytes and a unique ID |
| `embr_stm32g474.resc` | `embr::board_stm32g474ce_weact` | — | the G474CE board with dual-bank strict-ECC flash, RM0440 reset causes, option bytes (`BOR_LEV=3`, `WRP1AR`), and UID |
| `embr_rp2350_arm.resc` | `embr::board_rp2350_pico2` | — | Pico 2 ARM Cortex-M33 with QSPI XIP flash, BootROM, and RP2350 SoC peripherals |
| `embr_rp2350_riscv.resc` | `embr::board_rp2350_pico2` | — | Pico 2 Hazard3 RISC-V with QSPI XIP flash, BootROM, and RP2350 SoC peripherals |
| `embr_rp2350_arm_cores.resc`, `embr_rp2350_riscv_cores.resc` | `embr::board_rp2350_pico2` | — | the same with both cores, in serial like the ESP32-P4's, and slower: `boards/rp2350_core1_arm.repl` or `boards/rp2350_core1_riscv.repl` on top. The second core waits until the program starts it, as the boot ROM has it |
| `embr_esp_models.resc` | — | — | the models both ESP32 twins load (each machine adds its chip's own) |
| `embr_esp32p4.resc` | `embr::hal_espidf` / `embr::boot_port_espidf` | — | ESP32-P4 running its real ECO5 mask ROM (`$rom`, `$romelf` from `python3 -m embr.renode.esp_rom`), then the ESP-IDF bootloader and app from `spiflash LoadImage`; runs its two harts in serial (`machine SetSerialExecution true`), since Renode's CLIC is not safe against a write from the other hart's thread |
| `embr_esp32s3.resc` | `embr::hal_espidf` / `embr::boot_port_espidf` | — | ESP32-S3 running its real mask ROM (`$rom`, `$drom`, `$romelf` from `python3 -m embr.renode.esp_rom --chip esp32s3`), then the ESP-IDF bootloader and app from `spiflash LoadImage`; two cores in serial, like the ESP32-P4 |
| `embr_usb_host.resc` | `embr::drv_serial_usb` | `UsbHostLink` / `BenchHost` | the emulated computer every `*_usb.resc` adds (`EmbrUsbHostServer.cs`; `$usbDataPort`, default 19011, and `$usbCmdPort`, default 19012) |
| `embr_stm32f411_usb.resc` | `embr::drv_serial_usb` | `UsbHostLink` / `BenchHost` | ...plus USB OTG_FS and an emulated computer; loads `$elf` |
| `embr_stm32g474_usb.resc` | `embr::drv_serial_usb` / `embr::lite_stm32g4` | `UsbHostLink` / `BenchHost` | ...plus RM0440 USB_FS + 1 KB PMA SRAM and an emulated computer; loads `$elf` |
| `embr_rp2350_arm_usb.resc` | `embr::drv_serial_usb` / `embr::boot_port_rp2350` | `UsbHostLink` / `BenchHost` | Pico 2 ARM plus RP2350 USB controller (`usbctrl_hw` + DPRAM) and emulated computer; loads `$elf` |
| `embr_rp2350_riscv_usb.resc` | `embr::drv_serial_usb` / `embr::boot_port_rp2350` | `UsbHostLink` / `BenchHost` | Pico 2 RISC-V plus RP2350 USB controller (`usbctrl_hw` + DPRAM) and emulated computer; loads `$elf` |
| `embr_esp32p4_usb.resc` | `embr::boot_port_espidf` / `embr::lite_dwc2` | `UsbHostLink` / `BenchHost` | ESP32-P4 plus the DWC2 USB OTG core at `0x50000000` (`EmbrUsbOtgFs.cs`) and emulated computer; loads the merged flash image `$elf` |
| `embr_esp32s3_usb.resc` | `embr::boot_port_espidf` / `embr::lite_dwc2` | `UsbHostLink` / `BenchHost` | ESP32-S3 plus the DWC2 USB OTG core at `0x60080000` and emulated computer; loads the merged flash image `$elf` |
| `models/EmbrStm32F4Flash.cs` | `embr::lite_stm32f4` / Embr Boot | `embr::boot::FirmwareBench` | the F411's sector map, asynchronous erases, key sequences, option bytes and write protection |
| `models/EmbrStm32G4Flash.cs` | `embr::lite_stm32g4` / Embr Boot | `embr::boot::FirmwareBench` | the G474's 256 x 2 KB dual-bank pages (`BKER`+`PNB`), async erases, WRP/OPTR, and strict 64-bit ECC validation |
| `models/EmbrRp2350Flash.cs` | `embr::hal_rp2350` / `embr::boot_port_rp2350` | `embr::boot::FirmwareBench` | 4 MB QSPI XIP flash (`0x10000000`), 4 KB erase / 256 B program with SRAM-caller check, optional mid-program reset hook (`ResetOnProgram` / `ClearResetOnProgram`), BootROM/QMI stubs, and RP2350 SoC peripheral blocks (`SIO`, `TIMER0`, `POWMAN`, `WATCHDOG`, `SPI0`, `UART0`, `DMA`, `PWM`, Hazard3 IRQ) |
| `models/EmbrSt7789.cs` | `embr::drv_st7789` | `RenodeBridgeClient` (`framebuffer`), `PanelLayout` | an ST7789 LCD on SPI: the window and RAMWR into a framebuffer; saves it as a PPM |
| `models/EmbrQuadEncoder.cs` | `embr::drv_encoder` | `KnobController` / `KnobWidget` | a quadrature knob with its push switch; adds its turns to a timer's CNT |
| `models/EmbrStm32Pwr.cs`, `EmbrStm32Rtc.cs` | `embr/hal/power.h`, `retained.h` | — | STM32F411 and STM32G474 Stop mode: what it does to the clocks and timers; Standby; the backup registers; and the RTC, on an LSI that is as wrong as the test wants (`sysbus.slow_clock LsiHz`) |
| `models/EmbrRp2350Xosc.cs` | `embr/hal/power.h` | — | RP2350 crystal oscillator and DORMANT state: stops the cores, the timers and the watchdog until a pin or the always-on timer, and logs an error for what the datasheet forbids, such as a PLL that is still on |
| `models/EmbrRp2350AonTimer.cs` | `embr/hal/power.h` | — | RP2350 always-on timer in POWMAN, on a low-power oscillator that is as wrong as the test wants (`sysbus.powman LposcHz`) |
| `models/EmbrRp2350Sequencer.cs` | `embr/hal/power.h`, `retained.h` | — | POWMAN's power states (P1.7 only), wake-up pins and scratch registers |
| `models/EmbrRp2350PioEncoder.cs` | `embr::hal_rp2350` / `embr::drv_encoder` | `KnobController` / `KnobWidget` | RP2350 PIO0 quadrature encoder twin: exposes `FSTAT`/`RXF0..3` and count mirror registers at `0xF00..0xF0C` |
| `models/EmbrPanelBridge.cs` | `drv_st7789`, `drv_encoder`, `drv_backlight`, `drv_led` | `embr::sim_panel` | streams a panel's framebuffer, LED and backlight to `embr::sim_panel` over TCP and takes knob turns and presses back (`port: -1`: any free port, which its log line names) |
| `models/EmbrPinProbe.cs` | — | — | logs every edge of the pins wired to it with the emulated time; the example runner (`embr.renode.examples`) checks blinking, PWM and latency with it |
| `models/EmbrUsbHostServer.cs` | `embr::drv_serial_usb` | `UsbHostLink` / `BenchHost` | shared USB host TCP command/data server, full-speed bulk transfers (up to 19 packets of 64 bytes a frame), CDC-ACM enumeration and descriptor validation, latest-writer-wins data port ownership, and reset/power-cycle control |
| `models/EmbrUsbOtgFs.cs` | `embr::drv_serial_usb` | `UsbHostLink` / `BenchHost` | Synopsys DWC2 OTG_FS device controller layered on `EmbrUsbHostServer.cs` |
| `models/EmbrStm32UsbFs.cs` | `embr::drv_serial_usb` / `embr::lite_stm32g4` | `UsbHostLink` / `BenchHost` | STM32G4 RM0440 §48 USB_FS + 1 KB PMA SRAM device controller layered on `EmbrUsbHostServer.cs` |
| `models/EmbrRp2350Usb.cs` | `embr::drv_serial_usb` / `embr::boot_port_rp2350` | `UsbHostLink` / `BenchHost` | RP2350 `usbctrl_hw` (`0x50110000`) + 4 KB `usbctrl_dpram` (`0x50100000`) device controller layered on `EmbrUsbHostServer.cs` |
| `models/EmbrEspRegs.cs` | ESP32 twins | — | storage register block with forced, mirrored, self-clearing, preset, and random registers |
| `models/EmbrEspSpiFlash.cs` | ESP32 twins' flash | — | SPI0/SPI1 memory controller, NOR flash (WREN, 256 B pages, aligned erase, persists across reset; native and user-mode commands, the ROM's commandless fast read included), optional mid-program reset hook (`ResetOnProgram` / `ClearResetOnProgram`), flash MMU feeding the XIP window (P4 layout, or the ESP32-S3's with `EmbrEspMmuTable` at `0x600C5000`); logs `Erased sector N` per 4 KB sector |
| `models/EmbrEspP4Core.cs` | ESP32-P4 | — | HP core vendor CSRs (cycle counter `0x7E2`, MHCR/MHINT, PMA) |
| `models/EmbrEspSha.cs` | ESP32 twins | — | SHA-1/224/256 accelerator (typical mode), used by the ROM to verify the bootloader |
| `models/EmbrEspP4HpClkrst.cs` | ESP32-P4 | — | HP_SYS_CLKRST: releases HP core 1 into the ROM |
| `models/EmbrEspSleep.cs` | `embr/hal/power.h` | — | ESP32 light sleep: the RTC timer at any rate the slow clock may have (`SlowHz` of `lpaon` or `rtccntl`, and of the timer groups, which measure it), the wake-up by it or a pin, refusals, and what stands still: the cores, the systimer, the timer groups, the watchdogs |
| `models/EmbrEspRtc.cs` | ESP32 twins | — | what the two chips' always-on domains share: the four-stage watchdog engine (`EmbrEspWdt`, also the timer groups'), ESP-IDF reset reasons, and `EmbrEspRtcDomain` (reset cause, chip vs. system reset, core stall, RTC watchdog and its interrupt) |
| `models/EmbrEspP4Lp.cs` | ESP32-P4 | — | the LP domain on `EmbrEspRtcDomain`: `LP_CLKRST_RESET_CAUSE`, HP core software reset, PMU core stall with `HP_SYSTEM_CPU_CORESTALLED_ST`, LP_WDT |
| `models/EmbrEspTimg.cs` | ESP32 twins | — | timer group RTC slow-clock calibration |
| `models/EmbrEspIrq.cs` | ESP32 twins | — | interrupt matrix (sources to CLIC ids per core on the P4, to Xtensa interrupt numbers on the S3), SYSTIMER (16 MHz, 3 comparators), HP_SYSTEM cross-core interrupts |
| `models/EmbrEspS3.cs` | ESP32-S3 | — | RTC_CNTL on `EmbrEspRtcDomain` (reset causes, software resets, core stall, RWDT, RTC timer), the analog I2C host behind `rom_i2c_*`, SYSTEM (releases core 1, cross-core interrupts, sets each core's PRID, rescans for RER/WER) |
| `models/EmbrXtensaEri.cs` | ESP32-S3 | — | RER/WER, which Renode's Xtensa core does not implement: hooks every encoding in the ROM and the flash's ESP images and emulates it over an ERI register store (no debugger attached) |
| `models/EmbrEspP4Gpio.cs` | ESP32 twins (P4, S3) | — | GPIO + GPIO matrix + IO_MUX: pads (`gpio SetPin/ReleasePin/GetPin/GetOutput`), peripheral signal routing, pad interrupts |
| `models/EmbrEspLedc.cs` | ESP32 twins (P4, S3) | — | LEDC: timers, PARA_UP/DUTY_START, gamma fades on virtual time, duty %/Hz (`ledc GetDutyPercent/GetFrequency`, mirror at +0xF00, duty to the nearest percent) |
| `models/EmbrEspPcnt.cs` | ESP32 twins (P4, S3) | — | PCNT: edge/level quadrature decoding from the GPIO matrix, limits, thresholds, zero events and interrupt (`pcnt GetCount/InjectSteps`) |
| `models/EmbrUartLine.cs` | UARTs of the RP2350, the ESP32s and STM32 (USART2) | — | what a UART does on its wires: bytes take their time at the program's baud rate, FIFOs of a real depth, bytes that don't fit are lost, and the line pauses |
| `models/EmbrUartSocket.cs` | `embr::drv_serial_uart` | `embr::link::TcpClientTransport` | a UART's wires on a TCP socket at 127.0.0.1, raw bytes both ways, on any free port (`port: -1`, which its log line names), as `CreateServerSocketTerminal` but with a free port: two twins can run side by side. Its check: `python/embr/renode/uart_socket.py`, with `EmbrUartEcho.cs` at the other end |
| `models/EmbrEspUart.cs` | ESP32 twins (P4, S3) | — | UART0 and UART1: the FIFOs' thresholds, overrun and timeout interrupts, the baud rate from the clock tree |
| `models/EmbrStm32Uart.cs` | STM32 twins | — | USART2 with DMA both ways, IDLE and ORE as the manuals have them |
| `models/EmbrEspAdc.cs`, `EmbrRp2350Adc.cs`, `EmbrStm32F4Adc.cs`, `EmbrStm32G4Adc.cs` | `embr/hal/adc.h` | — | the ADCs: scans, their timing, overrun; voltages by `SetChannelMillivolts` and `StartRamp` |
| `models/EmbrEspGdma.cs` | ESP32 twins (P4, S3) | — | GDMA / AXI GDMA: descriptor-list TX/RX channels for SPI2, per-channel interrupts |
| `models/EmbrEspGpspi.cs` | ESP32 twins (P4, S3) | — | GPSPI2 master (CPU buffer and DMA) into an ISPIPeripheral, TRANS_DONE interrupt |

See [Digital Twins](../docs/topics/digital_twins.md) for the full 1:1 driver,
Renode twin and host UI simulator drop-in guide.

A product composes its panel models in its own `.repl` on top of any bare
board `.repl` from the table above, for example:

```
using "renode/boards/<board>.repl"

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

Embr Boot's end-to-end suite (`python/embr/renode/boot_e2e.py`) runs each
[reference board's bootloader](../reference/README.md) here through nine
scenarios, from a fresh board to recovery from a crash loop:
`python3 embr.py --run renode-boot --board <board>` (or `--board all`).
