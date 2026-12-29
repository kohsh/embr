# Reproducible Firmware Plan

**Status:** to do (2026-12-28). Nothing of it goes into Embr 4.2.0 or the VMX Deck
release after it.

The requirement, in the user's words: "Ninja or make, I don't care, the resulting binaries
must come out the same", and "maybe not the exact same, but I want the linker script to
place everything in the same relative locations."

So the linker script decides where everything goes, and nothing else does: not the build
tool, not the host, not the order of the link line, not the order inside a library. Then
a fault that only one layout shows (like the twin's stale hook, fixed in 4.2.0) can't hide
on one host, and a release can be checked against its source.

## Contents

- [The promise](#the-promise)
- [What was measured](#what-was-measured)
- [Why the layout differs](#why-the-layout-differs)
- [Decisions](#decisions)
- [Stages](#stages)
- [Tests](#tests)
- [Risks](#risks)

## The promise

Two levels, for every firmware file that a release publishes: on each of the six boards,
the client and the bootloader, their `.bin`, `.hex`, `.uf2` and `.elf`, the full images,
and the `.embr` packages.

1. **The same layout, always.** Every section and every symbol in the same order, so in
   the same place relative to the others, whatever these are:
   - Linux, macOS or Windows;
   - Ninja, Unix Makefiles, or Visual Studio with its inner Ninja;
   - the order of the link line, of a target's sources, and of the members in a library;
   - the folders of the checkout and the build, and the day.

   With the same compiler version, that is also the same addresses.
2. **The same bytes, where the inputs are the same.** With one source, one compiler
   version (13.2.rel1, from any host's package), the pinned ESP-IDF and Pico SDK, and the
   same options and signing key, the flashed bytes are the same: the images, the full
   images and the packages (Ed25519 is deterministic).

**Not promised:**
- the `.elf`'s debug info (paths of Arm's own build folders are in it; see cause 3);
- the bytes with another compiler version (the build says so instead, stage 2);
- host programs such as `embr_boot_tool`, and files that aren't firmware, such as the
  licenses' `.zip`.

## What was measured

VMX Deck v0.8.0 on Embr v4.1.1, preset `firmware-pico2-arm-release`, target `client`.
Each build is compared with the release's `client.elf` (built on Ubuntu with Unix
Makefiles and the downloaded Arm GNU 13.2.rel1), as `objcopy -O binary`.

| Build | Compiler package | Bytes that differ (of 93,312) | sha256 of the image |
| :-- | :-- | --: | :-- |
| The release: Ubuntu, Unix Makefiles | Linux, downloaded | 0 | `5a6b8c94…828d2b` |
| macOS, Unix Makefiles | macOS, installed from Arm | 716 | `fad2dc16…56e71c0` |
| macOS, Ninja | macOS, installed from Arm | 83,153 | `67b143ed…797e19` |
| Windows, Ninja | Windows, downloaded | 83,153 | `67b143ed…797e19` |

All four have the same 751 symbols and the same section sizes; only the order differs.
The two Ninja builds are the same, byte for byte, on two hosts with two packages.

## Why the layout differs

1. **The build tool orders the link line.** Ninja puts the objects of the linked `OBJECT`
   libraries (`vmxdeck_board`, `embr_board_rp2350_pico2`) before the target's own; Unix
   Makefiles after them. The linker scripts place `*(.text*)` in the order of the link
   line, so all that follows moves: the 83,153 bytes.
2. **Arm's packages order the C library differently.** Arm's Linux and Windows packages
   of 13.2.rel1 hold the same 650 members in `libc.a`, in another order, and the linker
   takes members in the archive's order. In the Linux one `strncmp` and `strncpy` come
   before `memmove` and `memset`; in the Windows one (and, by the result, the macOS one)
   after: the 716 bytes. Measured on the archives themselves, 2026-12-28.
3. **Five of those members differ inside, but not in code:** `memcpy`, `memset`,
   `memmove`, `strcmp`, `setjmp` (written in assembly) carry the path of Arm's build folder
   in their debug info (`/data/jenkins/workspace/GNU-toolchain/arm-13/build-…`), another
   one in each package. Their code is the same, byte for byte. Only the `.elf`'s debug
   info shows it.
4. **The presets name no generator**, so each host takes its default, and CI and the
   release choose Ninja only for the ESP32s.
5. **The compiler is not pinned.** `cmake/EmbrArmToolchain.cmake` takes any
   `arm-none-eabi-gcc` on the PATH or in the usual folders before it downloads 13.2.rel1;
   a PC with 14.2 installed builds with 14.2, and nothing says so.
6. **Three downloads have no checksum:** the Arm and RISC-V toolchains and Ninja for
   Windows.
7. **ESP32 images carry their build date and time** (`CONFIG_APP_COMPILE_TIME_DATE=y`,
   no `CONFIG_APP_REPRODUCIBLE_BUILD`), so they differ on every build, even twice on one
   PC. Nothing in Embr or VMX Deck reads that date (`git grep`, 2026-12-28). ESP-IDF's
   linker scripts are generated (`ldgen`); whether they order anything by the build tool
   or the host isn't measured yet.

The Pico 2 images carry no paths or dates, and `embr_boot_tool` puts no time into a
package.

## Decisions

- **The linker scripts sort by name.** Code, read-only data, data and zeroed data go in
  by section name (`SORT_BY_NAME`), not by the link line. Every function and variable has
  its own section (`-ffunction-sections -fdata-sections`, and `libc.a` is built the same
  way, `.text.memmove`), so one rule ends causes 1 and 2, for any build tool and package.
- **Names that the sort can't tell apart get an order, too.** Two `static` functions with
  one name in two files (seven in the deck's client, such as `s_txStart`) have the same
  section name. For them, the link line gets an explicit order, the same with each build
  tool: Embr's board objects, the product's board objects, the program's own, the SDK's.
  A check lists such names, so that a new one is seen.
- **The build tool stays free.** Ninja, Makefiles and Visual Studio are all promised; the
  presets may still name Ninja as the default.
- **The compiler version is stated, not guessed.** The toolchain modules name the
  expected version. Another one found on the PATH gives a warning, and an error in the
  release presets unless `EMBR_ALLOW_OTHER_TOOLCHAIN=ON` says it is meant.
- **Every download is checked** against a SHA-256 for each host's archive.
- **The ESP32s build with `CONFIG_APP_REPRODUCIBLE_BUILD=y`**, which ESP-IDF provides for
  this: no date and time, and no paths in the image.
- **The `.elf`'s debug info is left as it is.** It can't be made the same across Arm's
  packages without rewriting it (cause 3), and the layout and the flashed bytes are what
  the promise is about.
- **Anything else that can't be made the same goes to the user**, with the reason, and
  isn't left out quietly.

## Stages

| # | Stage | Where | State |
| :-- | :-- | :-- | :-- |
| 1 | SHA-256 for the Arm and RISC-V toolchain downloads (each host's archive) and Ninja for Windows | Embr `cmake/` | to do |
| 2 | The expected compiler version: a warning for another one, an error in the release presets | Embr `cmake/` | to do |
| 3 | `SORT_BY_NAME` for `.text*`, `.rodata*`, `.data*`, `.bss*` in the app templates and the reference bootloaders, and the link line's explicit order; boot checked on each board | Embr `cmake/`, `cmake/templates/`, `reference/boot/` | to do |
| 4 | The same in VMX Deck's bootloader scripts and its board package | VMX Deck `src/bootloader/boards/`, `src/client/boards/` | to do |
| 5 | The ESP32s: `CONFIG_APP_REPRODUCIBLE_BUILD=y`, then `ldgen`'s output and the layout compared between a Ninja and a Makefiles build | Embr `cmake/espidf/`, `reference/esp_bsp/`; VMX Deck `src/bootloader/boards/esp32*` | to do |
| 6 | The CI check (below): one board first, then all six | Embr and VMX Deck CI | to do |
| 7 | The release publishes each file's SHA-256, and a page says how to rebuild and check it | VMX Deck release and docs | to do |

Stages 1 and 2 are useful alone and come first. Each stage after them ends with its
boards' Ninja and Makefiles builds the same.

## Tests

- **The layout:** a script lists an `.elf`'s sections and symbols in address order
  (`nm -n`, `readelf -S`) with sizes, and compares two builds. It works across compiler
  versions too, by comparing the order alone.
- **Build tools, on one machine, every board:** CI builds the release presets with Ninja
  and with Unix Makefiles, on Linux, and compares the layout and every published file. On
  Windows, the Visual Studio preset (its inner Ninja) against Ninja, for one board.
- **A shuffled link line:** one build with the link line's objects in reverse order
  (a test-only option) must give the same layout. It proves that the sort, not the build
  tool's habit, decides.
- **Hosts:** the Linux, macOS and Windows jobs each publish the hashes and the layout of
  `rp2350_pico2_arm`'s files, and a last job compares them. Then all boards.
- **A difference fails the check and names the first symbol that moved,** with its
  address in each build and its file.
- **The firmware still works:** Embr's examples on each twin, and the deck's e2e test on
  every board, after stages 3 to 5, since the sort moves code.

## Risks

- **The sort moves code**, and the order matters in places: the Pico SDK's
  `.time_critical*` (copied to RAM) and `.flashdata*` (sorted already), the vectors and
  boot blocks (placed by name with `KEEP`, before the sort). Each board's boot is checked
  in stage 3.
- **ESP-IDF's generated scripts** may need their own sort, through linker fragments;
  stage 5 measures first.
- **Code may get slower or bigger** where the order put callers near callees. Stage 3
  compares sizes and the deck's e2e speed on each board.
- **Checksums go stale** when a toolchain version changes. That is the point: the change
  is then in one place, and reviewed.
