# Embr Boot Port: STM32F4

**Component** (C11, firmware). Embr Boot's platform, an `embrBootHal_t`,
on [Embr Lite: STM32F4](../../../lite/stm32f4/README.md). A product describes
its board in an `embrBootBsp_t` (`bsp.h`): the slot layout, clocks, the
update button, USB and, optionally, a panel. `embrBootPortHal()` (`hal.h`)
turns that into the platform the core runs on:

- flash writes and erases are refused outside the app slot;
- the CRC unit, the 1 ms tick, the watchdog, USB CDC and the option bytes
  come from the lite HAL, whose reset-cause and option-byte bits are checked
  at compile time against the boot contract's;
- the status screen is the product's choice: NULL for none, or a function
  drawing with the display target below.

The status screen is its own target, `embr::boot_port_stm32f4_display`
([its page](../stm32f4_display/README.md)).

The [reference boards](../../../../reference/README.md) and their bootloaders
are the examples to copy when writing a board's BSP and bootloader.

API: [`embr_boot_port_stm32f4`](https://kohsh.github.io/embr/group__embr__boot__port__stm32f4.html).
