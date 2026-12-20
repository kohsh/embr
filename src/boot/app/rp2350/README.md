# Embr Boot App Port: RP2350

**Component** (C11, firmware). Implements `embrBootAppPort_t` for RP2350
applications running in an Embr Boot XIP slot (`0x10011000`, body at
`0x10011200`), with SRAM-resident (`__not_in_flash_func`) 256-byte QSPI flash
programming into the dedicated state sector (`0x10010000`), `hardware_watchdog`
refresh, and software reboot.

API: [`embr_boot_app_rp2350`](https://kohsh.github.io/embr/group__embr__boot__app__rp2350.html).
