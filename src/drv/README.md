# Drivers

**Components** (C11, host and firmware). One module per device, each on the
[HAL interface](../hal/README.md) and, where it waits or locks, the
[OS interface](../os/README.md). A driver keeps no global state: it works on
an instance object (`embrDrv*Dev_t`) the product owns and passes by pointer,
so a board can have as many of each as it wires.

| Module | Device |
| :-- | :-- |
| `embr::drv_backlight` | a PWM backlight |
| `embr::drv_encoder` | a rotary encoder on a quadrature timer, with its push switch (debounced, short and long presses) |
| `embr::drv_led` | an LED on a GPIO |
| `embr::drv_serial_uart` | a serial port on a UART: interrupt-driven, with a receive ring and a locked transmit |
| `embr::drv_serial_usb` | a serial port over USB CDC-ACM on the device controller, with the 1200-baud touch |
| `embr::drv_st7789` | an ST7789 display over SPI with DMA (`display_types.h`: orientation, pixel format) |

Tests: `tests/` (ctest label `drv`), on fake HAL objects and a fake OS.
