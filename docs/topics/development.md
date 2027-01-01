# Development

## Prerequisites

| Tool | For | Notes |
| :-- | :-- | :-- |
| CMake 3.21+ and a C/C++ compiler | everything | CI uses CMake 4.5; GCC, Clang, AppleClang and MSVC are all built |
| Python 3.10+ | `embr.py` and the tools in `python/` | standard library only |
| Arm GNU Toolchain (`arm-none-eabi-gcc`) | ARM firmware presets (`firmware-{debug,release}`, `firmware-g474-*`, `firmware-pico2-arm-*`) | optional locally: CMake auto-fetches `13.2.rel1` via `EmbrArmToolchain.cmake` when absent, and checks its SHA-256. Another GCC version builds, with a warning (an error with `EMBR_REQUIRE_TOOLCHAIN_VERSION=ON`); `EMBR_FORCE_FETCH_ARM_TOOLCHAIN=ON` downloads `13.2.rel1` instead |
| RISC-V GCC Toolchain (`riscv32-unknown-elf-gcc` / `riscv-none-elf-gcc`) | `firmware-pico2-riscv-*` presets | optional locally: `embr.py --menu` installs into `.tools/riscv-gcc/` or CMake auto-fetches xPack `14.2.0-3` via `EmbrRiscvToolchain.cmake`, and checks its SHA-256. Another GCC version builds, with a warning (an error with `EMBR_REQUIRE_TOOLCHAIN_VERSION=ON`); `EMBR_FORCE_FETCH_RISCV_TOOLCHAIN=ON` downloads `14.2.0-3` instead |
| Raspberry Pi `picotool` | `firmware-pico2-arm-*` and `firmware-pico2-riscv-*` presets | UF2 generation, inspection (`validate_images`) and BOOTSEL flashing; `embr.py --menu` installs into `.tools/picotool/` |
| Ninja | `firmware-esp32p4-*`, `firmware-esp32s3-*`, and Ninja parity in `gate` | required for ESP-IDF presets on every host |
| ESP-IDF v5.4.5 | `firmware-esp32p4-*` and `firmware-esp32s3-*` presets | in `.espidf/` (`python3 embr.py --menu` / `embr.workbench.tools` installs it); export its environment (`IDF_PATH`, `IDF_TOOLS_PATH` and `idf_tools.py export`) before configuring; see `cmake/EmbrEspIdf.cmake` |
| Zephyr 4.4.3 | `zephyr` | in `.zephyr/` (`python3 embr.py --run zephyr --install` puts it there, about 500 MB; `EMBR_ZEPHYR_DIR` names another folder); beside it `dtc`, Ninja, `qemu-system-arm` and the Arm GNU Toolchain; macOS and Linux |
| Renode 1.17+ | `renode-boot` (all six reference boards) | optional; `embr.py --menu` / `embr.workbench.tools` can install a portable copy into `.renode-portable/` |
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
| `host-coverage` | Debug with `--coverage` (GCC or Clang), for gcovr: the weekly [Code Coverage](coverage.md) report |
| `host-fuzz` | libFuzzer targets (`EMBR_BUILD_FUZZERS=ON`, `build/host-fuzz/fuzz/`) with ASan, fatal UBSan, and coverage-instrumented libraries (Homebrew LLVM on macOS, Clang on Linux) |
| `firmware-debug`, `firmware-release` | WeAct Black Pill (`stm32f411ce_blackpill`, STM32F411CE, Cortex-M4F): reference bootloader and test apps (`EMBR_TARGET=firmware`, Debug / Release `-Os`; build-only) |
| `firmware-g474-debug`, `firmware-g474-release` | WeAct STM32G474CE (`stm32g474ce_weact`, STM32G474CE, Cortex-M4F): reference bootloader and test apps |
| `firmware-pico2-arm-debug`, `firmware-pico2-arm-release` | Raspberry Pi Pico 2, ARM (`rp2350_pico2_arm`, RP2350, Cortex-M33): reference bootloader and test apps |
| `firmware-pico2-riscv-debug`, `firmware-pico2-riscv-release` | Raspberry Pi Pico 2, RISC-V (`rp2350_pico2_riscv`, RP2350, Hazard3 RISC-V): reference bootloader and test apps |
| `firmware-esp32p4-debug`, `firmware-esp32p4-release` | Waveshare ESP32-P4-Pico (`esp32p4_pico`, ESP32-P4, dual-core RISC-V, ESP-IDF): ESP-IDF 2nd-stage bootloader with Embr Boot's decision, update-mode `factory` app, test apps, and merged 16 MB flash image |
| `firmware-esp32s3-debug`, `firmware-esp32s3-release` | Adafruit ESP32-S3 Feather (`esp32s3_feather`, ESP32-S3, dual-core Xtensa LX7, ESP-IDF): ESP-IDF 2nd-stage bootloader with Embr Boot's decision, update-mode `factory` app, test apps, and merged 4 MB flash image |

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

Firmware images carry no build date or time, so the same source gives the
same image on any day: Embr sets `PICO_NO_BI_PROGRAM_BUILD_DATE=1` for the
Pico SDK and `CONFIG_APP_REPRODUCIBLE_BUILD=y` for ESP-IDF, for a product's
builds too. So `picotool info` shows no build date, and ESP-IDF's boot log and
`esptool image_info` an empty compile time. With the ESP-IDF setting, the paths
in the debug info are short names such as `/IDF`; ESP-IDF writes
`gdbinit/prefix_map` in the build folder, which maps them back for GDB.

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
| `renode-boot` | Build the selected board's release preset + `host-debug` and run Embr Boot's end-to-end suite in Renode (`python/embr/renode/boot_e2e.py`; `--board <board>` for one board, or `--board all` for all six) |
| `since` | Check every public symbol's `@since` tag and module `REQUIRES` (`check_since.py`) |
| `versioning` | Run `since`, `api_diff.py`, and `min_builds.py` ([Versioning](versioning.md)) |
| `gate` | `format-check`, `build` + `ctest` (and again with Ninja, in `build/<preset>-ninja`, when it is installed), `module-builds`, `boot-coverage` (where LLVM is), `lint`, `docs`, `notices`, `versioning` |
| `notices` | No copied third-party code in the sources without a notice, and the theme's licence in the built docs site (run `docs` first) |
| `boot-coverage` | Whether Embr Boot's host tests take every branch of what runs in the bootloader (needs LLVM) |
| `boot-stack` | Whether half of the bootloader's stack is left at the worst, in Renode (`--board NAME` or `all`) |
| `template` | The starter project as a stranger would use it: copied elsewhere, built with its own presets, run here and in Renode (`--board NAME`, or everywhere) |
| `zephyr` | `embr::os` in a Zephyr application, in QEMU (`--install` fetches Zephyr first, `--variant NAME` runs one of them). Two cores need `riscv-none-elf-gcc` and `qemu-system-riscv64`, too, and are left out without |
| `boot-install` | The one-time install with a debug probe, rehearsed in Renode: OpenOCD runs the installer's own script (`--board NAME` of an STM32; needs OpenOCD) |
| `fuzz` | Configure and build `host-fuzz`, then run libFuzzer targets (`--target NAME`, `--seconds N`, default 30 s) |
| `fuzz-min` | Minimize a crash input (`--target NAME --crash FILE`) or merge a target's working corpus into `build/host-fuzz/merged/<name>/` |

Normal host presets (`host-debug`, `host-release`, `host-asan`, `host-tsan`) also build each harness with `FuzzReplayMain.cpp` and register `FuzzCorpus.<name>` CTest tests (label `fuzz-corpus`) that replay every seed in `src/<part>/fuzz/corpus/<name>/` without libFuzzer. Projects that fetch Embr via `FetchContent` can call `embr_add_fuzzer()` from `cmake/EmbrFuzz.cmake` the same way.

## Fuzzing

A fuzz target feeds one interface with generated input and checks a property
that must hold for all of it. The [fuzzing plan](../agent_archive/2026-12-24_fuzzing_plan.md)
lists every target with its property.

**When a target fails**

1. Get the input. CI uploads it as an artifact of the failed run; locally it is
   in `build/host-fuzz/artifacts/<name>/`.
2. Replay it: `build/host-fuzz/fuzz/<name> <file>`. It fails the same way each
   time, unless threads are involved.
3. Make it smaller: `python3 embr.py --run fuzz-min --target <name> --crash <file>`.
4. Find the check that failed. The compiler merges the `abort()` calls, so a
   backtrace of the normal build doesn't say which one it was. Build the target
   with `-O0`, then run it under `lldb`.
5. Decide which side is wrong, the code or the harness's idea of it, and fix
   that. A product bug also gets a unit test.
6. Commit the input to `src/<part>/fuzz/corpus/<name>/` under a name that says
   what it is. `ctest` replays it on every platform from then on.

**Adding a target**

1. Write `src/<part>/fuzz/fNN_name.cpp` and register it with
   `embr_add_fuzzer()`. Add it to the matrix in `fuzz-soak.yml` and to the plan.
2. Check the exact outcome with logic of its own, not only that nothing
   crashes. Take clocks and random numbers from the input.
3. Generate the edges on purpose: the last valid value and the first invalid
   one, with everything else right.
4. Plant a bug the target should catch, and see it caught before trusting a
   quiet run. If it takes long, commit the input that found it as a seed. Make
   sure the planted change was really built: macOS's `make` compares whole
   seconds and can keep the old object.

AddressSanitizer keeps a few hundred bytes for every thread ever started. Run a
target that starts threads in slices of about ten minutes.

## CI

- **Ubuntu CI** (`ci-ubuntu.yml`): host-debug (Makefiles and Ninja),
  host-asan, host-tsan, host-release, firmware and `renode-boot` for every
  reference board, `versioning`, `embr::os` on Zephyr, and `format-check` plus `clang-tidy` in
  three shards.
- **Ubuntu Fuzz CI** (`fuzz-pr.yml`, `fuzz-soak.yml`): pull requests touching
  `src/` run all 24 libFuzzer targets (`f01_boot_frame`..`f24_sealed_blocks`,
  from `src/<part>/fuzz/`) for 30 s each across two shards (`fuzz-pr.yml`); a
  weekly and manual workflow (`fuzz-soak.yml`) runs every target for 1 h each,
  at most 10 at a time,
  caching the merged corpus in Actions cache and uploading any failing input as
  an artifact. Every host CI job also runs the `fuzz-corpus` replay tests as
  part of `ctest`.
- **macOS CI** and **Windows CI** (`ci-macos.yml`, `ci-windows.yml`):
  host-debug, host-release (Windows also with Ninja and MSVC), firmware
  builds, and `renode-boot`: a single-board smoke check
  (`stm32f411ce_blackpill`) on pull requests, and all six reference boards on
  `main`, nightly and by hand. A push or pull request runs five of the examples
  there (`blink`, `os_parts`, `sleep_clocks`, `spi_nor`, `uart_dma`) and all
  of Embr Boot's suite; the nightly run and one by hand run every example, as
  Ubuntu CI does each time. On macOS, where hosted runners are scarce
  (GitHub cancels about a quarter of the jobs unstarted from about 14:00 to
  21:00 UTC), a pull request needs one runner and a full run two, one
  after the other (jobs asked for together are lost far more often): one for
  the host presets and the STM32 and RP2350 boards, one for the ESP32 boards. A
  failing board doesn't stop the ones after it; the ESP32 job is skipped only if
  the first never got a runner, and runs when that one is retried. The nightly
  run is timed so that GitHub's usual six to ten hours' delay lands it in the
  quiet hours, and runs on `main` queue one behind another.

The steps are two actions, `.github/actions/host-build` and
`.github/actions/firmware-board`, used directly on macOS and through
`_reusable-host.yml` and `_reusable-firmware.yml` elsewhere. Builds run one job
per core (`CMAKE_BUILD_PARALLEL_LEVEL`): a bare `--parallel` is `make -j` with
no limit, which can run a runner out of processes.

Per board, `firmware-board` builds the debug and release presets and
debug again with Ninja (ESP-IDF boards always with Ninja, ESP-IDF installed
into `.espidf/` and cached), then checks the images with the vendor tools:
`python3 -m embr.boot.validate_images --board <board> --build-dir <dir>`
(`picotool info -a` on the RP2350 bootloader; `esptool image_info`,
`gen_esp32part.py` and the merged image's layout on ESP32). For the ESP32
boards, it fetches the mask ROM
(`python3 -m embr.renode.esp_rom --chip <chip>`) before E1-E9.
- **Docs** (`docs.yml`): Doxygen on every pull request; on `main` it
  publishes to [kohsh.github.io/embr](https://kohsh.github.io/embr/).
- **Coverage** (`coverage.yml`): weekly and by hand, the host tests' line
  coverage on Linux, macOS and Windows, merged into one report on the docs
  site; see [Code Coverage](coverage.md). A pull request runs it only when it
  changes the coverage tooling.
- **Layout** (`layout.yml`): each board's release preset, with the expected
  compiler only (`EMBR_REQUIRE_TOOLCHAIN_VERSION=ON`), must give its boot images
  (`reference/`) the same layout on every host and with every build tool:
  `python3 python/embr/layout.py dump` writes each image's sections and symbols
  in address order, a last job compares each host's with Linux's
  (`layout.py compare`, which names the first symbol that moved), and on Linux
  a Ninja build is compared with the Makefiles one. `layout.py ties` reads each
  image's linker map (`embr_link_map()`) and fails on a loaded section name
  that comes from two or more members of one of the toolchain's archives
  (`libc.a`, `libgcc.a`...) under a rule that orders by name alone: the linker
  keeps those in the archive's member order, which each host's package has its
  own of. The script gives them a rule (`SORT_BY_NAME(*libc.a:*)(...)`), or a
  product lists one with `--known` and why. The ESP32s use ESP-IDF's generated
  scripts, whose ldgen sorts by section name only: their ties with one order on
  every host anyway are in `cmake/espidf/layout_known.txt`, and on Linux their
  Ninja build is compared with a Makefiles one. A pull request checks the F411
  on Linux and Windows, a push to `main` all six boards, and the nightly run adds
  macOS.

All run on pull requests to `main` and on pushes to it; a newer push to a
pull request cancels its older run.

When GitHub runs short of macOS arm64 runners it cancels a queued job after
about 15 minutes ("The job was not acquired by Runner of type hosted").
`rerun-unacquired.yml` runs after each CI workflow that ends failed or
cancelled and reruns it, up to five attempts in all, only if one of its jobs never got a
runner (`.github/scripts/rerun_unacquired.py`, which takes `--dry-run`). On
Windows, the MSVC step adds only vcvars' new directories to `PATH`, and a
guard fails the job if `bash` would be the WSL launcher in `WindowsApps`.
