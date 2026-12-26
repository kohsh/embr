# HAL Backend: RP2350

**Backend** (C11, firmware; `embr::hal_rp2350`). The [HAL](../README.md) on the
Raspberry Pi Pico SDK (`2.1.1`) for RP2350 (`rp2350-arm-s` Cortex-M33 and
`rp2350-riscv` Hazard3 RV32IMAC). Pico SDK headers stay private to this
module.

- `gpio.c`: `hardware_gpio`, pins by number (`EMBR_HAL_PIN(25)`).
- `pwm.c`: `hardware_pwm`; the pin decides the slice and the channel.
- `spi.c`: `hardware_spi` + `hardware_dma` IRQ-driven TX transfers.
- `uart.c`: `hardware_uart` RX/TX IRQ and blocking transfers.
- `timebase.c`: `hardware_timer` 1 ms alarm tick.
- `clock.c`: the microsecond clock on TIMER0, with alarm 1 for the timers.
- `gpio_irq.c`: pin interrupts, on the core that enables them, beside the SDK's other
  handlers of `IO_IRQ_BANK0`.
- `system.c`: 150 MHz system clock init and tick/delay/halt helpers.
- `quad_timer.c` + `quadrature_encoder.pio`: PIO state-machine hardware
  quadrature decoder on adjacent GPIO pairs.
- `usb_pcd.c`: direct `usbctrl_hw` + 4 KB `usbctrl_dpram` USB full-speed
  controller implementing `embrHalUsbPcdOps_t`, with `getDeviceUid()` backed by
  `flash_get_unique_id()`.

API: [`embr_hal_rp2350`](https://kohsh.github.io/embr/group__embr__hal__rp2350.html).
