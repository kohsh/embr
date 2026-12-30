# Board: Raspberry Pi Pico 2 (RP2350)

**Board** (C11, firmware; `embr::board_rp2350_pico2`). The bare Raspberry Pi
Pico 2 core board a product builds on, supporting both `rp2350-arm-s`
(Cortex-M33) and `rp2350-riscv` (Hazard3 RV32IMAC): Pico SDK runtime startup
and `PICOBIN` `IMAGE_DEF` metadata, ARM/RISC-V fault/trap handlers, and
`embrBoardPico2Clock` (150 MHz SYSCLK). Compiled into the product's
executable as its own objects (an interface library,
`embr_board_sources()`).

An app started by Embr Boot links into the XIP flash app slot with
`embr_boot_app_link()` (`templates/embr_boot_app_rp2350.ld.in`).

The fault/trap handlers stop the core where a debugger can find it. A product
that would rather record the fault and reset sets a hook first with
`embrBoardPico2SetFaultHook()`; it gets `SCB->CFSR` on ARM or `mcause` on
RISC-V. An Embr Boot app passes it to `embrBootAppFaultReset()`, so the
bootloader counts the crash.

API: [`embr_board_rp2350_pico2`](https://kohsh.github.io/embr/group__embr__board__rp2350__pico2.html).
