# Embr Boot

**Component set** (C11 firmware, C++20 host; `EMBR_WITH_BOOT`). A signed,
single-slot USB bootloader and the host tools that update a device through
it. A product supplies its board's flash map and BSP, its USB identity and
its signing keys; nothing here names a product or a board.

| Module | What it is |
| :-- | :-- |
| [Embr Boot Image](image/README.md) | The image header, CRC, body hash and Ed25519 signature |
| [Embr Boot Protocol](protocol/README.md) | The frozen wire protocol |
| [Embr Boot Contract](contract/README.md) | The slot words, mailbox and info block the bootloader and apps share |
| [Embr Boot Core](core/README.md) | The boot decision and the update session, with no platform |
| [Embr Boot Update](update/README.md) (host) | Packages, the protocol client, the updater |
| [Embr Boot Firmware Bench](bench/README.md) (host) | Updates an emulated board from a desktop simulator, with faults injected |
| [Embr Boot Tool](tool/README.md) (host) | The command-line host: pack, info, update, touch |
| [Embr Boot Port: STM32F4](port/stm32f4/README.md) (firmware) | The lite HAL, configured by a board's BSP |

Its tests are in [Embr Boot Tests](tests/README.md); the design it was built
from, with the decision and test IDs the code refers to, is
[`docs/design/embr_boot_design.md`](../../docs/design/embr_boot_design.md).

Embr Boot is optional and stays so: no module outside `src/boot/` may
require a `boot_*` module, and the configure step enforces it.
