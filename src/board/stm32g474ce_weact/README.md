# Board: WeAct STM32G474CE

**Board** (C11, firmware; `embr::board_stm32g474ce_weact`). The bare
WeAct STM32G474CE core board a product builds on: the start-up file and linker
script (through stm32-cmake), the Cortex-M fault handlers, newlib's system
calls and heap, and `embrBoardWeActG474Clock`, the clock tree for its 8 MHz
crystal (170 MHz SYSCLK in Range 1 Boost, 48 MHz HSI48+CRS USB). Compiled into the product's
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
`embrBoardWeActG474SetFaultHook()`; it gets the fault status (`CFSR`). An
Embr Boot app passes it to `embrBootAppFaultReset()`
([Embr Boot App](../../boot/app/README.md)), so the bootloader counts the crash.

No product pins: the product wires its peripherals, and their interrupt
handlers, in its own board code.

API: [`embr_board_stm32g474ce_weact`](https://kohsh.github.io/embr/group__embr__board__stm32g474ce__weact.html).
