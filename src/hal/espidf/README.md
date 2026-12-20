# HAL Backend: ESP-IDF

**Backend** (C11, firmware; `embr::hal_espidf`). The [HAL](../README.md) on
ESP-IDF (`v5.4`) drivers for the ESP32-P4 (dual-core RISC-V) and ESP32-S3
(dual-core Xtensa LX7). ESP-IDF headers stay private to this module.

- `gpio.c`: `driver/gpio.h` flat pin numbers (`EMBR_HAL_GPIO_PORT_FLAT`).
  `speed` sets the pad drive strength. In `embrHalGpioConfigureAf()`,
  `alternate` is an IO_MUX function number: `0` (the usual case) leaves the
  pin's routing to the peripheral driver that claims it, through the GPIO
  matrix, and only applies pull and drive strength.
- `pwm.c`: LEDC low-speed channels. `timerId` picks the LEDC timer; the
  counter runs at a nominal 80 MHz / (`prescaler` + 1) with `period` + 1
  counts. LEDC counts in powers of two, so the raw compare value is scaled to
  the largest duty resolution that fits.
- `quad_timer.c`: a PCNT unit decoding A/B in 4x mode, accumulating past the
  hardware's 16-bit limits so the count wraps like a 16-bit timer. The driver
  picks the unit (`timerId` is ignored). `icFilter` sets the glitch filter in
  625 ns steps.
- `spi.c`: `spi_master` on `SPI2_HOST` (and `SPI3_HOST` on the S3), TX-only,
  mode 0, no hardware CS. With DMA, `transmitDma()` queues one GDMA
  transaction whose completion calls `txCpltCb` in ISR context (the driver
  picks the DMA channel).
- `uart.c`: the UART driver configures the port, while this module owns its
  interrupt and FIFOs, so RX bytes and TX-empty events reach the callbacks
  one at a time in ISR context.
- `timebase.c`: a periodic `esp_timer` tick (ESP-IDF owns the hardware
  timers).
- `system.c`: tick, busy-wait delay and halt. ESP-IDF configures clocks
  before `app_main()`; `embrHalSystemClockInit()` only accepts the running
  CPU frequency (`0` = default).
- `usb_pcd.c`: the DWC2 USB OTG core through
  [`embr::lite_dwc2`](../../lite/dwc2/README.md), with ESP-IDF's USB PHY
  driver. On the ESP32-P4 that is the high-speed core behind the UTMI PHY
  (`EMBR_HAL_USB_OTG_HS_FS`); on the ESP32-S3 the full-speed core behind the
  internal PHY (`EMBR_HAL_USB_OTG_FS`). `getDeviceUid()` returns the factory
  MAC address.

Interrupt priorities (`irqPrio`, NVIC style: lower is more urgent) map to ESP
interrupt levels 3 (`0..5`), 2 (`6..10`) and 1 (above).

API: [`embr_hal_espidf`](https://kohsh.github.io/embr/group__embr__hal__espidf.html).
