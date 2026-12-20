# Development

## Prerequisites

| Tool | For | Notes |
| :-- | :-- | :-- |
| CMake 3.21+ and a C/C++ compiler | everything | CI uses CMake 4.5; GCC, Clang, AppleClang and MSVC are all built |
| Python 3.10+ | `embr.py` and the tools in `python/` | standard library only |
| Arm GNU Toolchain (`arm-none-eabi-gcc`) | `firmware-*` presets | optional locally: CMake auto-fetches `13.2.rel1` via `EmbrArmToolchain.cmake` when absent |
| ESP-IDF v5.4.5 | `firmware-esp32p4-*` and `firmware-esp32s3-*` presets | in `.espidf/` (`python3 embr.py --menu` / `embr.workbench.tools` installs it); export its environment (`IDF_PATH`, `IDF_TOOLS_PATH` and `idf_tools.py export`) before configuring; see `cmake/EmbrEspIdf.cmake` |
| Renode 1.17+ | `renode-boot` | optional; `embr.py --menu` / `embr.workbench.tools` can install a portable copy into `.renode-portable/` |
| clang-format and clang-tidy 23 | `format`, `lint` | CI's versions: `pip install clang-format==23.1.5 clang-tidy==23.1.6` (in a virtual environment, then point `EMBR_CLANG_FORMAT` and `EMBR_CLANG_TIDY` at its binaries; otherwise Homebrew's `llvm` comes first on macOS) |
| Doxygen 1.18 and Graphviz | `docs` | |

Run `python3 embr.py --check` to inspect what this machine has installed.
Dependencies are fetched by CMake (see
[THIRD_PARTY_NOTICES.md](../../THIRD_PARTY_NOTICES.md)).

## Presets

| Preset | What it builds |
| :-- | :-- |
| `host-debug` | Every host module and its tests (including `Workbench.Python` and `BootTools.Python`), Debug, with `compile_commands.json` (lint reads it) |
| `host-release` | The same, Release |
| `host-asan` | Debug with AddressSanitizer and UndefinedBehaviorSanitizer |
| `host-tsan` | Debug with ThreadSanitizer |
| `firmware-debug` | Reference STM32F411CE bootloader and test apps (`EMBR_TARGET=firmware`), Debug (build-only; no CTest) |
| `firmware-release` | The same, Release (`-Os`) |
| `firmware-g474-debug`, `firmware-g474-release` | The reference STM32G474CE bootloader and test apps |
| `firmware-pico2-arm-*`, `firmware-pico2-riscv-*` | The reference Raspberry Pi Pico 2 (RP2350) bootloader and test apps, on the Cortex-M33 or Hazard3 cores |
| `firmware-esp32p4-debug`, `firmware-esp32p4-release` | The reference ESP32-P4 board on ESP-IDF (`EMBR_HAL_BACKEND=espidf`): ESP-IDF's bootloader with Embr Boot's decision, the update-mode `factory` app, the test apps, and a merged 16 MB flash image |
| `firmware-esp32s3-debug`, `firmware-esp32s3-release` | The reference ESP32-S3 board (Adafruit ESP32-S3 Feather, `esp32s3_feather`) on ESP-IDF: the same set as the ESP32-P4, with a merged 4 MB flash image (the bootloader at offset `0x0`) |

Each host preset has a build and a test preset of the same name:

```sh
cmake --preset host-debug
cmake --build --preset host-debug
ctest --preset host-debug
```

Embr's own builds turn on every option (`EMBR_WITH_LINK`, `EMBR_WITH_BOOT`,
`EMBR_BUILD_TESTS`);
a product that fetches Embr gets them off unless it sets them. For firmware
builds, a consumer sets `EMBR_TARGET=firmware` (plus its HAL/OS/chip variables)
and includes `cmake/EmbrFirmwareTarget.cmake` before `project()`, calling
`embr_configure_firmware_toolchain()` before `project()` and
`embr_configure_firmware_target_abi()` after `project()`.

## The workbench

`embr.py` is built directly on `embr.workbench` (`WorkbenchApp`,
`PrereqRegistry`, and the `cmake` / `quality` recipe packs). Run any recipe
with `--run <recipe>`, inspect prerequisites with `--check`, build preset
bundles with `--build [BUNDLE]`, or open the interactive TUI with `--menu`
(`--plain` falls back to numbered prompts):

| Recipe | What it does |
| :-- | :-- |
| `build` | Configure and build `--preset` (`host-debug` or `host-release`, default `host-debug`) |
| `test` | `build`, then its CTest suite (C/C++ tests plus `Workbench.Python` and `BootTools.Python`) |
| `format` | clang-format every C/C++ file in `src/` and `reference/`, with the signature layout of `python/embr/format_code.py` |
| `format-check` | Fail if any file needs `format` |
| `lint` | clang-tidy over every translation unit in the preset's `compile_commands.json` (`EMBR_LINT_SHARD=K/N` takes every Nth from the Kth) |
| `docs` | Doxygen into `build/docs/html`, failing on any warning |
| `renode-boot` | Build the active board's release preset + `host-debug` and run Embr Boot's end-to-end suite in Renode (`python/embr/renode/boot_e2e.py`; `--board all` for every board) |
| `since` | Check every public symbol's `@since` tag and module `REQUIRES` (`check_since.py`) |
| `versioning` | Run `since`, `api_diff.py`, and `min_builds.py` ([Versioning](versioning.md)) |
| `gate` | `format-check`, `build` + `ctest` (and again with Ninja, in `build/<preset>-ninja`, when it is installed), `lint`, `docs`, `versioning` |

## CI

- **Ubuntu CI** (`ci-ubuntu.yml`): host-debug (Makefiles and Ninja),
  host-asan, host-tsan, host-release, firmware and `renode-boot` for every
  reference board, `versioning`, and `format-check` plus `clang-tidy` in
  three shards.
- **macOS CI** and **Windows CI** (`ci-macos.yml`, `ci-windows.yml`):
  host-debug, host-release (Windows also with Ninja and MSVC), firmware
  builds, and `renode-boot`: the F411 on pull requests, every reference board
  on `main`, nightly and by hand. On macOS, where hosted runners are scarce,
  both host presets run in one job (`_reusable-host.yml`'s `extra_presets`),
  and runs on `main` queue one behind another instead of overlapping.

Per board, `_reusable-firmware.yml` builds the debug and release presets and
debug again with Ninja (ESP-IDF boards always with Ninja, ESP-IDF installed
into `.espidf/` and cached), then checks the images with the vendor tools:
`python3 -m embr.boot.validate_images --board <board> --build-dir <dir>`
(`picotool info -a` on the RP2350 bootloader; `esptool image_info`,
`gen_esp32part.py` and the merged image's layout on ESP32). For the ESP32
boards, `_reusable-renode.yml` fetches the mask ROM
(`python3 -m embr.renode.esp_rom --chip <chip>`) before E1-E9.
- **Docs** (`docs.yml`): Doxygen on every pull request; on `main` it
  publishes to [kohsh.github.io/embr](https://kohsh.github.io/embr/).

All run on pull requests to `main` and on pushes to it; a newer push to a
pull request cancels its older run.

When GitHub runs short of macOS arm64 runners it cancels a queued job after
about 15 minutes ("The job was not acquired by Runner of type hosted").
`rerun-unacquired.yml` runs after each CI workflow that ends failed or
cancelled and reruns it, at most twice, only if one of its jobs never got a
runner (`.github/scripts/rerun_unacquired.py`, which takes `--dry-run`). On
Windows, the MSVC step adds only vcvars' new directories to `PATH`, and a
guard fails the job if `bash` would be the WSL launcher in `WindowsApps`.
