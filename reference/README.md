# Reference Board

**Test support** (C11). Embr's own board, the STM32F411CE Black Pill, used by
Embr's tests and CI and the example to copy when porting a board. Products
never link it.

- [`blackpill_bsp/`](blackpill_bsp/): `embr::reference_blackpill_board`,
  the board's flash map for Embr Boot (pure data, so the host simulator in
  [Embr Boot Tests](../src/boot/tests/README.md) models exactly the map the
  firmware uses), and its bootloader's USB identity, and, in firmware builds,
  `embr::reference_blackpill_bsp`: the board's `embrBootBsp_t` (25 MHz
  crystal, the KEY button on PA0, USB-C; no panel)
- [`boot/bootloader/`](boot/bootloader/): `embr_reference_bootloader`, Embr
  Boot on this board trusting the test signing key; the example to copy
  when writing a product's bootloader
- [`boot/test_app/`](boot/test_app/): `embr_test_app_<kind>`, the five test
  apps (good, nusb, hang, crsh, late) the Renode suite installs

The [Renode](../renode/README.md) machine for this board runs the reference
bootloader through Embr Boot's end-to-end suite:
`python3 embr.py --run renode-boot`.
