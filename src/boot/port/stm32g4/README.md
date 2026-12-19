# Embr Boot Port: STM32G4

**Component** (C11, firmware). Embr Boot's platform, an `embrBootHal_t`,
on [Embr Lite: STM32G4](../../../lite/stm32g4/README.md). A product describes
its board in an `embrBootBsp_t` (`bsp.h`): the slot layout, clocks, the
update button, USB and, optionally, a panel. `embrBootPortHal()` (`hal.h`)
turns that into the platform the core runs on:

- flash writes (64-bit double-word aligned) and 2 KB page erases (`0..255`
  across both banks) are refused outside the app slot;
- the CRC unit, the 1 ms tick, the watchdog, RM0440 PMA USB CDC and the
  option bytes (`OPTR` / `WRP1AR`) come from the lite HAL, whose reset-cause
  and option-byte bits are checked at compile time against the boot
  contract's;
- the status screen is the product's choice: NULL for none, or a function
  drawing with `embr::boot_port_stm32g4_display`.

The status screen is its own target, `embr::boot_port_stm32g4_display`
([its page](../stm32g4_display/README.md)).

API: [`embr_boot_port_stm32g4`](https://kohsh.github.io/embr/group__embr__boot__port__stm32g4.html).
