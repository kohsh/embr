# Changelog

What changed in each release of Embr, with every module's version. Newest
first; the source archives are on
[GitHub Releases](https://github.com/kohsh/embr/releases).

## 0.1.0 - Unreleased

The first release from this repository: Embr Boot and the codec, moved
from [vmx-deck](https://github.com/kohsh/vmx-deck) with their history.

| Module | Version |
| :-- | :-- |
| `codec` | 0.1.0 |
| `boot_image` | 0.1.0 |
| `boot_protocol` | 0.1.0 |
| `boot_contract` | 0.1.0 |
| `boot_core` | 0.1.0 |
| `boot_update` | 0.1.0 |
| `boot_port_stm32f4` | 0.1.0 |
| `boot_port_stm32f4_display` | 0.1.0 |

### Added

- **codec:** COBS and CRC-16/CCITT-FALSE
- **boot:** Embr Boot, a signed single-slot USB bootloader: the image
  format, the wire protocol, the app contract, the boot decision and update
  session, the host updater and tool, and a lite STM32F4 port configured by
  a board's BSP
- Module versions with configure-time requirement checks and generated
  version headers
