# Embr Boot Port: RP2350

**Component** (C11, firmware). Embr Boot's platform (`embrBootHal_t`) and
minimal bare-metal RP2350 bootloader runtime (SRAM-resident QSPI flash
erase/program via `__not_in_flash_func`, `hardware_watchdog`, `hardware_flash`
unique ID, polling/IRQ `usbctrl_hw` CDC-ACM, and ARM-S / Hazard3 RISC-V app
handoff).

A product describes its board in an `embrBootBsp_t` (`bsp.h`): the 4 MB QSPI
flash layout (64 KB bootloader, 4 KB dedicated state sector at `0x10010000`,
app slot at `0x10011000`), system clock, update button, USB, and optional
ST7789 panel.

The status screen is its own target, `embr::boot_port_rp2350_display`
([its page](../rp2350_display/README.md)).

API: [`embr_boot_port_rp2350`](https://kohsh.github.io/embr/group__embr__boot__port__rp2350.html).
