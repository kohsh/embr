# Drivers

**Components** (C11, host and firmware). One module per device, each on the
[HAL interface](../hal/README.md) and, where it waits or locks, the
[OS interface](../os/README.md). A driver keeps no global state: it works on
an instance object (`embrDrv*Dev_t`) the product owns and passes by pointer,
so a board can have as many of each as it wires.

| Module | Device | Renode Digital Twin | Host Simulator Drop-In |
| :-- | :-- | :-- | :-- |
| `embr::drv_backlight` | a PWM backlight | `EmbrPanelBridge.cs` (`backlightAddress:`, reading STM32 TIM CCR, RP2350 `EmbrRp2350Pwm`, or ESP32 `EmbrEspLedc.cs`) | `embr::sim::PanelSnapshot::backlightPct`, `backlightOverlayAlpha()` |
| `embr::drv_encoder` | a rotary encoder on a quadrature timer, with its push switch (debounced, short and long presses) | `EmbrQuadEncoder.cs` + `EmbrPanelBridge.cs` (`encoder1:`..`encoder4:`), `EmbrRp2350PioEncoder.cs` (RP2350), `EmbrEspPcnt.cs` (ESP32-P4/S3) | `embr::sim::KnobController`, `KnobWidget` |
| `embr::drv_led` | an LED on a GPIO | `EmbrPanelBridge.cs` (GPIO input 0 via `-> bridge@0`, `ledActiveLow:`) | `embr::sim::PanelSnapshot::bLedOn` |
| `embr::drv_serial_uart` | a serial port on a UART: interrupt-driven, with a receive ring and a locked transmit | Renode built-in UART (STM32 `usart1`), `EmbrRp2350Uart` (RP2350 `uart0`), `EmbrEspUart` (ESP32-P4/S3 `uart0`) | `embr::link::TcpClientTransport` / `SerialTransport` |
| `embr::drv_serial_usb` | a serial port over USB CDC-ACM on the device controller, with the 1200-baud touch | `EmbrUsbOtgFs.cs` (STM32F4, ESP32-P4, ESP32-S3), `EmbrStm32UsbFs.cs` (STM32G4), `EmbrRp2350Usb.cs` (RP2350) | `embr::sim::UsbHostLink`; with Embr Boot: `embr::boot::BenchHost`, `BenchSidebar`, `FirmwareBench` |
| `embr::drv_st7789` | an ST7789 display over SPI with DMA (`display_types.h`: orientation, pixel format) | `EmbrSt7789.cs` + `EmbrPanelBridge.cs` (`display:`) | `embr::sim::RenodeBridgeClient` (`PanelSnapshot::framebuffer`), `computePanelLayout()` |

See [Digital Twins](../../docs/topics/digital_twins.md) for the full 1:1 drop-in
pattern across firmware, Renode and host UI simulators.

API: [`embr_drv_backlight`](https://kohsh.github.io/embr/group__embr__drv__backlight.html),
[`embr_drv_encoder`](https://kohsh.github.io/embr/group__embr__drv__encoder.html),
[`embr_drv_led`](https://kohsh.github.io/embr/group__embr__drv__led.html),
[`embr_drv_serial_uart`](https://kohsh.github.io/embr/group__embr__drv__serial__uart.html),
[`embr_drv_serial_usb`](https://kohsh.github.io/embr/group__embr__drv__serial__usb.html),
[`embr_drv_st7789`](https://kohsh.github.io/embr/group__embr__drv__st7789.html).

Tests: `tests/` (ctest label `drv`), on fake HAL objects and a fake OS.
