# Board: STM32F411CE Black Pill

**Board** (C11, firmware; `embr::board_stm32f411ce_blackpill`). The bare
WeAct Black Pill a product builds on: the start-up file and linker script
(through stm32-cmake), the Cortex-M fault handlers, newlib's system calls and
heap, and `embrBoardBlackPillClock`, the clock tree for its 25 MHz crystal
(96 MHz SYSCLK, 48 MHz USB). Linked as objects into the product's executable.

The default linker script runs the executable from the start of flash. An
app the Embr Boot bootloader starts links into its slot instead, with
`embr_boot_app_link()` (see [Embr Boot](../../boot/README.md)), and the board
then leaves its default script out.

No product pins: the product wires its peripherals, and their interrupt
handlers, in its own board code.

API: [`embr_board_stm32f411ce_blackpill`](https://kohsh.github.io/embr/group__embr__board__stm32f411ce__blackpill.html).
