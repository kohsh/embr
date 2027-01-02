# Digital Twins

Every device driver in Embr (`src/drv/`) has a 1:1 digital twin in
[Renode](../../renode/README.md) (`renode/models/` or a built-in Renode
peripheral) and a matching toolkit-free host simulator counterpart in
[`embr::sim_panel`](../../src/sim/panel/README.md),
[`embr::boot_bench`](../../src/boot/bench/README.md), or
[Embr Link](../../src/link/README.md).

If your product links an `embr::drv_*` driver in firmware, you do not have to
invent an emulator model or reimplement its host simulator state machine: wire
the matching Renode model in your board's `.repl`, then drop the matching host
simulator component into your SDL2 (or other GUI / headless) simulator.

## Supported Board Twins

Embr ships complete bare-board Renode platforms and runner scripts for all six
supported targets equally:

| Reference Board | MCU / ISA | Bare Board `.repl` | Runner / USB Scripts |
| :-- | :-- | :-- | :-- |
| WeAct Black Pill (`stm32f411ce_blackpill`) | STM32F411CE (Cortex-M4F) | `renode/boards/stm32f411ce_blackpill.repl` | `embr_stm32f411.resc`, `embr_stm32f411_usb.resc` |
| WeAct STM32G474CE (`stm32g474ce_weact`) | STM32G474CE (Cortex-M4F) | `renode/boards/stm32g474ce_weact.repl` | `embr_stm32g474.resc`, `embr_stm32g474_usb.resc` |
| Raspberry Pi Pico 2, ARM (`rp2350_pico2_arm`) | RP2350 (Cortex-M33) | `renode/boards/rp2350_pico2_arm.repl` | `embr_rp2350_arm.resc`, `embr_rp2350_arm_cores.resc`, `embr_rp2350_arm_usb.resc` |
| Raspberry Pi Pico 2, RISC-V (`rp2350_pico2_riscv`) | RP2350 (Hazard3 RISC-V) | `renode/boards/rp2350_pico2_riscv.repl` | `embr_rp2350_riscv.resc`, `embr_rp2350_riscv_cores.resc`, `embr_rp2350_riscv_usb.resc` |
| Waveshare ESP32-P4-Pico (`esp32p4_pico`) | ESP32-P4 (dual-core RISC-V) | `renode/boards/esp32p4_pico.repl` | `embr_esp32p4.resc`, `embr_esp32p4_usb.resc` |
| Adafruit ESP32-S3 Feather (`esp32s3_feather`) | ESP32-S3 (dual-core Xtensa LX7) | `renode/boards/esp32s3_feather.repl` | `embr_esp32s3.resc`, `embr_esp32s3_usb.resc` |

## 1:1 Driver-to-Twin Matrix

| Firmware Driver | Renode Digital Twin | Host Simulator Drop-In |
| :-- | :-- | :-- |
| `embr::drv_spi_nor` (`src/drv/spi_nor/`) | `renode/models/EmbrSpiNor.cs`: write enable, page wrap, protection, busy times | |
| `embr::drv_st7789` (`src/drv/st7789/`) | `renode/models/EmbrSt7789.cs` wired to `EmbrPanelBridge.cs` (`display:`) | `embr::sim::RenodeBridgeClient` (`PanelSnapshot::framebuffer`, RGB565) + `computePanelLayout()` (`PanelLayout::lcd`) |
| `embr::drv_bme280` (`src/drv/bme280/`) | `renode/models/EmbrBme280.cs`: the registers, the compensation backwards, and the time a measurement takes | |
| `embr::drv_encoder` (`src/drv/encoder/`) | `renode/models/EmbrQuadEncoder.cs` wired to `EmbrPanelBridge.cs` (`encoder1:`..`encoder4:`, STM32 TIM CNT), `renode/models/EmbrRp2350PioEncoder.cs` (RP2350 PIO0 RX FIFO mirrors), and `renode/models/EmbrEspPcnt.cs` (ESP32-P4 & ESP32-S3 PCNT via GPIO matrix) | `embr::sim::KnobController` + `KnobWidget` (wheel, click-or-drag-to-detent, timed long-press -> `PanelCommand`) |
| `embr::drv_backlight` (`src/drv/backlight/`) | `renode/models/EmbrPanelBridge.cs` (`backlightAddress:`, reading STM32 TIM CCR, RP2350 `EmbrRp2350Pwm` mirror, or ESP32 `EmbrEspLedc.cs` duty-percent mirror) | `embr::sim::PanelSnapshot::backlightPct` + `backlightOverlayAlpha()` |
| `embr::drv_led` (`src/drv/led/`) | `renode/models/EmbrPanelBridge.cs` (GPIO input 0 via `-> bridge@0`, `ledActiveLow:`) | `embr::sim::PanelSnapshot::bLedOn` |
| `embr::drv_serial_usb` (`src/drv/serial_usb/`) | `renode/models/EmbrUsbOtgFs.cs` (F411; the DWC2 OTG core of the ESP32-P4 at `0x50000000` and of the ESP32-S3 at `0x60080000`), `renode/models/EmbrStm32UsbFs.cs` (G474), or `renode/models/EmbrRp2350Usb.cs` (RP2350 `usbctrl_hw` + DPRAM) (command + data TCP ports) | `embr::sim::UsbHostLink` (sleep, DTR, 1200-baud touch, reset, power cycle); with Embr Boot: `embr::boot::BenchHost`, `BenchSidebar`, `FirmwareBench` |
| `embr::drv_serial_uart` (`src/drv/serial_uart/`) | Renode built-in UART (`usart1` on STM32F4/G4), on a socket by `EmbrUartSocket.cs` (any free port) or `CreateServerSocketTerminal`, `EmbrRp2350Uart` (RP2350 `uart0`), or `EmbrEspUart` (ESP32-P4 & ESP32-S3 `uart0`) | `embr::link::TcpClientTransport` / `embr::link::SerialTransport` |
| STM32F411 flash (`embr::lite_stm32f4` / Embr Boot) | `renode/models/EmbrStm32F4Flash.cs` | `embr::boot::FirmwareBench` + `FaultyTransport` (fault-injected updates over `EmbrUsbOtgFs`) |
| STM32G474 flash (`embr::lite_stm32g4` / Embr Boot) | `renode/models/EmbrStm32G4Flash.cs` (dual-bank 2 KB pages + strict 64-bit ECC validation) | `embr::boot::FirmwareBench` + `FaultyTransport` (fault-injected updates over `EmbrStm32UsbFs`) |
| RP2350 QSPI flash (`embr::boot_port_rp2350` / Embr Boot) | `renode/models/EmbrRp2350Flash.cs` (4 MB XIP flash at `0x10000000`, 4 KB sectors / 256-byte pages, SRAM-caller check, `ResetOnProgram` hook, QMI/BootROM/SoC twin) | `embr::boot::FirmwareBench` + `FaultyTransport` (fault-injected updates over `EmbrRp2350Usb`) |
| ESP32-P4 SPI flash (`embr::boot_port_espidf` / Embr Boot) | `renode/models/EmbrEspSpiFlash.cs` (16 MB flash behind SPI0/SPI1: the mask ROM's and ESP-IDF's native and user-mode commands, `ResetOnProgram` hook, MMU-mapped XIP) with the rest of the P4 twin (`renode/embr_esp32p4.resc`: real mask ROM, two harts, SYSTIMER, interrupt matrix, LP domain and RTC watchdog) | `embr::boot::FirmwareBench` + `FaultyTransport` (fault-injected updates over `EmbrUsbOtgFs`) |
| ESP32-S3 SPI flash (`embr::boot_port_espidf` / Embr Boot) | `renode/models/EmbrEspSpiFlash.cs` in the S3 layout (4 MB, SPI1 at `0x60002000`, the MMU table at `0x600C5000` over the IBUS/DBUS cache windows; joins the split address of ESP-IDF's S3 erase) with the rest of the S3 twin (`renode/embr_esp32s3.resc`: real mask ROM, two Xtensa LX7 cores, RTC_CNTL and RTC watchdog, SYSTIMER, interrupt matrix, RER/WER emulation `EmbrXtensaEri.cs`) | `embr::boot::FirmwareBench` + `FaultyTransport` (fault-injected updates over `EmbrUsbOtgFs`) |
| `embr/hal/timer.h` | Renode's `STM32_Timer` (TIM5), `EmbrRp2350Timer` in `EmbrRp2350Flash.cs`, `renode/models/EmbrEspTimgCounter.cs` in `EmbrEspTimg.cs` | `src/hal/tests/TimerQueueTest.cpp` |
| `embr/hal/gpio_irq.h` | Renode's `STM32F4_EXTI` behind `renode/models/EmbrStm32Syscfg.cs`, `renode/models/EmbrRp2350IoBank0.cs`, `renode/models/EmbrEspP4Gpio.cs` | `src/hal/tests/TimerQueueTest.cpp` |
| `embr/hal/i2c.h` | `EmbrStm32F4I2c.cs`, Renode's `STM32F7_I2C` (STM32G4), `EmbrRp2350I2c.cs`, `EmbrEspI2c.cs` | `src/hal/tests/I2cTest.cpp` |
| `embr/hal/spi.h` | `EmbrStm32Spi.cs` with `EmbrStm32Dma.cs`, `EmbrRp2350Spi` in `EmbrRp2350Flash.cs`, `EmbrEspGpspi.cs`; at the other end `EmbrSpiEcho.cs` | `src/hal/tests/SpiTest.cpp` |
| `embr/hal/uart.h` | `EmbrStm32Uart.cs` (USART2), `EmbrRp2350Uart` in `EmbrRp2350Flash.cs` and `EmbrEspUart.cs`, all on `EmbrUartLine.cs`; at the other end `EmbrUartBench.cs` and `EmbrUartWaker.cs` | `src/hal/tests/UartEngineTest.cpp` |
| `embr/hal/adc.h` | `EmbrStm32F4Adc.cs`, `EmbrStm32G4Adc.cs`, `EmbrRp2350Adc.cs`, `EmbrEspAdc.cs`: `adc SetChannelMillivolts` and `StartRamp` | `src/hal/tests/AdcTest.cpp` |
| `embr/hal/sleep.h` | the core itself; `EmbrPinProbe.cs` counts its instructions, `EmbrIrqSweep.cs` wakes it | `src/hal/tests/SleepTest.cpp` |
| `embr/hal/power.h` | STM32: `EmbrStm32Pwr.cs` (what Stop mode does to the clocks, and Standby) and `EmbrStm32Rtc.cs` (the clock that goes on, at any rate the LSI may have). RP2350: `EmbrRp2350Xosc.cs` (the DORMANT state) and `EmbrRp2350AonTimer.cs` (the same, for the LPOSC). `EmbrRp2350Sequencer.cs` (the core without power). ESP32s: `EmbrEspSleep.cs`, light and deep sleep, under ESP-IDF's own sleep code | `src/hal/tests/PowerTest.cpp`, `examples/sleep_clocks`, `examples/sleep_uart`, `examples/sleep_off`, `examples/sleep_off_sweep` |
| `embr/hal/retained.h` | The backup registers in `EmbrStm32Rtc.cs`, POWMAN's scratch registers in `EmbrRp2350Sequencer.cs`, the ESP32s' RTC memory. Off, the twins fill all other RAM with noise | `src/hal/tests/RetainedTest.cpp`, `examples/sleep_off` |
| `embr/hal/can.h` | `EmbrStm32G4Fdcan.cs`, `EmbrEspTwai.cs`; the other node is `EmbrCanPeer.cs` | `src/hal/tests/CanTest.cpp` |
| `embr/hal/rng.h` | `EmbrStm32G4Rng.cs`, `EmbrRp2350Trng.cs`; `EmbrEspNoiseProbe.cs` watches the ESP32s' noise | `src/hal/tests/RngTest.cpp` |
| `embr/hal/dac.h` | `EmbrStm32G4Dac.cs` with TIM7 | `src/hal/tests/DacTest.cpp`, `AsyncGateTest.cpp` |
| Races with interrupts | `renode/models/EmbrIrqSweep.cs`: an interrupt at every instruction ([`irq_sweep`](../../examples/README.md)) | |

## Drop-In Pattern for a Product

A product's simulator uses three layers, keeping only board wiring, knob/label
configuration, and window drawing in the product repository:

### 1. Firmware: link the Embr drivers

Link the `embr::drv_*` targets your board wires (`embr::drv_st7789`,
`embr::drv_encoder`, `embr::drv_backlight`, `embr::drv_led`,
`embr::drv_serial_usb`, `embr::drv_serial_uart`).

### 2. Renode: compose the matching digital twins in `.repl`

Start from any of Embr's bare-board `.repl` files (see **Supported Board
Twins** above) and attach one Renode twin per driver instance. For example, on
an STM32 board (see `renode/boards/esp32p4_pico_panel.repl` for an ESP32
GPIO-matrix example):

```text
using "renode/boards/<board>.repl"

panel: Miscellaneous.EmbrSt7789 @ spi1
    width: 320
    height: 240

knob1: Miscellaneous.EmbrQuadEncoder @ none
    counterAddress: 0x40000824  // TIM4->CNT
    2 -> gpioPortB@8

bridge: Miscellaneous.EmbrPanelBridge @ none
    display: panel
    encoder1: knob1
    backlightAddress: 0x40000038  // TIM2->CCR2
```

### 3. Host UI simulator (SDL2 or any toolkit): drop in Embr's engine

1. Parse CLI options and scripted steps with `embr::sim::parsePanelSimOptions()`
   and `takeDueSteps()` (`PanelCli.h`).
2. Compute window, LCD, knob and optional sidebar rectangles with
   `embr::sim::computePanelLayout()` (`PanelLayout.h`).
3. Connect to `EmbrPanelBridge.cs` with `embr::sim::RenodeBridgeClient`
   (`RenodeBridgeClient.h`).
4. Instantiate one `embr::sim::KnobWidget` per `EmbrQuadEncoder` inside
   `embr::sim::KnobController` (`KnobController.h`), forwarding mouse/key/tick
   outputs straight to `client.sendCommands(...)`.
5. If your board uses `embr::drv_serial_usb` and Embr Boot, drop in
   `embr::boot::BenchHost` (`BenchHost.h`) for the USB host controls, package
   chooser, fault injection and bootloader actions; draw its `widgets()` and
   forward clicks to `benchHost.handleClick(...)`.
6. Draw the RGB565 `PanelSnapshot::framebuffer`, apply
   `backlightOverlayAlpha(snap.backlightPct)`, draw the LED indicator from
   `snap.bLedOn`, and draw each `KnobWidget` and `SidebarWidget` in your window
   toolkit (such as SDL2).

## Contributor Rule

When adding a new device driver in `src/drv/`:

- Add its matching Renode digital twin under `renode/models/` (or document the
  built-in Renode peripheral that models it).
- Add or extend its toolkit-free host simulator counterpart in
  `embr::sim_panel` (or `embr::boot_bench` / `embr::link_*` where appropriate).
- Update the matrix on this page, `src/drv/README.md`, `renode/README.md`, and
  `src/sim/panel/README.md`.
