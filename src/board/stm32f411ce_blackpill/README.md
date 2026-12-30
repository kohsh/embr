# Board: STM32F411CE Black Pill

**Board** (C11, firmware; `embr::board_stm32f411ce_blackpill`). The bare
WeAct Black Pill a product builds on: the start-up file and linker script
(through stm32-cmake), the Cortex-M fault handlers, newlib's system calls and
heap, and `embrBoardBlackPillClock`, the clock tree for its 25 MHz crystal
(96 MHz SYSCLK, 48 MHz USB). Compiled into the product's
executable as its own objects (an interface library,
`embr_board_sources()`).

The fault handlers, system calls and heap, and the build
(`embr_board_stm32()`) are the STM32 boards' shared ones, in
[`src/board/stm32_common/`](../stm32_common/); the board's own sources are its
clock tree and its fault-hook setter.

The default linker script runs the executable from the start of flash. An
app the Embr Boot bootloader starts links into its slot instead, with
`embr_boot_app_link()` (see [Embr Boot](../../boot/README.md)), and the board
then leaves its default script out.

The fault handlers stop the core where a debugger can find it. A product that
would rather record the fault and reset sets a hook first with
`embrBoardBlackPillSetFaultHook()`; it gets the fault status (`CFSR`). An
Embr Boot app passes it to `embrBootAppFaultReset()`
([Embr Boot App](../../boot/app/README.md)), so the bootloader counts the crash.

No product pins: the product wires its peripherals, and their interrupt
handlers, in its own board code.

API: [`embr_board_stm32f411ce_blackpill`](https://kohsh.github.io/embr/group__embr__board__stm32f411ce__blackpill.html).
