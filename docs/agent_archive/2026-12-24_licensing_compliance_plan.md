# Licensing Compliance Plan: Embr

**Status:** done (2026-12-25), in Embr 2.6.3. EL-01 and EL-02 took the
preferred route: all three files were written afresh. With the new HAL
configuration, all 104 object files of `firmware-release` came out identical,
and both boards' Renode boot suites pass. EL-05 is `embr.py --run notices`.
The G4 configuration header also followed ST's template, though without its
copyright line, so it was rewritten too (109 objects, all identical).

Embr is MIT-licensed ([`LICENSE`](../../LICENSE)) and publishes source-only
releases. A compliance audit across Embr,
[VMX](https://github.com/kohsh/vmx), and
[VMX Deck](https://github.com/kohsh/vmx-deck) confirmed **zero copyleft
(GPL/LGPL/AGPL/MPL) compatibility issues**: every fetched dependency is
permissive (`MIT`, `BSD-2-Clause` / `CC0`, `BSD-3-Clause`, `Apache-2.0`,
`Boost-1.0`).

Binary redistribution notice obligations fall on downstream projects that
compile and ship Embr (covered in
[VMX Deck's licensing compliance plan](https://github.com/kohsh/vmx-deck/blob/main/docs/agent_archive/2026-12-24_licensing_compliance_plan.md)).
However, Embr itself has two in-tree third-party attribution gaps and one
published-docs notice gap to resolve.

## Work items

Priority: **P1** is a missing required notice for third-party code committed in
this repository, **P2** is a documentation/notice inaccuracy, **P3** is
regression prevention.

| ID | Pri | Scope | Finding | Action |
| :-- | :-- | :-- | :-- | :-- |
| EL-01 | P1 | `src/hal/stm32f4/config/stm32f4xx_hal_conf.h` | File is copied from STMicroelectronics' `stm32f4xx_hal_conf_template.h` (`Copyright (c) 2017 STMicroelectronics`, **BSD 3-Clause**). Its header links to `opensource.org/licenses/BSD-3-Clause` instead of reproducing the 3 clauses and disclaimer required by BSD-3 §1 for source redistributions, and no full ST BSD-3 license text is committed in Embr. | Either **(preferred)** rewrite `stm32f4xx_hal_conf.h` cleanly as an Embr-authored configuration header (matching `src/hal/stm32g4/config/stm32g4xx_hal_conf.h`), or reproduce the full STMicroelectronics BSD 3-Clause copyright, conditions, and disclaimer in `THIRD_PARTY_NOTICES.md`. |
| EL-02 | P1 | `src/board/stm32_common/syscalls.c`, `src/board/stm32_common/sysmem.c` | Both files are STM32CubeIDE-generated (`Copyright (c) 2020-2023 STMicroelectronics` / `Copyright (c) 2023 STMicroelectronics`). Their headers state the software is licensed under *"the LICENSE file in the root directory of this software component"* (which is absent in Embr, falling back to *"provided AS-IS"*), and they are not disclosed in `THIRD_PARTY_NOTICES.md`. | **(Preferred)** Replace both files with clean, minimal Embr-authored newlib syscall and `_sbrk` stubs under Embr's MIT license (keeping the exact linker symbols and behavior verified by STM32 builds + Renode tests). If retained instead, explicitly list both files and their ST copyright/AS-IS notice in `THIRD_PARTY_NOTICES.md`. |
| EL-03 | P2 | `THIRD_PARTY_NOTICES.md` | Opening paragraph states *"Embr fetches these at configure time (FetchContent); none is copied into this repository"* (except `doxygen-awesome-css`), which contradicts EL-01 and EL-02 today. Also does not note toolchain runtime libraries (`newlib`, `libgcc`) linked by firmware targets for downstream consumers. | Update `THIRD_PARTY_NOTICES.md` so the repository-contents statement is exact after EL-01/EL-02, and add a short downstream note calling out that firmware builds also link the target toolchain's C/runtime libraries (`newlib`, `libgcc` with GCC Runtime Library Exception 3.1). |
| EL-04 | P2 | Doxygen site (`Doxyfile`) | `docs/theme/doxygen-awesome.css` and `docs/theme/doxygen-awesome-darkmode-toggle.js` are published with the Doxygen HTML site, carrying `SPDX-License-Identifier: MIT` and copyright headers, but `docs/theme/LICENSE` (the full MIT permission notice) is not copied into the generated site. | Add `docs/theme/LICENSE` to `HTML_EXTRA_FILES` in `Doxyfile` so every published docs build ships the full MIT permission text. |
| EL-05 | P3 | CI hygiene check | Nothing stops copied vendor templates with third-party copyright headers from being added without updating `THIRD_PARTY_NOTICES.md`. | Add a lightweight CI check scanning `src/` for unexpected third-party copyright headers outside an explicit allowlist, and asserting `LICENSE`, `THIRD_PARTY_NOTICES.md`, and `docs/theme/LICENSE` are present and included in the Doxygen output. |

## Implementation order

1. **EL-01 and EL-02 first:** Replacing `stm32f4xx_hal_conf.h`, `syscalls.c`,
   and `sysmem.c` with clean Embr-authored equivalents eliminates in-tree
   third-party C/header provenance altogether (and keeps downstream projects
   from inheriting ambiguous STMicroelectronics header references). Validate
   with full STM32F4 + STM32G4 firmware builds and Renode tests.
2. **EL-03 and EL-04:** Sync `THIRD_PARTY_NOTICES.md` and `Doxyfile`.
3. **EL-05:** Add the CI guard so the invariant holds going forward.

## Verification

- STM32F4 and STM32G4 release/debug firmware presets build cleanly and pass all
  Renode hardware/bootloader tests after EL-01 and EL-02.
- `git grep -i "STMicroelectronics" src/` returns zero unexpected vendor
  copyright headers (or every remaining match is explicitly accounted for in
  `THIRD_PARTY_NOTICES.md` with full license text).
- Doxygen HTML output includes the `doxygen-awesome-css` MIT license text.
- The new CI check passes on a clean run.
