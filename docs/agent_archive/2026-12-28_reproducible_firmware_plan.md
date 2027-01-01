# Reproducible Firmware Plan

**Status:** done (2026-12-31, Embr 5.3.0). Stages 1 to 5 are done (Embr 4.3.0 and 4.4.0, VMX Deck
0.8.3). A Linux build against a Windows one found the C library's assembly in another order on
the STM32s, fixed for 5.0.1 ([Stage 6](#stage-6-if-a-real-build-needs-it)); stage 6 itself was
never needed. Stage 8, the CI check, is done: Embr's `layout.yml` (5.1.0, narrowed in 5.2.0)
and VMX Deck's for its bootloader and client (after 0.8.5). Stage 7: both ESP32s have one
layout on Linux, Windows and macOS and with Ninja and Makefiles, checked by `layout.yml` from
5.3.0. Rescoped with
the maintainer on 2026-12-31: the goal is that no test behaves differently because of where a
build was made, not a published proof, so the stage that published hashes is dropped.

The requirement, in the maintainer's words: "Ninja or make, I don't care, the resulting
binaries must come out the same", and "maybe not the exact same, but I want the linker
script to place everything in the same relative locations."

So the linker script decides where everything goes, and nothing else does: not the build
tool, not the host, not the order of the link line, not the order inside a library. Then
a fault that only one layout shows (like the twin's stale hook, fixed in 4.2.0) can't hide
on one host, and a release can be checked against its source.

## Contents

- [The promise](#the-promise)
- [What was measured](#what-was-measured)
- [Why the layout and the bytes differ](#why-the-layout-and-the-bytes-differ)
- [Names that the sort can't order](#names-that-the-sort-cant-order)
- [What stage 4 found](#what-stage-4-found)
- [Stage 6, if a real build needs it](#stage-6-if-a-real-build-needs-it)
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
- the `.elf`'s debug info (paths of Arm's own build folders are in it; see cause 4);
- the bytes with another compiler version (the build says so instead, stage 2);
- host programs such as `embr_boot_tool`, and files that aren't firmware, such as the
  licenses' `.zip`.

## What was measured

VMX Deck v0.8.0 on Embr v4.1.1, preset `firmware-pico2-arm-release`, target `client`.
Each build is compared with the release's `client.elf` (built on Ubuntu with Unix
Makefiles and the downloaded Arm GNU 13.2.rel1), as `objcopy -O binary`. All builds were
made on 2026-12-28, the release's day, so the build date (cause 3) didn't show.

| Build | Compiler package | Bytes that differ (of 93,312) | sha256 of the image |
| :-- | :-- | --: | :-- |
| The release: Ubuntu, Unix Makefiles | Linux, downloaded | 0 | `5a6b8c94…828d2b` |
| macOS, Unix Makefiles | macOS, installed from Arm | 716 | `fad2dc16…56e71c0` |
| macOS, Ninja | macOS, installed from Arm | 83,153 | `67b143ed…797e19` |
| Windows, Ninja | Windows, downloaded | 83,153 | `67b143ed…797e19` |

All four have the same 751 symbols and the same section sizes; only the order differs.
The two Ninja builds are the same, byte for byte, on two hosts with two packages.

## Why the layout and the bytes differ

1. **The build tool orders the link line.** Ninja puts the objects of the linked `OBJECT`
   libraries (`vmxdeck_board`, `embr_board_rp2350_pico2`) before the target's own; Unix
   Makefiles after them. The linker scripts place `*(.text*)` in the order of the link
   line, so all that follows moves: the 83,153 bytes.
2. **Arm's packages order the C library differently.** Arm's Linux and Windows packages
   of 13.2.rel1 hold the same 650 members in `libc.a`, in another order, and the linker
   takes members in the archive's order. In the Linux one `strncmp` and `strncpy` come
   before `memmove` and `memset`; in the Windows one (and, by the result, the macOS one)
   after: the 716 bytes. Measured on the archives themselves, 2026-12-28.
3. **The build date is in the image.** Compiled code that uses `__DATE__` or `__TIME__`,
   found through every file that each build compiles, headers too (Ninja's dependency
   lists, 2026-12-28):

   | Board | File | What it writes | Switch |
   | :-- | :-- | :-- | :-- |
   | Pico 2, Arm and RISC-V | Pico SDK `pico_standard_binary_info/standard_binary_info.c` | the date, in the binary info of the client, the bootloader and the test apps | `PICO_NO_BI_PROGRAM_BUILD_DATE=1` |
   | ESP32-S3 | ESP-IDF `esp_app_format/esp_app_desc.c` | the date and time, in each app | `CONFIG_APP_REPRODUCIBLE_BUILD=y` turns off `CONFIG_APP_COMPILE_TIME_DATE` |
   | ESP32-S3 | ESP-IDF `esp_bootloader_format/esp_bootloader_desc.c` | the date and time, in ESP-IDF's bootloader | the same, through `CONFIG_BOOTLOADER_COMPILE_TIME_DATE` |

   The STM32 boards use none (a match in the G4 HAL's `stm32g4xx_hal_uart.h` is a macro
   parameter named `__TIME__`), and the ESP32-P4 the same two as the S3 (2026-12-28).
   Nothing in Embr or VMX Deck reads these dates (`git grep`, 2026-12-28).
4. **Five of the C library's members differ inside, but not in code:** `memcpy`,
   `memset`, `memmove`, `strcmp`, `setjmp` (written in assembly) carry the path of Arm's
   build folder in their debug info (`/data/jenkins/workspace/GNU-toolchain/arm-13/build-…`),
   another one in each package. Their code is the same, byte for byte, so only the `.elf`'s
   debug info shows it on the Arm boards. On the ESP32s it may reach the flashed bytes:
   ESP-IDF writes the SHA-256 of the whole `.elf` into the app's description. Stage 7
   measures that.
5. **The `.elf`'s own header is flashed from a `.uf2`.** The app template
   (`cmake/templates/embr_boot_app_rp2350.ld.in`) starts the code 0x200 into the slot, and
   the linker loads the ELF file header and program headers into the room before it, at the
   slot's start. A `.uf2` made from the `.elf` then carries them; the header's `e_shoff`
   depends on the length of the debug info, and so on the build folder's name. Measured on
   Embr's six test apps on each Pico 2 board, and on VMX Deck's test apps and `client.uf2`
   (2026-12-28). The released full images are made from the `.bin` and are clean.
   The published `.elf` has it too: its first `LOAD` segment starts at file offset 0, at the
   slot's start, so a probe that loads segments (OpenOCD's `program`) writes the header
   there; GDB's `load` writes sections and doesn't. Flashed by itself, such a `client.uf2`
   leaves the slot without Embr Boot's magic: in the twin the bootloader shows the same
   screen as for an erased header and starts nothing (2026-12-28).
6. **The presets name no generator**, so each host takes its default, and CI and the
   release choose Ninja only for the ESP32s.
7. **The compiler is not pinned.** `cmake/EmbrArmToolchain.cmake` takes any
   `arm-none-eabi-gcc` on the PATH or in the usual folders before it downloads 13.2.rel1;
   a PC with 14.2 installed builds with 14.2, and nothing says so.
8. **Three downloads have no checksum:** the Arm and RISC-V toolchains and Ninja for
   Windows.

## Names that the sort can't order

Sorting by section name (`SORT_BY_NAME`) works because nearly every function and variable
has a section of its own (`-ffunction-sections -fdata-sections`; `libc.a` is built the
same way, `.text.memmove`). But in the deck's Pico 2 Arm client, 12 section names that
are loaded come from more than one file (the maps of a Makefiles build on macOS and a
Ninja build on Windows, 2026-12-28). For those, the sort keeps whatever order the linker
met them in:

| Section | From | What decides its order today | The way to fix it |
| :-- | :-- | :-- | :-- |
| `.text.s_txStart`, `s_txStop`, `s_txIsOver`, `s_rxStart`, `s_rxStop` | Embr `hal/rp2350`: `uart.c`, `uart_engine.c` | the order in `libembr_hal_rp2350.a` | rename, so that each name is unique |
| `.rodata.kPort` | Embr: `boot_app_rp2350` `app_port.c`, `hal/rp2350` `uart.c` | the link line | rename |
| `.bss.claimed` | Pico SDK `pio.c`, `timer.c` | the link line | place by file (below) |
| `.text` | `libg.a(libc_a-memcpy.o)`, `libgcc.a(_aeabi_uldivmod.o)`, `libgcc.a(_dvmd_tls.o)`: assembly without own sections | the archives' order (cause 2), which differs between Arm's Linux and Windows packages | sorted by member: `SORT_BY_NAME(*libc.a:*)(.text)` and the same for `libm.a`, `libgcc.a` (STM32, 5.0.1); placed by member on the Pico 2 |
| `.rodata` | `main.c`, `system_context.c`, Embr `serial_usb.c` | the link line | find why these aren't in sections of their own; else place by file |
| `.rodata.str1.4` | merged strings of 5 files | the link line; the linker merges them in the order it meets them | to be measured: place by file, or one order of the link line |
| `.init_array` | `crtbegin.o`, FreeRTOS's RP2350 port `port.c` (in `libembr_freertos_rp2350_port.a`) | the link line | place by file, in the order they must run |
| `.preinit_array.01000` | Pico SDK `boot_lock.c`, `runtime_init.c` | the link line | place by file, in the order they must run |

**Placing by file** has a catch: when the linker sorts or matches by file name, it may
compare the whole path as the link line gives it, and that differs by build tool (folders,
and `.o` against `.obj`). So stage 3 first finds out what `ld` compares. Patterns on the
member's own name (`*libgcc.a:_aeabi_uldivmod.o(.text)`) are the same in every package;
for our own objects, the file name without folder or extension is the goal.

**`.init_array` and `.preinit_array` run in their order.** That order must be the right
one, not only the same everywhere: today's order is written down first, and checked by a
test that it stays.

The list changes with the code. The check in stage 8 lists every loaded section name
that comes from more than one file, of all kinds, and fails on one that has no rule.

## What stage 4 found

Measured on Windows with Arm GNU 14.2.rel1, the release presets of the F411, the G474 and the
Pico 2 Arm, each built with Ninja and with NMake Makefiles (CMake's Makefile generators share the
link-line code), 2026-12-29. "Reversed": each image linked again from the same objects, with the
objects and the libraries in reverse order.

- **What `ld` compares when it matches by file:** the name as the link line gives it, folders
  included, or `archive:member`. `*` matches `/` too, so `*boot_lock.c.o*` matches `boot_lock.c.o`
  and `boot_lock.c.obj` in any build folder, and `*libgcc.a:_dvmd_tls.o` a member in any package.
- **Ninja against NMake:** all of Embr's boot images (the reference bootloaders and the test
  apps) are the same, on all three boards, byte for byte. Before, 4 of the Pico 2's 7 differed.
- **Reversed:** on the STM32s every image has the same layout, and the same bytes but for
  `embr_test_app_naps` (132 and 124 bytes). On the Pico 2 Arm every image keeps its sections, but
  the bytes differ in all seven (134 to 261), and in `embr_test_app_good` two symbols move.
  The causes, which no linker script can order:
  1. **Merged strings.** GCC puts each function's string literals in `.rodata.<function>.str1.N`,
     and `ld` merges all of them into the first such section it meets, in the order it meets
     them: the merged block's place, the order inside it and so its length follow the link
     line. One statement for them, first in `.rodata`, gives the block one place; the order
     inside stays. `-O1` for `ld` doesn't change it, and `-fno-merge-constants` puts the strings
     in one unnamed `.rodata` per file instead, which the sort can't order either.
  2. **Anonymous constants.** A constant that GCC folds into a `.LC` label (such as
     `kDefaultLineCoding` in `boot_port_rp2350`'s `usb_cdc.c`) lands in plain `.rodata`,
     `-fdata-sections` or not, and keeps the link line's order.
  3. **Arm veneers.** `ld` orders the veneers of one stub group by names built from section
     numbers, which follow the link line. `--stub-group-size=4` puts each caller's veneers after
     it, so they move with the sort (40 bytes more per test app), but the order among one
     caller's veneers stays.

  Stage 6's one order settles all three, and the reversed link then shows what is left.
- **The Pico 2 in RISC-V** (xPack GCC 14.2.0-3, the same day): RISC-V has small-data sections
  (`.srodata`, `.sbss`) that Arm doesn't, and the scripts took them unsorted; and its linker
  relaxes a call or an address load by the distance to its target (a `gp`-relative load for
  data within 2 KiB of `__global_pointer$`), so a 4-byte shift in RAM changes the size of code
  in flash. With both small-data sections sorted, and crt0's plain `.text` and the assembly
  files' plain `.data` placed by file, Ninja and NMake give the same seven images, byte for
  byte; before, `embr_test_app_naps` differed. Reversed: every image keeps its symbols' places
  but `embr_test_app_good` (its merged strings, cause 1), and the bytes differ in all seven
  (134 to 271), as on the Arm side.
- **The rules:** the Pico SDK's two `.preinit_array.01000` entries (`boot_lock.c` before
  `runtime_init.c`, as they always ran); libgcc's `.text` by member; on RISC-V, crt0's plain
  `.text` before the C library's and the plain `.data` of `crt0_riscv.S` and
  `irq_handler_chain.S` by file; Embr's own duplicates
  renamed (the UART engine's statics, the reference bootloader's `s_pBsp`).
- **The ELF header:** an app is linked with `-n`, so its first segment starts at the code,
  0x200 into the slot, and no `LOAD` segment covers the slot's first bytes. The flashed bytes and
  the symbols are the same as before, the stack section included.
- **Not covered:** Embr's examples use each board's own scripts (the Pico SDK's on the Pico 2),
  not these; they are not released.
- **The board libraries** (for 4.4.0): Embr's boards were OBJECT libraries, whose objects
  CMake's generators put at different places on the link line (Ninja first, Makefiles last). On
  the Pico 2 in Arm that swapped two veneers in VMX Deck's apps between a Ninja and a Makefiles
  build. As interface libraries they compile into each image as its own objects. With the
  release toolchains (Arm GNU 13.2.rel1, xPack RISC-V 14.2.0-3), Ninja against NMake: every boot
  image the same on the four boards; of the examples, 23 (F411) and 26 (G474) differed before
  and 2 now, and on each Pico 2 26 before and 1 now (`os_parts`). The examples are not released,
  so that is left.

## Stage 6, if a real build needs it

Stage 4 gives the same bytes from Ninja and NMake. What still follows the link line shows only
when the line is reversed by hand: merged strings, the order of one caller's Arm veneers and, on
RISC-V, relaxation, which turns any shift into different code sizes. The requirement is the
same relative layout from any build tool, so stage 6 is built only if a real build differs.
What is measured first:

1. VMX Deck's bootloader and client on its four GCC boards, Ninja against NMake, after stage 5.
   It found one: on the Pico 2 in Arm, two veneers swapped places in the apps, as the boards
   were OBJECT libraries. The board libraries settle it, not stage 6
   ([What stage 4 found](#what-stage-4-found)).
2. Windows against macOS: the release presets of the F411, the G474 and the Pico 2 in Arm and
   RISC-V, the SHA-256 of each boot image's `.bin`, with the same source and compiler version.
   Done for 4.4.0: all 28 images are the same (CMake 4.4.4 on Windows, 4.5.1 on macOS, Ninja on
   both).
   Linux against Windows, VMX Deck 0.8.5's release images (Arm GNU 13.2.rel1 from each host's
   package, 2026-12-31): the Pico 2's bootloaders and clients, Arm and RISC-V, are the same, byte
   for byte. On the F411 and the G474 the bootloader and the client differ: `memcpy` and `strlen`
   swap places, 16 bytes of alignment move, and everything after them shifts. Every object file
   is the same on both hosts; the cause is the C library's assembly, whose plain `.text` the
   sort can't order, and the member order of `libc.a`, which differs between the two packages.
   A `libc.a` with the two members swapped by hand reproduces it on one host. Sorting those
   archives' plain `.text` by member gives the same layout from either order (5.0.1).
3. The oldest CMake at hand against 4.4.4, on one board. Not measured yet.

If all match, stage 6 is "not needed so far", and the reversed-link numbers are the known limit.

**The design, if it is needed:** Embr's link step puts its own inputs in one order before `ld`
sees them, so the order of the line can't reach the image.

- **A link launcher**, the targets' `C_LINKER_LAUNCHER` and `CXX_LINKER_LAUNCHER`, set only on
  the targets `embr_boot_app_link()` links and on the reference bootloader, never globally. It
  is a `cmake -P` script, so a consumer needs nothing new. It reads the command (and its `@`
  response files) and sorts:
  - the objects, by the path after the last `CMakeFiles/`, with `/` for `\` and no `.obj` or
    `.o`: the same key from Ninja and Makefiles, whose paths differ;
  - the archives given by path, by file name, inside `--start-group` and `--end-group`.

  Flags, `-l` libraries, the linker script and the compiler driver's own startup objects stay
  where they are. A launcher the target already has runs after it.
- **It relies on** CMake 3.21, the property's first version and Embr's minimum, and on the
  Makefile and Ninja generators, the only ones that run it. The Visual Studio generator is
  covered by its inner Ninja build; others (Xcode) keep CMake's order, with one status line
  saying so. ESP-IDF apps link through ESP-IDF's rules and are left out.
- **Its risks:** in a group, which of two archives' definitions of one symbol wins can change,
  so the launcher fails on a strong symbol that more than one archive defines; the order of
  objects sets the order of C++ constructors across files, which the language leaves open; and
  every image changes once, a "Changed" entry.
- **Its test:** the reversed link runs through the launcher, and must give the same bytes on the
  four boards; with the launcher off, the differences come back.
- **Rejected:** overriding `CMAKE_<LANG>_LINK_EXECUTABLE` works with every generator, but it
  replaces each toolchain's rule and depends on CMake's version.

## Decisions

- **The linker scripts sort by name.** Code, read-only data, data and zeroed data go in
  by section name (`SORT_BY_NAME`), not by the link line. One rule ends causes 1 and 2,
  for any build tool and package.
- **Each name that the sort can't order gets a rule** (the table above): Embr's own
  duplicates are renamed, the rest are placed by file.
- **The link line gets one order as well**, the same with each build tool: Embr's board
  objects, the product's board objects, the program's own, the SDK's. It isn't what makes
  the layout the same, but it keeps the startup tables in a known order.
- **No build date in any image:** the switches above, set by Embr for every product.
- **The build tool stays free.** Ninja, Makefiles and Visual Studio are all promised; the
  presets may still name Ninja as the default.
- **The compiler version is stated, not guessed.** The toolchain modules name the
  expected version. Another one gives a warning in every preset, the release presets too,
  so that a distribution's compiler still builds. The release workflow and the CI
  comparison treat the warning as an error.
- **Every download is checked** against a SHA-256 for each host's archive.
- **The `.elf`'s debug info is left as it is.** It can't be made the same across Arm's
  packages without rewriting it (cause 4), and the layout and the flashed bytes are what
  the promise is about.
- **Anything else that can't be made the same goes to the maintainer**, with the reason,
  and isn't left out quietly.

## Stages

| # | Stage | Where | State |
| :-- | :-- | :-- | :-- |
| 1 | SHA-256 for the Arm and RISC-V toolchain downloads (each host's archive) and Ninja for Windows, in CMake and in the workbench's RISC-V install | Embr `cmake/`, `python/embr/workbench/` | done for 4.3.0 |
| 2 | The expected compiler version: a warning for another one, an error with `EMBR_REQUIRE_TOOLCHAIN_VERSION=ON` | Embr `cmake/` | done for 4.3.0; CI turns the error on in stage 8 |
| 3 | No build date: the Pico SDK and ESP-IDF switches; `__DATE__` and `__TIME__` looked for on all six boards | Embr `cmake/`, `cmake/espidf/` | done for 4.3.0: each board's release preset, built with another `SOURCE_DATE_EPOCH`, gives the same images, but for the test apps' `.uf2` (cause 5). VMX Deck follows when it pins the release |
| 4 | What `ld` compares when it matches and sorts by file; then `SORT_BY_NAME` and the rules for each shared name in the app templates and the reference bootloaders; the ELF header kept out of the slot (cause 5); the `.stack` section kept; boot checked on each board | Embr `cmake/templates/`, `reference/boot/`, `src/hal/rp2350/`, `src/boot/` | done for 4.4.0, but for what needs stage 6 ([What stage 4 found](#what-stage-4-found)) |
| 5 | The same in VMX Deck's bootloader scripts, and its own shared names; its board library an interface library | VMX Deck `src/bootloader/boards/`, `src/client/` | done for VMX Deck 0.8.3 |
| 6 | The link line's one order, if a real build differs | Embr `cmake/` | not needed so far ([Stage 6](#stage-6-if-a-real-build-needs-it)) |
| 7 | The ESP32s: `ldgen`'s output and the layout of a Ninja and a Makefiles build and of each host's build. The same layout, not the same bytes: the `.elf`'s SHA-256 that ESP-IDF writes into the image may differ | Embr `cmake/espidf/`, `layout.yml` | done for 5.3.0: the same layout on the three hosts and with both build tools. ESP-IDF's ldgen sorts by section name only; the one tie it leaves (the P4's `.srodata.cst8` from three `libc.a` members) has one order in Espressif's packages on every host, so it is listed in `cmake/espidf/layout_known.txt`, and `compare` catches a package that changes it |
| 8 | The CI check (below), with `EMBR_REQUIRE_TOOLCHAIN_VERSION=ON`: one board first, then all six; it includes the check that fails on a loaded section name from more than one file without a rule | Embr and VMX Deck CI | Embr's for 5.1.0: `layout.yml` and `python/embr/layout.py`, the four GCC boards' boot images (the ESP32s with stage 7). In 5.2.0 the check of shared names fails only on two members of one toolchain archive, whose order is the host's package's; the build's own files follow the link line, which `compare` checks. VMX Deck's `layout.yml` checks its bootloader, test apps and client the same way (done 2026-12-31) |
| 9 | ~~The release publishes each file's SHA-256, and a page says how to rebuild and check it~~ | VMX Deck release and docs | dropped (2026-12-31): the releases are attested, and the goal is the same layout in testing, not a proof for others |

Stages 1 and 2 are useful alone and come first. Each stage after them ends with its
boards' Ninja and Makefiles builds the same.

## Tests

- **The layout:** a script lists an `.elf`'s sections and symbols in address order
  (`nm -n`, `readelf -S`) with sizes, and compares two builds. It works across compiler
  versions too, by comparing the order alone.
- **Build tools, on one machine, every board:** CI builds the release presets with Ninja
  and with Unix Makefiles, on Linux, in two different checkout folders, and compares the
  layout and every published file. On Windows, the Visual Studio preset (its inner Ninja)
  against Ninja, for one board.
- **A shuffled link line:** one build with the link line's objects in reverse order
  (a test-only option) must give the same layout. It proves that the sort, not the build
  tool's habit, decides.
- **Another day:** one of the two builds runs with `SOURCE_DATE_EPOCH` set to another
  date, which GCC takes for `__DATE__` and `__TIME__`; a nightly job also compares with
  the hashes of the night before.
- **Shared names:** the check lists every loaded section name that comes from more than
  one file and fails on one without a rule.
- **Startup order:** `.preinit_array` and `.init_array` hold their entries in the order
  written down.
- **The slot's header stays free:** an app's `.uf2` writes nothing in the slot's first
  0x200 bytes, and no `LOAD` segment of its `.elf` covers them (stage 4).
- **Hosts:** the Linux, macOS and Windows jobs each publish the hashes and the layout of
  `rp2350_pico2_arm`'s files, and a last job compares them. Then all boards.
- **A difference fails the check and names the first symbol that moved,** with its
  address in each build and its file.
- **The firmware still works:** Embr's examples on each twin, and the deck's e2e test on
  every board, after stages 4 to 7, since the sort moves code.

## Risks

- **The sort moves code**, and the order matters in places: the Pico SDK's
  `.time_critical*` (copied to RAM) and `.flashdata*` (sorted already), the vectors and
  boot blocks (placed by name with `KEEP`, before the sort), and the startup tables. Each
  board's boot is checked in stage 4.
- **Matching by file may depend on paths** (above); stage 4 finds out before it relies on
  it.
- **ESP-IDF's generated scripts** may need their own sort, through linker fragments;
  stage 7 measures first.
- **Code may get slower or bigger** where the order put callers near callees. Stage 4
  compares sizes and the deck's e2e speed on each board.
- **Checksums go stale** when a toolchain version changes. That is the point: the change
  is then in one place, and reviewed.
