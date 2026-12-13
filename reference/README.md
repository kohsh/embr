# Reference Board

**Test support** (C11). Embr's own board, the STM32F411CE Black Pill, used by
Embr's tests and CI and the example to copy when porting a board. Products
never link it.

- [`blackpill_bsp/`](blackpill_bsp/): `embr::reference_blackpill_board`,
  the board's flash map for Embr Boot (pure data, so the host simulator in
  [Embr Boot Tests](../src/boot/tests/README.md) models exactly the map the
  firmware uses), and its bootloader's USB identity
