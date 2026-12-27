# HAL Backend: ESP-IDF

**Backend** (C11, firmware; `embr::hal_espidf`). The [HAL](../README.md) on
ESP-IDF (`v5.4`) drivers for the ESP32-P4 (dual-core RISC-V) and ESP32-S3
(dual-core Xtensa LX7). ESP-IDF headers stay private to this module.

- `gpio.c`: `driver/gpio.h`, pins by number (`EMBR_HAL_PIN(8)`). `speed` sets the
  pad's drive strength. The driver that uses a pin connects it through the GPIO
  matrix.
- `pwm.c`: LEDC low-speed channels. `unit` picks the LEDC timer, whose outputs
  share a frequency. LEDC counts in powers of two; it gets the most bits that the
  frequency leaves of 80 MHz.
- `quad_timer.c`: a PCNT unit decoding A/B in 4x mode, accumulating past the
  hardware's 16-bit limits so the count wraps like a 16-bit timer. The driver
  picks the unit (`unit` is ignored). `glitchNs` goes up to 12787.
- `spi.c`: `SPI2_HOST` (and `SPI3_HOST` on the S3) through ESP-IDF's HAL, no hardware CS.
  With DMA, transfers of up to 32 KB each follow one another from the interrupt.
- `i2c.c`: the controller by its interrupts, on ESP-IDF's low-level functions.
- `uart.c`: ESP-IDF sets the port up, while this module owns its interrupt and FIFOs:
  byte by byte, or a FIFO at a time into a ring and from memory.
- `adc.c`: the digital controller, an interrupt for each value; polled reads through the
  RTC controller. `adc_claim.c` shares the converter with `rng.c`, whose noise it is.
- `can.c`: TWAI, classic CAN only.
- `flash.c`: a region of the main flash.
- `watchdog.c`: the RTC watchdog, which resets the whole chip. ESP-IDF's own watchdogs are
  apart from it.
- `intr.h`: a peripheral's interrupt, given back when it is created again.
- `timebase.c`: the tick, worked out from `esp_timer` when somebody asks. No interrupt.
- `clock.c`: the microsecond clock on `esp_timer`, with callbacks in its interrupt
  (`CONFIG_ESP_TIMER_SUPPORTS_ISR_DISPATCH_METHOD`, among Embr's defaults).
- `power.c`: `embrHalSleep()`. `EMBR_HAL_SLEEP_CLOCKS` is ESP-IDF's light sleep, which stops
  the other core, too, and measures the slow clock and its own overhead each time. It refuses
  what is shorter than that, some 5 to 8 ms, and the HAL stays at the core then. `esp_timer`,
  the tick and `embrHalClockUs()` count the sleep; FreeRTOS's own tick doesn't, so a task
  that waits meanwhile waits longer. A running RTC watchdog stands still.
- `gpio_irq.c`: pin interrupts through ESP-IDF's per-pin handlers, which the program
  may use too.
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
