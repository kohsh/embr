# Embr Boot Contract

**Component** (C11, host and firmware). What the bootloader and the apps it
starts agree on: the app slot's write-once state words (`slot_layout.h`,
strided per flash program granule — 4 B, 8 B, or 256 B), the 64-byte mailbox
(`mailbox.h`, at the top of SRAM on bare-metal targets or in retained RTC
memory on ESP-IDF), and the bootloader's info block (`info_block.h`).

Used by the [Embr Boot Core](../core/README.md) and by every app a
bootloader starts.

API: [`embr_boot_contract`](https://kohsh.github.io/embr/group__embr__boot__contract.html).
