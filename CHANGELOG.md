# Changelog

What changed in each release of Embr, with every module's version. Newest
first; the source archives are on
[GitHub Releases](https://github.com/kohsh/embr/releases).

## 5.4.1 - Unreleased

### Fixed

- **hal 3.2.2:** `embr/hal/rng.h` says what a chip without a hardware RNG, and a host build,
  answers: `EMBR_HAL_UNSUPPORTED` for every call, before looking at the arguments, as the
  host stub and the unsupported port always did. It used to document `EMBR_HAL_INVALID` for a
  null buffer and `EMBR_HAL_OK` for a length of 0 without saying they apply only where there
  is a generator.

## 5.4.0 - 2027-01-02

### Added

- **ci:** the Coverage workflow measures the host tests' line coverage on Linux and macOS (the
  new `host-coverage` preset, gcovr) and Windows (`host-debug` under OpenCppCoverage), merges
  them into one report, and publishes it on the docs site at `coverage/`, weekly and by hand
  (see the new Code Coverage topic). `python/embr/coverage_report.py` makes OpenCppCoverage's
  paths relative to the repository.
- **ci:** `python/embr/coverage_report.py compare` compares `summary.json` against the previous
  `main` run in the Coverage workflow's job summary, showing the change in line, function and
  branch totals, files whose line coverage fell by more than 2 points, and the ten files with
  the most missed lines, emitting a workflow warning if total line coverage drops by more than
  1 point.
- **sim_test_support 1.1.0:** `FaultPlan` tells a test double which of its calls fail, and
  with what error, so a test reaches an error path with one line.
- **boot_sim 1.0.0:** a new module, `embr::boot_sim`: the simulated board Embr Boot's tests ran
  on (`FakeFlash`, `SimDevice`, `SimTransport`, `TcpSimServer`, in `embr::boot::sim`), now a
  board-neutral library other tests can use (the test passes its layout and board ID), and
  `embr_boot_sim_server`, which serves one reference board over TCP for Embr's tests.
- **link_pairing 1.1.0:** `PairingStore::setKeepUnreadable(true)` keeps a file of paired devices
  that couldn't be read, wholly or in part, as `<file>.unreadable`. Without it, as before, the
  next pairing replaces the file and what it held is lost.
- **boot_bench 1.2.0:** `FirmwareBench::setClientOptions()` sets the `ClientOptions`, the
  timeouts among them, that each job's `BootloaderClient` gets. The defaults suit a board on USB;
  a twin or a simulated board on a busy host can answer later, and a reboot is sent only once.

### Changed

- **link:** the macOS serial port enumerator calls IOKit through a private table
  (`SerialEnumeratorSystem`), so its tests run it against a fake registry. Nothing changes for
  a program that uses it.
- **link:** the Linux serial port enumerator walks a sysfs root passed to a private helper
  (`enumerateSysfsSerialPorts`), so its tests run it against a fake sysfs tree on every
  platform. Nothing changes for a program that uses it.
- **link:** the Windows serial port enumerator and port control call SetupAPI, the registry and
  Win32 comm functions through private tables (`SerialEnumeratorSystem` and
  `SerialPortControlSystem`), so their tests run them against fakes. Nothing changes for a
  program that uses them.
- **ci:** coverage counts branches from GCC on Linux only, without the exception paths the compiler
  adds to calls (`--exclude-throw-branches`); macOS, like Windows, adds lines only. About half of
  macOS's branches were those paths, so the old figure measured calls, not decisions.
- **ci:** the Coverage workflow's Linux job also runs Embr Boot's Renode end-to-end and
  stack-depth suites (`boot_e2e.py`, `boot_stack.py`) on the STM32F411 reference board with the
  coverage-instrumented `embr_boot_tool` (and `EMBR_BOOT_E2E_ANSWER_TIMES` enabled), so the
  host tool's lines and branches from real Renode runs join the weekly report.

### Fixed

- **link:** on Linux, a serial port whose sysfs entry couldn't be read stopped the listing, so
  `enumerateSerialPorts()` left out every port after it. It is now skipped and the rest are listed.
- **drv_st7789 2.0.2:** `embrDrvSt7789FlushRect()` sends a rectangle of more than 65535 bytes
  whole. It sent only the remainder of its size divided by 65536: 22528 of the 153600 bytes of
  a 240x320 screen.
- **drv_serial_usb 2.1.0:** `embrDrvSerialUsbWrite()` returns false when a bus reset, a suspend
  or an unplug discards the packet that it waits for. It returned true, as if the host had
  taken it. `embrDrvSerialUsbDev_t` has one more field for that.
- **link_transport 1.1.0, link_serial 1.0.2:**
  - A transport that was stopped in one of its own callbacks can be started again. That ended
    the program. A stop in a callback that comes before `start()` has returned is safe too.
  - `send()` returns false when the queue is full, as documented. It returned true and dropped
    the data.
  - `TcpClientTransport` without automatic reconnection calls `onDisconnected` when it can't
    resolve the host's name, as it does when it can't connect. It said nothing.
  - `TcpClientTransport::reconnect()` replaces an attempt that is still under way. Both used
    the same socket, so the client ended up without a connection.
  - `TcpClientTransport::flush()` waits for what was sent to go, as the other transports do. It
    returned at once, so a `stop()` after it could lose a last message.
- **link_secure 1.0.1:** a full queue in the transport below no longer breaks the encrypted
  channel. A record that the transport refuses is kept and sent first the next time, and
  `send()` returns false until it has gone. It was dropped, after which the other end could
  open none of the later ones, while `send()` returned true. And `SecureClientTransport` calls
  `onDisconnected` for a connection that is refused or that ends during the handshake.
- **boot_update 1.4.1:** `PackageBuilder::parseVersion()` takes digits and dots only, and throws
  `std::invalid_argument` for everything else. It took versions such as ` 1.2.3` and `-0.1.2`, and
  threw `std::out_of_range` for very large numbers.
- **boot_update 1.4.1:** `Updater` counts a `pollInterval` of zero as 1 ms. It divided by it, which
  ended the program on x86 and failed the update on Arm.
- **boot_update 1.4.1:** `Updater` reports an answer that it can't read as `UpdateError::Protocol`,
  as documented. It said `Transport`, which is for a device that went away.
- **lite_dwc2 1.0.3:** a stopped CDC port stays stopped. `embrLiteDwc2CdcWrite()` answered true
  and sent nothing, and it, `embrLiteDwc2CdcRead()` and `embrLiteDwc2CdcTakeTouch()` turned the
  USB interrupt back on.
- **link:** on Windows, a serial port another program holds is reported as busy, as on macOS and
  Linux: `touchSerialPort()` returns `Busy`, not `Failed`, and a firmware update says the port is
  in use.
- **link:** the Windows serial enumerator no longer reads past its buffer when a `PortName` fills
  it without a terminating NUL.

### Modules

| Module | Version |
| :-- | :-- |
| `drv_serial_usb` | 2.1.0 |
| `drv_st7789` | 2.0.2 |
| `boot_update` | 1.4.1 |
| `boot_bench` | 1.2.0 |
| `link_pairing`, `link_transport`, `sim_test_support` | 1.1.0 |
| `lite_dwc2` | 1.0.3 |
| `link_serial` | 1.0.2 |
| `link_secure` | 1.0.1 |
| `boot_sim` (new) | 1.0.0 |

The others are as in 5.3.0.

## 5.3.0 - 2026-12-31

### Added

- **ci:** `layout.yml` checks the ESP32-S3 and the ESP32-P4 too: the same layout on Linux,
  Windows and macOS, and with Ninja and Makefiles. ESP-IDF's ldgen sorts by section name only;
  the one tie it leaves, the P4's merged 8-byte constants from three members of `libc.a`, has
  one order in Espressif's packages on every host, and is listed in
  `cmake/espidf/layout_known.txt`. A layout is uploaded before the checks, so that hosts are
  compared even when a check fails. This finishes the reproducible firmware plan.

### Changed

- **tools:** `layout.py` also finds an image's map as `<file>.map`, the name ESP-IDF and
  `embr_espidf_add_app()` give it.

### Fixed

- **ci:** The ESP-IDF cache is kept for each Python version. ESP-IDF names its Python
  environment after the Python that made it, so a runner with another Python (`ubuntu-latest`
  is now 26.04, with 3.14) restored one it couldn't use, and the configure failed.

### Modules

All are as in 5.2.0.

## 5.2.0 - 2026-12-31

### Changed

- **tools:** `layout.py ties` fails only where the order can differ by host: on a loaded section
  name from two or more members of one of the toolchain's archives (`libc.a`, `libgcc.a`...),
  whose member order is each host's package's. A tie between the build's own files follows the
  link line and the build's own archives, which CMake makes the same on every host and with
  every build tool, and which `compare` checks. Embr's list of known ties is gone: every entry
  was of that kind. `--known` stays, for a product's own.

### Fixed

- **cmake:** The STM32 app template and the reference STM32 bootloader also place the C
  library's constants sorted by member: printf's `.rodata.blanks.1` and `.zeroes.0` are in two
  members of `libc.a`, so an app that links both had their order from the host's package. Found
  by `layout.py ties` in VMX Deck's client.

### Modules

All are as in 5.1.0.

## 5.1.0 - 2026-12-31

### Added

- **cmake:** `embr_link_map(<target>)` writes the linker's map beside the ELF, as
  `<file>.elf.map`. `embr_boot_app_link()` and the reference bootloader call it; a product's
  own image, such as a bootloader with its own linker script, may too.
- **tools:** `python/embr/layout.py`: `dump` writes the layout of a build's images (their
  sections and symbols in address order), `compare` compares two and names the first symbol
  that moved, and `ties` fails on a loaded section name that comes from more than one file
  under a rule that orders by name alone (the linker keeps those in the order it met them),
  unless a file of known ones says why its order is the same everywhere (`--known`, once for
  each file: a product's own linker script brings its own).
- **CI:** `layout.yml` builds the release presets with the expected compiler only and checks
  that the boot images have the same layout on Linux, Windows and (nightly) macOS, and with
  Ninja and Makefiles, and that their linker scripts leave nothing in the order the linker met
  it. A pull request checks the F411; `main` and the nightly run the four GCC boards.

### Modules

All are as in 5.0.1.

## 5.0.1 - 2026-12-31

### Fixed

- **cmake:** The STM32 app template and the reference STM32 bootloader place the plain `.text`
  of `libc.a`, `libm.a` and `libgcc.a` (their assembly, such as `memcpy` and `strlen`) sorted by
  member. It kept the archive's member order, which differs between Arm's Linux and Windows
  packages of the same toolchain, so an STM32 image built on Windows had another layout than the
  same image built on Linux: `memcpy` and `strlen` swapped places, and everything after them
  moved. Every STM32 image built on Linux moves those two functions once; the Pico 2's scripts
  were not affected.
- **renode:** `boot-install` runs on Windows. The installer ran the probe's stand-in,
  `openocd_probe.py`, as a program, which Windows can't do, and the stand-in's Tcl used `socket`,
  which OpenOCD's Tcl doesn't have on Windows: a batch file starts the stand-in there, and its
  Tcl asks the probe through the stand-in's new `--ask`. VMX Deck's install rehearsal shares it.

### Modules

All are as in 5.0.0.

## 5.0.0 - 2026-12-30

### Removed

- **os 3.0.0:** `<embr/os/legacy.h>`, the calls of `os` 1.x (`embrOs_t`, `embrOsCreate()`, its
  operations table), is gone, with its FreeRTOS and ESP-IDF implementations
  (`os_freertos` 3.0.0, `os_espidf` 4.0.0) and the `os_contract` example that checked it.
  `<embr/os/os.h>` is the OS interface. `os_host`, `os_zephyr`, `os_hal`, `drv_serial_uart`,
  `drv_serial_usb` and `drv_st7789` now require `os` 3.0.
- **docs:** The pages on moving to HAL 3.0 and OS 2.0.
- **modules:** Every module requires at least what Embr 4.0.0 had of each module it needs, so
  the versioning stage no longer builds them against older sources.

### Changed

- **renode:** The USB host model moves bulk data as a full-speed bus does: up to 19 packets of
  64 bytes in each 1 ms frame, each when the device has taken the one before, where it moved one
  a frame. In the simulator (not measured on a chip), an update over USB takes about a third of
  the twin's time it took, and Embr Boot's suites run up to 9 s faster.

### Fixed

- **cmake:** Embr's own ESP32 and Pico 2 firmware presets on Windows (through the Visual Studio
  bridge; VMX Deck's builds weren't affected). The bridge passed a cache list to the inner Ninja
  build as separate arguments, so the ESP32s' second-stage bootloader got one of its three include
  folders, and it passed no `IDF_TARGET`, so the ESP32-S3 preset built for the ESP32-P4. Fetched
  sources' object paths, which name the build folder twice, could pass Windows' 260 characters
  (they are now shortened past 240), and a Pico 2 build took the half-made `picotool` config of
  another build folder on `PATH`.
- **renode:** On Windows, Embr Boot's suites in Renode (`renode-boot`, `boot-stack`, `boot-install`)
  find `embr_boot_tool.exe` where Visual Studio builds it, in `Debug/`, and a firmware preset's
  images in the bridge's inner `ninja/` build, which the outer folder doesn't copy.

### Modules

`os` 3.0.0, `os_freertos` 3.0.0, `os_espidf` 4.0.0, `os_host` 1.1.1, `os_zephyr` 1.0.1, `os_hal`
2.0.1, `drv_serial_uart` 2.0.1, `drv_serial_usb` 2.0.1, `drv_st7789` 2.0.1. All others are as in
4.4.0.

## 4.4.0 - 2026-12-29

### Added

- **boot_update 1.4.0:** `ClientOptions::clock`, the device's time: with it, the waits for an
  answer, and the `Updater`'s limits for consent and the erase, end only when the device has
  had the whole limit of its time and the computer the whole limit of its own. For tests on an
  emulator that a loaded computer runs far below real time: a limit means as much of the
  device's time there as on an idle one, and no limit is shorter than without a clock. A clock
  that stands still for `ClientOptions::stillLimit` (10 minutes) ends the request with
  `ClockStalled`. Without a clock nothing changes.
- **embr_boot_tool:** `--emulator-clock tcp:HOST:PORT`, for tests on an emulator: the waits
  count the twin's time, from the USB model's command port. `--answer-times FILE` adds each
  command's longest answer in that time to a file.
- **renode:** The USB host model's command port answers `time` with the machine's emulated
  time, at once.
- **embr.emulator:** Embr Boot's suites (`boot_e2e`, `boot_install`, `boot_soak`,
  `boot_stack`) count their limits in the twin's time as well as the computer's, and the tool's
  too. A twin whose clock stands still for 10 minutes fails as "the emulator stands still", not
  as a device that doesn't answer. With the twin's clock the tool keeps its own limit for an
  answer, 500 ms of the device's time as on a real board, not the 5 s (20 s on the ESP32s) of
  the computer's time it had; a `Bench` without a machine keeps those.

### Changed

- **board_rp2350_pico2 1.0.3, board_stm32f411ce_blackpill 2.0.3, board_stm32g474ce_weact
  1.0.3:** Interface libraries, not OBJECT libraries: the board's files compile in each
  executable that links it, as its own objects. CMake's generators put another target's objects
  at different places on the link line (Ninja before the executable's own, Makefiles after
  them), and on the Pico 2 in Arm that order changed an app's image: two veneers swapped
  places between a Ninja and a Makefiles build. Linking the board is unchanged, but
  `$<TARGET_OBJECTS:embr_board_...>` no longer works, and an executable now sees the board's
  HAL module (`embr::hal_rp2350`, `embr::hal_stm32f4`, `embr::hal_stm32g4`) as it links it.
  The board's files compile with the executable's options; Embr's own build still checks them
  with its strict warnings (`embr_board_<board>_strict`). A configure check fails if a firmware
  target links an OBJECT library of Embr's.
- **embr.emulator:** `Renode.touch()` ends when the app has left the bus, which the USB host
  model now counts (`configurations=N` in its state), not after its whole limit: a touch on the
  F411 twin takes 0.2 s, not 10 s or more.
- **Embr Boot's linker scripts** (the app templates `cmake/templates/embr_boot_app*.ld.in` and
  the reference bootloaders' scripts): code, read-only data, data and zeroed data go in by
  section name, not in the order of the link line, and each name that more than one file has
  gets a rule. A boot image's layout no longer follows the build tool: Ninja and NMake give the
  same images, byte for byte, on the F411, the G474 and the Pico 2 in Arm and RISC-V (before, 4
  of the Pico 2's 7 differed). An app is linked with `-n`, so that no `LOAD` segment of its
  `.elf` covers the slot's header; `-n` alone changes no flashed byte. The UART engine's
  statics have names of their own. What still follows the link line (merged strings, folded
  constants, the order of one caller's Arm veneers) is for the next step,
  `docs/agent_archive/2026-12-28_reproducible_firmware_plan.md`.

### Fixed

- **board_rp2350_pico2 1.0.3, board_stm32f411ce_blackpill 2.0.3, board_stm32g474ce_weact
  1.0.3:** The board's fault handlers are in every image that links the board. As an OBJECT
  library's objects went only to the target that linked it directly, an image that reached the
  board through a static library (the Pico 2 reference bootloader, through its BSP) had the
  SDK's default handlers instead: HardFault, MemManage, BusFault and UsageFault on Arm, the
  machine exception on RISC-V. It now stops in the board's handler, or calls its fault hook;
  in the reference bootloader the watchdog still ends it, as before.
- **boot_update 1.4.0:** A frame cut short on its way to the device costs one more try, not
  two. The device kept the cut frame's start and took the next try as its rest: the two
  together were no frame, and that try was lost, too. A try after the first now starts with a
  delimiter, which ends what the device holds. A link that drops bytes does this: a twin's
  USB port when another program takes it over, or a serial line.

### Modules

`boot_update` 1.4.0, `board_rp2350_pico2` 1.0.3, `board_stm32f411ce_blackpill` 2.0.3,
`board_stm32g474ce_weact` 1.0.3. All others are as in 4.3.0.

## 4.3.0 - 2026-12-29

### Added

- **toolchain:** The configure warns when a firmware compiler is another version than the one
  Embr downloads (GCC 13.2.1 from Arm's 13.2.rel1, 14.2.0 from xPack's 14.2.0-3), as one found
  on the PATH may be. The firmware builds, but its bytes differ from a release's.
  `EMBR_REQUIRE_TOOLCHAIN_VERSION=ON` makes it an error.
- **embr.emulator:** `compile_models_once()` has Renode build all the C# models of a machine as
  one file, not each by itself: a twin starts in about half the time (an ESP32 in 5 s, not 10;
  measured on Windows). The examples and Embr Boot's suites use it; a product's launcher can,
  too. The `.resc` files are unchanged.
- **renode:** The ESP32 twins send the ROM's and the bootloader's log out at once, not at the
  baud rate: from each start of the chip until an app's first instruction, about 0.15 s less of
  emulated time for each start. ESP-IDF's bootloader waits for its log to be out before it
  starts the app, so the app finds the UART as before; from the app on, each byte takes its
  time as on the chip. Only the boot log's timestamps differ.
- **renode:** `EmbrUartSocket.cs` puts a UART's wires on a TCP socket, as
  `CreateServerSocketTerminal` does, but on any free port (`port: -1`; the log line names it),
  so that two twins with a serial link can run side by side. Raw bytes both ways; what the UART
  sends before a client connects waits for it; a client that stops reading never holds up the
  emulation; a reset of the machine leaves the connection alone.
- **renode:** `EmbrPanelBridge` takes any free port for `port: -1`; `Port` and the log line say
  which.
- **embr.emulator:** `own_settings()` gives a Renode its own settings file and monitor history.
  Two Renodes at once shared both, and one of them could stop at its start ("The process cannot
  access the file ... history"). The examples' runner and Embr Boot's suites use it.
- **renode:** The USB host model takes any free port for a socket given as -1
  (`StartSockets -1 -1`), and `DataPort` and `CommandPort` say which it took. Embr Boot's
  suites (`boot_e2e`, `boot_install`, `boot_soak`, `boot_stack`) use free ports now, so that two
  of them can run side by side; `EMBR_BOOT_E2E_DATA_PORT` / `EMBR_BOOT_E2E_CMD_PORT` still fix
  them, and 19011 / 19012 stay the defaults of the `.resc` files and of `Renode()`.

### Fixed

- **renode:** The STM32 twins' RTC wakes up on one timer, started again at each start, not on a
  new action for each start that stayed in Renode's clock until its time came: up to 1,310 at once
  in `sleep_off_sweep`. A wake now comes at the period computed, not 2 or 3 µs later. The examples
  bound the slow clock's entries on both boards.
- **renode:** The ESP32 twins' SYSTIMER, timer groups, watchdogs and light-sleep alarm left a
  pending action in Renode's clock each time a program set them again, until its time had come:
  hundreds to thousands by the end of a program, which Renode went through as time passed.
  `irq_sweep` took 149 s on the ESP32-S3, 15 s now. Each has one timer now, and the examples
  check, as on the Pico 2, that the clock holds few entries at the end.
- **toolchain:** The Arm and RISC-V compilers and Ninja for Windows were downloaded without a
  check. Each archive has its SHA-256 now, Arm's and xPack's own, and the workbench's RISC-V
  install checks the same.
- **firmware:** The images carried the day they were built: the Pico SDK's binary info its date,
  ESP-IDF's app and bootloader their date and time. The same source gave other bytes on another
  day. Embr turns both off now (`PICO_NO_BI_PROGRAM_BUILD_DATE=1`,
  `CONFIG_APP_REPRODUCIBLE_BUILD=y`), for a product's builds too; `picotool info` and ESP-IDF's
  boot log show no build date any more.
- **embr.py, on Windows:** `format` and `format-check` gave other results than elsewhere, as the
  line ends changed on the way to clang-format; `--run examples` failed with Visual Studio's
  generator; the versioning checks needed Python 3.12; and the ESP-IDF builds looked for its
  Python in the wrong folder.
- **boot_core, boot_app:** A state word is programmed with its own bytes, the smaller of the
  layout's `programGranuleBytes` and `stateWordStride`
  (`embrBootSlotStateProgramBytes()`, new in `boot_contract` 2.2.0). Before, it took a whole
  granule: with a granule larger than the stride, a write that started at the word ran over
  the next ones and outside what `bl_hal.h` allows. No board had such a layout until now; the
  others program the same bytes as before.
- **reference:** The ESP boards program the slot in 256-byte pages, not 4 bytes at a time
  (`programGranuleBytes` 256; the state words stay 4 bytes apart, as in the field). Each 4
  bytes cost a read before, a program and a read after, each an ESP-IDF flash operation that
  parks the other core: 64 times fewer of these calls now, and 16 times fewer page programs, as
  ESP-IDF writes 64 bytes at once. In the ESP32-S3 twin,
  one 191 KB update took 16.2 s of emulated time (49 to 66 s on the computer), and takes 4.6 s
  now (11.6 s). Not measured on a chip.

### Modules

`boot_contract` 2.2.0, `boot_core` 2.1.2, `boot_app` 2.0.2. All others are as in 4.2.0.

## 4.2.0 - 2026-12-28

### Added

- **os_zephyr 1.0.0:** `embr::os` in a Zephyr application, as a Zephyr module: tasks, locks,
  semaphores, events, queues, streams, pools, work and timers, without a heap, and also for
  Zephyr's own threads. Embr's HAL isn't part of it.
  [What to set, and what differs](src/os/zephyr/README.md).
- **embr.py:** `--run zephyr` runs what `embr::os` promises in a Zephyr application, in QEMU;
  `--install` fetches Zephyr 4.4.3 into `.zephyr/`.
- **os_freertos 2.2.0:** `EMBR_OS_CORES=2` runs tasks on both cores of the RP2350, Arm or RISC-V;
  `embrOsTaskConfig_t::core` pins one. While one core writes the flash, the other waits in RAM.
  One core stays the default. Tried in Renode only.
- **renode:** The Pico 2's second core, Arm and RISC-V, in `embr_rp2350_arm_cores.resc` and
  `embr_rp2350_riscv_cores.resc`. A flash write fails there while the other core runs from the
  flash. The examples `two_cores` and `shared_flash` use both.

### Fixed

- **hal_rp2350 3.2.2:** The chip's lock was a spin lock that FreeRTOS takes for itself on two
  cores, and both stood still. It is number 31 now.
- **hal_rp2350 3.2.2, boot_app_rp2350 1.0.2:** Flash writes go through the Pico SDK's
  `flash_safe_execute()`, which keeps the other core out of the flash if the program or its OS
  has said how.
- **reference:** The KEY button of the WeAct G474 connects its pin to 3.3 V, not to ground. The
  reference board had it the wrong way round, and so had its twin: on a real board the button
  did nothing.
- **renode:** The Pico 2's Arm twin kept its hook on a fault handler after the coprocessor trap
  it was for. The next program may have other code at that address: the client of a bootloader
  built on Windows had its 64-bit division there, and ran at 0.002x real time. The hook goes now
  once the handler has begun, and a reset takes away what is left.
- **renode:** The Pico 2's timer scheduled a new action in Renode's clock each time an alarm was
  set, and one it had set again stayed there until its time, up to 71 minutes later when the alarm
  was already past. A program that sets alarms often filled the clock, and Renode walks all of it
  at each step. Each alarm has one timer now.
- **renode:** The same in the Pico 2's SIO, at each write to MTIME, MTIME_CTRL or MTIMECMP, up to
  10 s later. FreeRTOS on RISC-V writes MTIMECMP at every tick, so the clock held thousands: a
  program ran slower and slower, down to 0.013x real time. Each core has one timer for its
  MTIMECMP now.

### Modules

`os` 2.1.1, `os_freertos` 2.2.0, `os_zephyr` 1.0.0, `hal_rp2350` 3.2.2, `boot_app_rp2350` 1.0.2.
All others are as in 4.1.1.

## 4.1.1 - 2026-12-28

### Fixed

- **boot-install:** The rehearsal of the one-time install no longer fails when a log message of
  Renode's lands in the middle of a number that it reads, as it does on a busy computer. The
  installer itself is as it was.

### Modules

All are as in 4.1.0.

## 4.1.0 - 2026-12-28

### Added

- **os 2.1.0:** `embrOsTaskList()` finds every task: its name, state, priority, the stack that it
  has left, and its share of the time since the last call. It needs no heap.
- **os 2.1.0:** `embrOsIdleInfo()` tells how often the idle task has stopped the core and, but for
  ESP-IDF, for how long.
- **os_freertos 2.1.0, os_espidf 3.1.0:** `EMBR_OS_CPU_STATS=ON` has the kernel measure those
  shares, without a timer of its own; on ESP-IDF the list needs it, too.
- **os_freertos 2.1.0:** `EMBR_OS_TRACE_HEADER` names a header with FreeRTOS's trace macros, for a
  recorder such as SystemView or Tracealyzer.
- **template/:** A starter project to copy: a small program for six boards and a computer, with
  [a walk through it](docs/topics/first_program.md). `cmake/EmbrProject.cmake` gives a project its
  board in two calls, `embr_select_board()` and `embr_add_program()`.
- **docs:** [Coming from FreeRTOS, CMSIS-RTOS2 or Zephyr](docs/topics/os_from_others.md).
- **os_host 1.1.0:** The list, without shares and stacks, which a computer can't tell.

### Fixed

- **ESP32-P4 twin:** Its SPI runs at the speed that it is set to. The model took the ESP32-S3's
  80 MHz for its source clock, where the P4 has 480: a display was six times too slow.
- **versioning:** A build against a module's oldest dependencies takes back what needs a newer
  version of them, too.

### Modules

`os` 2.1.0, `os_freertos` 2.1.0, `os_espidf` 3.1.0, `os_host` 1.1.0. All others are as in 4.0.1.

## 4.0.1 - 2026-12-28

### Fixed

- **hal_stm32f4, hal_stm32g4, hal_rp2350 3.2.1:** `embrHalSleep()` leaves a wake-up pin with the
  peripheral that receives on it. It made a plain input of it, so a UART whose RX pin had woken
  the chip received nothing any more. A UART can now wake every board:
  [Low Power](docs/topics/low_power.md) says how.
- **reference bootloader (RP2350):** It reserves the stack that it uses. The Pico SDK's 2 KB are
  too few for a signature check, which takes 3. Nothing was overwritten, as nothing else was in
  that memory. **If your bootloader's linker script comes from this one, take the change over**
  (`reference/boot/bootloader/bootloader_rp2350.ld`), and measure it: `embr.py --run boot-stack`
  does it for the reference boards, also in CI.
- **docs:** The page of the OS interface is readable again. The table of what each part costs stood
  between all of its lines.
- **install_bootloader (STM32G4):** The new option bytes take effect at once. The G4 goes on with
  its old ones until they are loaded, which the install left to the next power cycle: until then
  the bootloader had no write protection and refused every update, and an install over a protected
  one failed at the erase. The flash twin applied them at once, which hid it; it now has
  `LoadOptionBytes`, for scripts that set option bytes of their own.

### Added

- **examples:** `sleep_uart`, a chip that one byte wakes for the message after it.

### Tested

- **boot_core 2.1.1:** The host tests take every branch of what runs in the bootloader, but for
  11 that only guard against what an earlier check has refused. `embr.py --run boot-coverage`
  checks it, also in CI. No fault turned up. The layout's documentation now says that strict
  flash can't have pages of 256 bytes.
- **reference bootloader:** `python/embr/renode/boot_soak.py` installs one update after another in
  Renode and cuts the power at a random moment in about a third of them. Each must end with the
  new firmware running. CI does it every week. The STM32F411's flash twin now also reports a
  write or an erase that it refuses; its messages were hidden.
- **install_bootloader (STM32F4, STM32G4):** `embr.py --run boot-install` rehearses the one-time
  install in Renode, also in CI. OpenOCD runs the installer's own script; only the probe is
  emulated. It installs over an old firmware and over itself, loses the cable after the erase,
  and refuses a chip with read protection.

### Modules

`hal`, `hal_stm32f4`, `hal_stm32g4` and `hal_rp2350` 3.2.1, `boot_core` 2.1.1. All others are as in 4.0.0.

## 4.0.0 - 2026-12-28

The OS interface is complete enough not to reach past it, the same on every kernel, and
needs no heap. What a program doesn't call isn't linked. The same programs run on a
computer. The old calls stayed in `<embr/os/legacy.h>` until `os` 3.0.

As before, only the STM32F411 Black Pill has been on a bench, and not with this.

### Breaking

- **os 2.0.0:** `<embr/os/os.h>` has new calls, without a handle: objects are memory of the
  caller's, a call returns a status with a name, and the same call works from tasks and
  interrupts. Stacks are in bytes. `<embr/os/legacy.h>` has the calls of 1.x.
- **drv_serial_uart, drv_serial_usb, drv_st7789, os_hal 2.0.0:** No `os`, semaphores or
  mutexes in their configs: they have their own inside. The task to wake is `rxTask`, with
  the signal it gets in `rxSignal`.
- **os_freertos 2.0.0:** A `FreeRTOSConfig.h` needs `INCLUDE_xSemaphoreGetMutexHolder` 1 and
  `configTASK_NOTIFICATION_ARRAY_ENTRIES` of 2 or more.

### Added

- **hal_stm32g4, hal_rp2350, hal_espidf 3.2.0:** `embrHalSleep()` stops the clocks on every
  board: the STM32G474's Stop mode, the RP2350's DORMANT state, ESP-IDF's light sleep. In
  Renode only, as on the STM32F411: neither the current nor the time to wake has been
  measured.
- **hal 3.2.0:** `EMBR_HAL_SLEEP_OFF` works on every board: the chip is off until a time or a
  pin, and the program starts anew. `embrHalSystemResetCause()` then says
  `EMBR_HAL_RESET_WAKE`, `embrHalSleepLastWake()` what woke it, and `<embr/hal/retained.h>`
  keeps a few bytes meanwhile. [Low Power](docs/topics/low_power.md) has all of it. In Renode
  only.
- **boot_core 2.1.0, boot_contract 2.1.0 and the ports:** An app may turn the chip off: waking
  up uses none of its trials. With `EMBR_BOOT_WAKE_CHECK=header` the bootloader then checks
  only the header, for a faster start.
- **os_hal 2.0.0:** `embrOsHalPowerStart()` stops the chip's clocks whenever no task has
  anything to do, the kernel's tick included, until the next one is due or a pin wakes it.
  Tasks stay punctual to a tick (on the ESP32s, whose sleep is ESP-IDF's, to some
  milliseconds). A `FreeRTOSConfig.h` of your own needs `configUSE_TICKLESS_IDLE` 2 and
  `portSUPPRESS_TICKS_AND_SLEEP()` as in Embr's; ESP-IDF needs `EMBR_ESPIDF_AUTO_SLEEP=ON`.
  In Renode only; the current hasn't been measured.
- **hal 3.2.0:** `embrHalSleepConfig_t` has `isOver`, a question that `embrHalSleep()` asks
  with interrupts off right before it stops. Without it, an interrupt between the program's
  own look and the call was only noticed at the end of the sleep.
- **os_freertos 2.0.0:** `EMBR_FREERTOS_HEAP=OFF` builds the kernel without a heap, which
  nothing in `<embr/os/os.h>` needs.
- **os 2.0.0:** Tasks that can be joined and asked to stop, signals, priorities that change;
  recursive mutexes and spin locks; counting semaphores; event flags; queues with typed
  wrappers, to the front, peek and overwrite; byte streams and messages; block pools; work
  queues with delayed work and a cancel that waits; timers; deadlines; 64-bit time.
- **os 2.0.0:** `<embr/os/os.hpp>`, the same for C++20: constructors, `std::chrono` times,
  mutexes for `std::scoped_lock`. As small as C, which `embr.py --run os-cost` checks. It
  also makes [the table](src/os/README.md#what-it-costs) of what each part costs.
- **os_host 1.0.0:** `embr::os` on a computer, with real threads, a clock that a test moves,
  and interrupts that it plays.
- **os_none:** `embr::os` on a chip without an OS, so that the drivers work there.
- **examples:** `sleep_off`, a chip that is off most of the time. `os_cpp`, tasks and a queue in C++. `os_parts`, what each part promises, case by case. The same cases run on a
  computer under ThreadSanitizer.

### Changed

- **hal_espidf 3.2.0:** The HAL's clock, timers and tick are on `esp_timer`. The tick has no
  interrupt any more: an idle ESP32 runs 1 to 2 % of the time, not 5.

### Fixed

- **os_freertos 2.0.0:** Interrupts stay on when a program makes a task or a mutex before
  `embrOsKernelRun()`. FreeRTOS leaves them off, so the HAL's tick stood still until then.
- **hal 3.2.0:** `embrHalSleep()` slept up to 1 % too long, and in rare cases never came
  back: milliseconds that turned over between two of its waits weren't counted.
- **hal_stm32f4 3.2.0:** A tick that fell due just before `embrHalSleep()` stopped the clocks
  ended the sleep at once.
- **ESP-IDF builds:** A build directory notices when Embr's sdkconfig defaults change.

### Tested

- **boot_core:** Power cuts while the app confirms itself, several in a row, resets that keep
  the RAM, a flash that refuses, fails or lies at any point, and random sequences of them:
  10,000 in each run, a million in the weekly one. Embr Boot needed no change.

### Modules

- 3.2.0: `hal`, `hal_stm32f4`, `hal_stm32g4`, `hal_rp2350`, `hal_espidf`
- 3.0.0: `os_espidf`
- 2.1.0: `boot_core`, `boot_contract`, `boot_port_stm32f4`
- 2.0.0: `os`, `os_freertos`, `os_hal`, `drv_serial_uart`, `drv_serial_usb`, `drv_st7789`
- 1.1.0: `boot_protocol`, `boot_port_stm32g4`, `boot_port_rp2350`, `boot_port_espidf`,
  `lite_stm32f4`, `lite_stm32g4`
- 1.0.0, new: `os_host`

All others are as in 3.1.0.

## 3.1.0 - 2026-12-27

### Added

- **hal 3.1.0, hal_stm32f4 3.1.0:** `embr/hal/power.h` (`hal_power` in `EMBR_MODULES`):
  `embrHalSleep()` stops the clocks as well as the core until a time, a pin or a timer. The
  program then goes on where it was, its tick and `embrHalClockUs()` having counted the
  sleep. Whatever needs a clock (a transfer, PWM, an encoder, USB) keeps it, as does
  `embrHalSleepAllowAtMost()`. A running watchdog is fed in between. On the STM32F411 so
  far, and only in Renode: neither the current nor the time to wake has been measured.
- **os_freertos 1.1.0:** The core stops while no task has anything to do, until the next
  interrupt. With a `FreeRTOSConfig.h` of your own, set `configUSE_IDLE_HOOK` to 1 for it.
  A program that defines `vApplicationIdleHook()` keeps its own. What this saves in
  current hasn't been measured.
- **examples:** `os_idle`, two tasks that mostly wait. The core runs 0.2 to 0.5 % of the
  time on STM32 and RP2350, where it ran all the time, and 5 % on the ESP32s.

### Fixed

- **renode:** The ESP32-P4's twin runs five times faster again. Its ADC, new in 3.0.0,
  simulated a conversion every 10 µs for as long as the board ran, as ESP-IDF's bootloader
  never stops them. They are now worked out when a program looks.

### Modules

`hal`, `hal_stm32f4`, `hal_stm32g4`, `hal_rp2350` and `hal_espidf` 3.1.0, `os_freertos`
1.1.0. All others are as in 3.0.1.

## 3.0.1 - 2026-12-27

### Fixed

**os 1.0.1, os_freertos 1.0.2, os_espidf 2.0.1:**

- A wait is never shorter than asked. Milliseconds were rounded down to ticks: at 100 Hz,
  a wait of 1 ms was over after 3 µs, and at 1000 Hz it could be a little short. A wait
  may now last up to two ticks longer than asked.
- `embrOsNowMs()` is right at tick rates that don't divide 1000. At 128 Hz it was 10 %
  slow. `embrOsDelayUntilMs()` no longer drifts there.
- `embrOsMutexLock()` returns false for a mutex that was never created. It said that it had
  locked it. **A program that didn't check `embrOsMutexCreate()` may notice.** Without an
  OS it still returns true.
- A task ends when its function returns. It crashed.
- `embrOsGetTaskStackHwm()` gives 65535 for more than that, not the lowest 16 bits.
- ESP32: `onFatal` hears of a stack overflow, before ESP-IDF restarts the chip.

### Added

- **examples:** `os_contract` checks what `embr/os/os.h` promises on the real kernel.
  `embr.py --run examples --tick-hz 100` runs it at another tick rate.

### Modules

`os` 1.0.1, `os_freertos` 1.0.2 and `os_espidf` 2.0.1. All others are as in 3.0.0.

## 3.0.0 - 2026-12-26

The HAL covers what a board usually needs, the same way on five chips: timers, pin
interrupts, I2C, SPI both ways, background UARTs, ADC, DAC, CAN, flash, watchdog, random
numbers and sleep. A build takes only the modules it names. Every peripheral has an
example that also runs in Renode, on six boards.

Only the STM32F411 Black Pill has been on a bench, and not with everything that is new
here. The rest is tested in Renode and on the host.

### Breaking

- **hal 3.0.0** and its backends: configs say what is meant and not what a register
  holds. Pins are one value (`EMBR_HAL_PIN()`, `EMBR_HAL_STM32_PIN()`), SPI takes a
  highest clock in Hz and a mode, PWM a frequency and a duty as a share of full, and
  encoders a glitch time in nanoseconds. DMA streams go in `pBackend`.
- **os_espidf 2.0.0:** A task gets the stack it asks for. The size, in words, was
  passed on as bytes, so tasks had a quarter of it.
- **drv_backlight 2.0.0:** No `maxCompare`: the PWM knows its own scale.

### Fixed

- **hal_stm32f4 3.0.0:** The tick may run on TIM2 to TIM5 when APB1 and APB2 run
  at different speeds: those timers hang on APB1.
- **hal_rp2350 3.0.0:** Sending by interrupt starts with the first byte. The UART
  interrupts when a byte has left and not while it is empty, so `drv_serial_uart`'s
  first write never began unless something had been sent before.
- **hal_rp2350 3.0.0:** `embrHalUartTransmit()` gives up after its timeout, as the other
  backends do.
- **hal_espidf 3.0.0:** A peripheral may be created again: it gives its interrupt back
  first. The second `embrHalUartCreate()` for a UART failed.
- **boot_update 1.3.2:** An update of a slow device succeeds. If checking the image took
  longer than one wait, 5 s, the host asked again and threw away the answer to the first
  try, each time: the update was reported as failed, although the device had installed it.
- The two clock fixes of 2.6.8.

### Added

- **hal 3.0.0:** Flash (`flash.h`), the watchdog (`watchdog.h`), and in `system.h`
  why the chip was reset, its unique number and a reset call, on every backend.
- **hal 3.0.0:** A microsecond clock and any number of timers that call back
  (`timer.h`), and a callback when a pin changes (`gpio_irq.h`), on every backend.
  What they share with interrupts is written once and runs in the host tests too.
- **hal 3.0.0:** `embrHalSleepUntil()` (`sleep.h`) stops the core until an interrupt has
  brought what the program waits for, or a time is over, on every backend.
- **hal 3.0.0:** I2C on every backend (`i2c.h`), up to 1 MHz where the chip can:
  write, read and both with a repeated start, blocking or with a callback. A target
  that holds the bus is clocked free.
- **hal 3.0.0:** SPI receives too: `embrHalSpiTransfer()` blocks,
  `embrHalSpiStart()` calls back, and `embrHalSpiCancel()` ends it. `dma.h` declares
  buffers that a DMA may write to on every chip.
- **hal 3.0.0:** Random bytes (`rng.h`), CAN and CAN FD (`can.h`) and the DAC
  (`dac.h`) on the chips that have them. `EMBR_HAL_HAS_RNG`, `_CAN`, `_DAC` and so on
  say at compile time what is there.
- **hal 3.0.0:** The ADC (`adc.h`) on every backend: a pin, all pins, or thousands of
  scans in the background. Values have 16 bits on every chip.
- **hal 3.0.0:** A UART receives into a ring while the program does something else
  (`embrHalUartStartReceive()`), and calls back when the line pauses or the ring is half
  full. `embrHalUartStartTransmit()` sends from memory. By DMA on STM32; the ESP32s and
  the RP2350 receive through their FIFOs.
- **drv_bme280 1.0.0:** Temperature, pressure and humidity from a BME280 over I2C.
- **drv_spi_nor 1.0.0:** 25-series SPI NOR flash up to 16 MB.
- **os_hal 1.0.0:** `embrOsHalSpiTransfer()`, `embrOsHalI2cTransfer()`,
  `embrOsHalAdcScans()`, `embrOsHalUartTransmit()` and `embrOsHalUartReceive()`: the
  task sleeps until the interrupt.
- **os_hal 1.0.0:** With `EMBR_HAL_THREAD_SAFE`, each HAL object holds a lock in its
  own memory, so tasks on any core may share it. Off by default.
- **examples:** `examples/`, one program per peripheral for all six boards, which
  `embr.py --run examples` also runs in Renode. `blink`, `flash`, `reset`,
  `timer`, `gpio_irq`, `irq_sweep`, `i2c`, `bme280`, `spi`, `spi_nor`, `os_wait`,
  `rng`, `can`, `dac`, `adc`, `uart_dma`, `sleep`
  and, thread-safe, `shared_uart`.
- **renode:** `EmbrPinProbe.cs` logs each edge of a pin with its time and the
  instructions run by then.
- **renode:** `EmbrIrqSweep.cs` raises a pin one instruction later each time, so that
  an interrupt comes at every instruction of a piece of code. `irq_sweep` uses it on
  the timers and pin interrupts, after it has found a race planted for it.
- **renode:** The twins have the ESP32s' general-purpose timers, the RP2350's pin
  interrupts and Hazard3's `cm.push` and `cm.pop`, and the STM32's choice of the port
  behind an external interrupt.
- **renode:** I2C controllers for the STM32F4, RP2350 and ESP32s, one DMA model for
  each STM32, SPI at its real speed on STM32 and ESP32, the generators of random numbers,
  FDCAN, TWAI, the STM32G4's DAC, and the ESP32-P4's analog registers, without which its
  PLL read as 0 MHz. Outside the chips: a BME280, a SPI NOR flash and a CAN node.
- **renode:** The ADCs of all five chips, with voltages that a test sets or lets rise.
- **renode:** A second UART on each board. The RP2350's and the ESP32s' UARTs and the
  STM32s' second one send at their baud rate, lose what doesn't fit into their FIFO, and
  notice when the line pauses (`EmbrUartLine.cs`). They sent at once and lost nothing.
- **build:** `EMBR_MODULES` lists the modules to build, and Embr adds what they
  need. Of the HAL it compiles the peripherals in use. `embr.py --run
  module-builds` proves that each builds alone.

### Changed

- **build (ESP32):** Embr adds the ESP-IDF components it needs itself, so a build
  folder from an older Embr still works. `EMBR_ESPIDF_COMPONENTS` is only for more.
- **hal_espidf 3.0.0:** SPI drives the controller through ESP-IDF's HAL, no longer
  through `spi_master`, which can't start a transfer from an interrupt.
- **build:** FreeRTOS, CMSIS and the Pico SDK are fetched as one commit, without
  the folders Embr doesn't use: 5 MB instead of 340 MB for CMSIS.
- **hal_stm32f4 3.0.0, hal_stm32g4 3.0.0:** One implementation of GPIO, PWM,
  quadrature timers, UART and the tick for both families, with a table of what
  each has (`stm32_family.h`).
- **build (RP2350):** Embr's libraries compile the Pico SDK once, into a shared
  archive, and not once each. A build of the reference firmware compiles a third
  fewer files. Affects hal_rp2350, os_freertos, boot_port_rp2350,
  boot_port_rp2350_display, boot_app_rp2350 and board_rp2350_pico2.

### Modules

| Module | Version |
| :-- | :-- |
| `hal`, `hal_espidf`, `hal_host`, `hal_rp2350`, `hal_stm32f4`, `hal_stm32g4` | 3.0.0 |
| `board_stm32f411ce_blackpill` | 2.0.2 |
| `boot_app`, `boot_core`, `boot_port_stm32f4` | 2.0.1 |
| `boot_app_stm32f4`, `boot_contract`, `drv_backlight`, `os_espidf` | 2.0.0 |
| `boot_update` | 1.3.2 |
| `drv_serial_usb` | 1.1.1 |
| `boot_bench`, `sim_panel` | 1.1.0 |
| `board_rp2350_pico2`, `board_stm32g474ce_weact`, `boot_port_rp2350`, `lite_dwc2`, `lite_stm32f4` | 1.0.2 |
| `boot_app_rp2350`, `boot_port_rp2350_display`, `boot_port_stm32g4`, `drv_encoder`, `drv_led`, `drv_serial_uart`, `drv_st7789`, `link_pairing`, `link_serial`, `link_transport`, `lite_stm32g4`, `os_freertos`, `sim_test_support` | 1.0.1 |
| `boot_app_espidf`, `boot_app_stm32g4`, `boot_image`, `boot_port_espidf`, `boot_port_stm32f4_display`, `boot_port_stm32g4_display`, `boot_protocol`, `codec`, `drv_bme280`, `drv_spi_nor`, `link_channel`, `link_secure`, `os`, `os_hal` | 1.0.0 |

## 2.6.8 - 2026-12-26

### Fixed

- **hal_rp2350 1.0.1:** The millisecond tick keeps time. Each tick was timed from
  when the last one ran and not from when it was due, so every delay of an
  interrupt added up and the clock fell behind.
- **hal_espidf 1.0.1:** `embrHalSystemDelayMs()` waits on the clock the tick uses.
  It counted CPU cycles, which differ when the CPU's frequency changes.

## 2.6.7 - 2026-12-26

### Fixed

- **link_transport 1.0.1:** On Windows, `TcpListener` and `TcpServerTransport`
  refuse a port that another program listens on. Both could have it, and
  either got the connections.

## 2.6.6 - 2026-12-26

### Fixed

- **link_serial 1.0.1:** On Linux, closing a serial port also gives up the claim
  that keeps other programs out. It could stay when another program had the port
  open as well, and nobody could open it again.
- **link_serial 1.0.1:** The 1200-baud touch reports a port in use as busy on
  Linux, too. It said that it failed.

- **workbench:** A clang-format, clang-tidy, Doxygen or Node that is too old counts
  as missing. Ubuntu's were accepted, and then failed on the style files and docs.
  On Linux the workbench installs the versions CI uses into `.tools/`, and takes
  the Node that comes with Emscripten.
- **workbench:** `lint` works on a GCC build, which passes warning flags that clang doesn't know.
- **workbench:** `ctest` without a build says so and fails. It found no tests and
  reported success.

### Changed

- **sim_test_support 1.0.1:** `PseudoTerminal` works on Linux, so tests of serial
  code run there and aren't skipped.

## 2.6.5 - 2026-12-25

### Added

- **release:** Each release comes with a software bill of materials (SPDX 2.3).
  `embr.sbom` writes it, and products can use it to describe their own.
- **docs:** `SECURITY.md`, `CONTRIBUTING.md`, issue templates, a guide to
  handling fuzz findings, and licence declarations for every file
  ([REUSE](https://reuse.software)).

### Changed

- **build:** Fetched dependencies are pinned to commits, except the Pico SDK.
  The versions are the same.
- **ci:** GitHub Actions are pinned to commits, and workflows can only read the
  repository unless they need more.

## 2.6.4 - 2026-12-25

### Fixed

- **renode:** `EmbrPanelBridge` no longer drops a panel that connects just as
  the one before it goes away. A frame that couldn't be sent to the old
  connection closed whichever was current. In an end-to-end test this showed as
  "no longer receiving: Socket closed" and no first frame.

## 2.6.3 - 2026-12-25

### Added

- **fuzz:** Added libFuzzer build support (`cmake/EmbrFuzz.cmake`,
  `host-fuzz` CMake preset, `fuzz` / `fuzz-min` recipes in `embr.py`,
  `FuzzCorpus.*` CTest corpus replay in normal host presets, and Ubuntu
  PR/soak fuzz workflows) and implemented all 24 targets across phases 1–6
  with property oracles, shared driver fakes (`src/drv/tests/DriverFakes.h`),
  Python round-trip/header property tests in `test_boot_tools.py`, and
  committed seed corpora (`f01_boot_frame`..`f24_sealed_blocks`).

### Fixed

- **boot (`boot_core 2.0.1`, `boot_update 1.3.1`):** Going back to the version
  that was installed works after power was lost in the first moments of an
  update. On the STM32F4, the update could fail with `FINISH failed` at every
  attempt, until another version was installed or the erase was forced: the
  bootloader resumed an upload whose magic had lost some of its bits. It now
  erases first, and the host's updater starts afresh when an older bootloader
  resumes such a slot. Found by fuzzing (`f22_boot_power_cut`).
- **boot (`boot_core 2.0.1`, `boot_update 1.3.1`):** A version that used up its
  three trial starts can be installed again. If a new version was power-cycled
  three times before it confirmed itself, installing it once more reported
  success but changed nothing, and the device stayed in update mode. The
  bootloader now erases first, and the host's updater asks an older bootloader
  to. Found by fuzzing (`f22_boot_power_cut`).
- **boot (`boot_update 1.3.1`):** Updating again right after an update was cut
  off waits for the erase still running. It used to fail with "BEGIN refused".
  Status and state bytes a device sends are checked before use. Both found by
  fuzzing (`f19_update`, `f04_host_replies`).
- **link (`link_pairing 1.0.1`):** `PairingStore` skips a line of its file
  whose times the system clock can't hold, like any other damaged line. The
  conversion used to overflow, and the device loaded with a nonsense time.
- **hal, board (`hal_stm32f4 2.0.1`, `hal_stm32g4 1.0.1`,
  `board_stm32f411ce_blackpill 2.0.1`, `board_stm32g474ce_weact 1.0.1`):** The
  STM32 HAL configuration headers, `syscalls.c` and `sysmem.c` are Embr's own
  files, in place of copies of STMicroelectronics templates. The HAL's object
  code is unchanged.
- **docs:** The site includes its theme's licence, and `THIRD_PARTY_NOTICES.md`
  says what firmware takes from its toolchain. `embr.py --run notices` (in the
  gate) checks both, and that no third-party code is copied in unnoticed.

## 2.6.2 - 2026-12-24

### Fixed

- **e2e:** `PanelClient` keeps receiving across gaps of any length between
  frames. Its 5 s connect timeout also applied to every receive, so on a slow
  host (macOS CI runs the ESP32 twins at about 0.1x real time) the receive
  thread could end silently, and the test then waited on an old, usually
  black, frame until it timed out. `describe()` now says why frames stopped
  (`rx_ended`).
- **workbench:** Builds run one job per core. A bare `cmake --build
  --parallel` is `make -j` with no limit, which could run a small machine out
  of processes.

### Changed

- **ci:** macOS CI needs one runner for a pull request (was two) and two in
  turn for a full run (was seven), and its nightly run avoids the hours when GitHub's
  macOS runners run short. The build steps are composite actions
  (`.github/actions/host-build`, `.github/actions/firmware-board`).

## 2.6.1 - 2026-12-21

### Fixed

- **hal (`2.1.1`):** Avoid GCC `-Werror=tsan` on `__atomic_thread_fence()`
  in `embrHalAtomicFenceAcq()` / `embrHalAtomicFenceRel()`
  (`<embr/hal/atomic.h>`) under `-fsanitize=thread` by using
  `__atomic_signal_fence()` when `__SANITIZE_THREAD__` is enabled on GCC.

## 2.6.0 - 2026-12-21

### Added

- **hal (`2.1.0`):** Added `<embr/hal/atomic.h>` (portable GCC/Clang/MSVC
  acquire/release atomic loads, stores, `FetchOr`/`Exchange`, fences, and
  tear-resistant little-endian `embrHalAtomicReadU32Le()`) and
  `<embr/hal/mmio.h>` (`embrHalMmioCopyRead()` volatile byte copy for
  programmed flash/MMIO windows and `embrHalMmioZero32()` volatile 32-bit
  zeroing for peripheral SRAM/DPRAM).

### Fixed

- **drv / lite / hal (ISR & SMP synchronization):**
  - Replaced bare `volatile` SPSC ring-buffer indices with acquire/release
    atomics across `drv_serial_usb`, `drv_serial_uart`, `lite_dwc2`,
    `lite_stm32g4`, and `boot_port_rp2350`.
  - Replaced the one-sided task critical section on `usbEvents` in
    `drv_serial_usb` with atomic `FetchOr`/`Exchange`, preventing lost USB
    lifecycle events on dual-core ESP32-S3/P4.
  - Made USB CDC line-coding baud reads tear-resistant in `drv_serial_usb` and
    `lite_dwc2`, made `s_baud` volatile/atomic in `lite_stm32g4`, and updated
    cross-core DMA/timebase flags in `hal_espidf` (`spi.c`, `timebase.c`) and
    `hal_rp2350` (`timebase.c`, `uart.c`).
- **hal / lite / boot (register RMW masking & silicon sequencing):**
  - Masked USB IRQs around `embrLiteUsbWrite()` (`lite_stm32g4`,
    `boot_port_rp2350`), endpoint transmit/receive/stall (`hal_rp2350`), and
    `s_usbIsr()` (`boot_port_espidf`).
  - Guarded `UART->int_ena` with `portENTER_CRITICAL_SAFE` in `hal_espidf`,
    masked `USART->CR1` RMWs in `hal_stm32g4`/`hal_stm32f4`, and masked
    `uart_set_irq_enables()` in `hal_rp2350`.
  - Enabled GPIO port clocks before writing `BSRR` in `embrLitePinOutput()`
    (`lite_stm32g4`, `lite_stm32f4`); added `FLASH->ACR` latency readback
    waits in `clock.c`, SPI APB RCC readbacks and `__DSB()` before DMA start
    in `lcd.c`, `IWDG->SR` (`PVU`/`RVU`) waits in `chip.c`, `__ISB()` after
    `SCB->VTOR` in `hal_stm32*`, and `volatile` qualification on `UID_BASE`
    in `lite_stm32f4`.
  - Replaced `memset((void *)usb_dpram, ...)` with `embrHalMmioZero32()`
    (`hal_rp2350`, `boot_port_rp2350`) and non-`volatile` flash `memcpy()`
    with `embrHalMmioCopyRead()` (`boot_app`, `boot_port_stm32g4`,
    `boot_port_stm32f4`, `boot_port_rp2350`).

## 2.5.6 - 2026-12-21

### Fixed

- **lite (`stm32g4`):** Emit `__ISB()` after `FLASH->KEYR = FLASH_KEY2` in
  `flashUnlock()` (`src/lite/stm32g4/flash.c`). On Renode x86_64 with
  `EmbrStm32G4Flash.cs`'s dynamic memory-access hook, GCC previously placed
  `KEYR = KEY2` and the two 32-bit flash stores in a single TCG translation
  block; at 1 KB SoftMMU page boundaries (such as `0x0801FC00`), the first
  store missed the TLB (firing `OnMemoryAccess`) while the second hit the
  stale fast path (skipping it), causing spurious `ECC PGSERR` incomplete
  double-word errors during large uploads. Terminating the block with `__ISB()`
  ensures both stores always execute with the newly armed hook active while
  preserving 0% hook overhead during normal firmware execution.

## 2.5.5 - 2026-12-21

### Fixed

- **workbench (`test_workbench.py`):** Create a POSIX `ninja` fixture when
  mocking `IS_WINDOWS=False` in `test_multi_mcu_standard_prereqs_probe_repo_local_dirs`
  so `Workbench.Python` passes on Windows runners.

### Performance

- **renode (`stm32g4`):** Debounce disarming `cpu.SetHookAtMemoryAccess(null)`
  in `EmbrStm32G4Flash.cs` with a 200 µs virtual-time timer so 256-byte flash
  `WRITE` bursts avoid toggling the CPU memory-access hook (and flushing the
  JIT cache) on every 8-byte double-word while preserving strict 64-bit ECC
  validation and zero overhead during normal execution.
- **renode (`esp32`):** Set `emulation SetGlobalQuantum "0.00001"` in
  `embr_esp32p4.resc` (matching `embr_esp32s3.resc`) and update only the
  modified XIP slice without 64 KB allocations in `EmbrEspSpiFlash.cs`,
  cutting ESP32-P4 bootloader E2E virtual time nearly in half.

## 2.5.4 - 2026-12-21

### Fixed

- **renode (`stm32g4`):** `EmbrStm32G4Flash.cs` now attaches its CPU
  memory-access hook only while flash is unlocked (`FLASH_CR.LOCK == 0`)
  instead of permanently in its constructor, and caches its shadow copy via
  `flash.ReadBytes()` once post-boot instead of scanning all 512 KB on every
  unlock. STM32G474 Renode execution speeds up ~7× (1.0 s virtual time drops
  from ~11.7 s to ~1.6 s) while preserving strict 64-bit ECC `PROGERR`/`PGSERR`
  validation.
- **workbench:** Fixed `_install_standard_keys()` control flow where the
  Windows installer branch was attached to the `qemu_esp` check and
  cross-platform installers were duplicated; fixed `_check_esp_idf()` reading
  ESP-IDF's version from `version.cmake` / its venv instead of invoking system
  Python.

### Changed

- **workbench:** Relabeled Renode as a multi-MCU emulator across prerequisite
  checks, added Ninja discovery and installation (`find_ninja` / `ninja`),
  omitted unused `qemu_esp` from default standard prerequisites, and added
  `ninja` and `esp_idf` to `embr.py`'s prerequisite registry, status strip,
  and board preset gating.
- **docs:** Updated top-level, topic, reference, Renode, and module READMEs
  so all six supported reference boards (STM32F411CE, STM32G474CE, RP2350
  Pico 2 ARM/RISC-V, ESP32-P4-Pico, ESP32-S3 Feather) are documented as
  first-class equals.

## 2.5.3 - 2026-12-20

### Fixed

- **e2e:** A wait with a `RenodeClock` gets its whole budget in emulated time
  however slowly the host runs the machine, and gives up only when emulated
  time stops passing for `STALL_S` (60 s) of the host's. It used to stop at
  ten times the budget plus 60 s of host time, which a busy macOS runner
  emulating the 170 MHz STM32G474 exceeds. `wait_until()` and
  `PanelClient.wait_stable()` share the one budget; unit tests cover it.

## 2.5.2 - 2026-12-20

### Added

- **workbench:** `export_espidf_github_env()` writes the portable ESP-IDF's
  environment for a GitHub Actions job's later steps (its variables to
  `$GITHUB_ENV`, its own PATH entries to `$GITHUB_PATH`), without Git Bash's
  `MSYSTEM`. Embr's firmware workflow calls it, and so can a product's, in
  place of its own copy of the step.

## 2.5.1 - 2026-12-20

The reference boards share their board-support code: like boards are built
the same way from one set of sources, and CI's pico-sdk and ESP-IDF installs
work on current runners. No public header or module version changed; the
STM32 and RP2350 reference images are byte-identical.

### Changed

- **reference:** one CMake function, `embr_reference_board()`
  (`reference/common/EmbrReferenceBoard.cmake`), defines every reference
  board's `_board` and `_bsp` targets; the Black Pill, WeAct G474, Pico 2 and
  ESP packages had each written the same targets out.
- **reference:** `reference/common` (`embr::reference_common`) holds the
  flash-map checks every board ran (`EMBR_REF_CHECK_FLASH_MAP`,
  `EMBR_REF_CHECK_MAILBOX`, `EMBR_REF_CHECK_SECTOR_AT`), the sector table
  helper, the USB identity's common strings and the test signing key.
  `reference/esp_bsp` serves both ESP boards (as `pico2_bsp` serves both
  RP2350 ISAs) and replaces `esp32p4_bsp` and `esp32s3_bsp`; each board's
  directory keeps only its data and sdkconfig defaults. The Black Pill and
  WeAct G474 BSPs have the same layout; their functions are
  `embrRef<Board>Bsp()` / `embrRef<Board>BoardLayout()` (`BlackPill`,
  `WeActG474`, `Esp`). `reference/CMakeLists.txt` is the one board dispatch
  for the bootloader and test apps, reading each board's ID, slot and RAM
  from its header.
- **board (`stm32f411ce_blackpill`, `stm32g474ce_weact`):** the fault
  handlers, newlib system calls and heap, and the build are shared in
  `src/board/stm32_common`; each board keeps its clock tree and its fault
  hook setter.
- **renode:** `EmbrEspRtc.cs` (`EmbrEspRtcDomain`) is the reset cause, chip
  reset, core stall and RTC watchdog the ESP32-P4 LP domain and the ESP32-S3
  RTC_CNTL each implemented; `embr_esp_models.resc` loads the models both
  ESP twins use, and `embr_usb_host.resc` the emulated computer every
  `*_usb.resc` set up itself.
- **workbench, ci:** `python/embr/reference_boards.py` is the one table of
  reference boards and their presets, used by `embr.py`, the Renode boot
  suite and the firmware workflow.
- **build:** `CMakePresets.json` builds every preset from hidden presets for
  its build type, target and board; every preset resolves as before.

### Fixed

- **cmake (`espidf`):** the ESP-IDF build drops `MSYSTEM` from its
  environment, so ESP-IDF's Python checks run under Git Bash on Windows.
- **ci:** the picotool CI step records picotool's absolute path (the image
  check runs from `python/`).
- **cmake (`rp2350`):** fetch pico-sdk 2.2.0 (was 2.1.1). 2.1.1's `pioasm`
  host tool does not build with GCC 15 (missing `<cstdint>`), the compiler
  on current Ubuntu and Windows runners.
- **reference (`rp2350`):** the bootloader and test apps no longer add their
  own `.bin` rule: pico-sdk 2.2.0's `pico_add_extra_outputs` writes the same
  file, which Ninja refuses as two rules for one output.
- **boot (tests):** `PowerCutTest`'s parameter-name generator no longer
  shadows gtest's `info` (`-Wshadow` with GCC 15).
- **workbench:** the portable ESP-IDF install runs `idf_tools.py install` and
  `install-python-env` directly, without Git Bash's `MSYSTEM`. `install.bat`
  refuses an MSYS shell yet exits 0, so on Windows runners the install
  silently did nothing.
- **workbench:** the portable picotool build clones picotool and pico-sdk at
  the SDK version the firmware builds use (picotool needs `PICO_SDK_PATH`);
  it built picotool's `master` with no SDK, which always failed.
- **renode:** the boot E2E's `wait_info` retries when an `info` query times
  out across a reset, instead of failing the run (E7's hang app on a slow
  host).
- **ci:** the ESP-IDF export step runs `idf_tools.py` without `MSYSTEM`,
  prints its output when it fails, and matches its PATH entries with
  normalised paths (Windows).

## 2.5.0 - 2026-12-20

The ESP32-S3 twin gained the panel peripherals a product's front panel
needs, updates on it run several times faster, and CI builds and
boot-tests every reference board.

### Added

- **ci:** `_reusable-firmware.yml` and `_reusable-renode.yml` take a
  `board` input. `ci-ubuntu.yml` builds and boot-tests all six reference
  boards; `ci-macos.yml` and `ci-windows.yml` build the Black Pill on pull
  requests and the full matrix on `main`, on a nightly schedule and on
  demand. ESP-IDF is installed and cached for the ESP boards.
- **boot (tools):** `python3 -m embr.boot.validate_images` checks a build's
  images with the vendor tools (`picotool info` on the RP2350, `esptool
  image_info` and the partition table on the ESP32-P4 / S3), including the
  RP2350 ISA and the ESP chip id; CI runs it on every variant.
- **reference:** every board's `board.c` checks its flash map at compile
  time (`_Static_assert`): slot bounds, the app header offset, the info page
  and mailbox placement, sector or page alignment, and on the ESP boards
  64 KB MMU alignment.
- **renode (`esp32s3`):** the ESP32-S3 twin's panel peripherals, replacing
  storage blocks in `renode/boards/esp32s3_feather.repl`: interrupt-driven
  UART0 (source 27), GPIO with the GPIO matrix and IO_MUX (strap `0x8`,
  GPIO0's BOOT pull-up), LEDC (with the `+0xF00` duty mirror), PCNT, GPSPI2
  and GDMA (five channel pairs), so a product's front panel runs on the S3
  as it does on the ESP32-P4. `EmbrEspUart`, `EmbrEspP4Gpio`, `EmbrEspLedc`,
  `EmbrEspPcnt` and `EmbrEspGdma` take an S3 layout switch (`s3: true`);
  `EmbrEspIoMux` forwards IO_MUX to the GPIO twin. `esp32s3_regs.resc` is
  regenerated from the new `ESP32S3_BLOCKS`.

### Fixed

- **renode (`esp32s3`):** updates over USB on the S3 twin ran up to 30x
  slower after an app was installed. `EmbrXtensaEri` hooks every RER / WER
  encoding in every flash image, and the installed app's false sites landed
  in the factory app's spin loops at the same addresses. A hook whose code
  is not RER / WER now disarms itself, and the APP core's release (the app's
  start) re-arms them. The twin also runs a 10 us quantum (Renode's default
  is 100 us), because ESP-IDF's flash operations make one core spin on the
  other over IPC. A 175 KB install now takes 45 s host time (was 202 s), and
  an upgrade 43 s (was more than 20 min).

## 2.4.0 - 2026-12-20

Added the ESP32-S3 (`esp32s3_feather`, the Adafruit ESP32-S3 Feather, Xtensa
dual-core) as an Embr Boot reference board, and a Renode twin that runs the
chip's real mask ROM on Renode's Xtensa core.

### Added

- **reference (`esp32s3_feather`):** the reference bootloader, update-mode
  `factory` app and test apps on the ESP32-S3 Feather (board ID
  `0xE5325301`, 4 MB flash, ESP-IDF's bootloader at offset `0x0`), with the
  `firmware-esp32s3-debug` / `-release` presets; `python3 embr.py` lists the
  ESP32-P4 and ESP32-S3 boards and presets.
- **renode (`esp32s3`):** ESP32-S3 digital twin (`renode/embr_esp32s3.resc`,
  `renode/boards/esp32s3_feather.repl`, `renode/embr_esp32s3_usb.resc`) that
  runs the chip's real mask ROM, the ESP-IDF v5.4.5 2nd-stage bootloader with
  Embr Boot, and the dual-core FreeRTOS app; boot E2E E1-E9 pass on it
  (`python3 -m embr.renode.boot_e2e --board esp32s3_feather`).
  `EmbrXtensaEri.cs` emulates RER/WER, which Renode's Xtensa core does not
  implement; `EmbrEspS3.cs` models RTC_CNTL, the analog I2C host and SYSTEM.
  `python3 -m embr.renode.esp_rom --chip esp32s3` fetches the ROM from pinned
  Espressif releases; `esp_regs --chip esp32s3` generates the status bits.
- **renode:** `EMBR_BOOT_E2E_DATA_PORT` / `EMBR_BOOT_E2E_CMD_PORT` move the
  boot E2E's USB sockets, so that two runs can share a machine.

### Changed

- **renode (`esp`):** `EmbrEspSpiFlash` takes the SPI0/SPI1 offsets and the
  MMU format (the S3's table at `0x600C5000`, `EmbrEspMmuTable`), and joins
  an address phase that continues into the data phase (ESP-IDF's ESP32-S3
  erase); `EmbrEspIntMatrix` can drive Xtensa interrupt numbers.
- **cmake:** `EmbrEspIdf.cmake` applies ESP-IDF's global compile definitions
  (`ESP_PLATFORM`) to Embr targets; the Xtensa FreeRTOS port needs them.

### Fixed

- **renode (`esp32p4`):** UART0 is `EmbrEspUart` (`renode/models/EmbrEspUart.cs`),
  wired to the interrupt matrix (`ETS_UART0_INTR_SOURCE`): Renode's built-in
  `ESP32_UART` raised no RX or TX-empty interrupts and reported no RX FIFO
  count, so `embr::hal_espidf`'s interrupt-driven UART sent and received
  nothing on the twin.
- **renode (`esp32p4`):** the LEDC twin's duty mirror (+0xF00) and
  `GetDutyPercent` round to the nearest percent: LEDC duty steps are powers
  of two, so a whole percentage set through `embr::hal_espidf` read one low.

## 2.3.0 - 2026-12-20

Added ESP-IDF support and the ESP32-P4 (`esp32p4_pico`, RISC-V dual-core)
across the HAL, the OS interface on ESP-IDF's FreeRTOS, Embr Boot (the boot
decision inside ESP-IDF's 2nd-stage bootloader, update mode from the
`factory` app), esptool flashing, and a Renode twin that runs the chip's
real mask ROM.

### Added

- **hal (`espidf`):** `embr::hal_espidf 1.0.0`, the HAL on ESP-IDF v5.4
  drivers for the ESP32-P4 and ESP32-S3: GPIO, LEDC PWM, PCNT quadrature
  timers, SPI master with GDMA TX, UART, an `esp_timer` timebase, and the DWC2
  USB OTG device controller through `embr::lite_dwc2`.
- **renode (`esp32p4`):** ESP32-P4 (rev v3.x) digital twin
  (`renode/embr_esp32p4.resc`, `renode/boards/esp32p4_pico.repl`) that runs
  the chip's real ECO5 mask ROM, the ESP-IDF v5.4.5 2nd-stage bootloader, and
  a dual-core FreeRTOS app. `python3 -m embr.renode.esp_rom` fetches the ROM
  from pinned Espressif releases (SHA-256 checked; not redistributed);
  `python3 -m embr.renode.esp_regs` generates the status-bit behaviour from
  ESP-IDF register headers.
- **boot (`espidf`):** Embr Boot on ESP-IDF. `embr::boot_port_espidf 1.0.0`
  runs the boot decision inside ESP-IDF's 2nd-stage bootloader (a
  replacement `main` component, `src/boot/port/espidf/idf`), hands the
  mailbox and decision to the app in RTC memory, and serves update mode from
  the `factory` app (USB CDC on the DWC2 OTG core through `embr::lite_dwc2`).
  `embr::boot_app_espidf 1.0.0` is the app's side, with panics recorded in
  the mailbox. Layout addresses are flash offsets.
- **reference (`esp32p4_pico`):** the ESP32-P4 reference board (board ID
  `0xE5329401`, 16 MB flash map in `reference/esp32p4_bsp`), its update-mode
  app and test apps, and a merged flash image
  (`embr_reference_bootloader-full.bin`); `renode/embr_esp32p4_usb.resc` and
  the `esp32p4_pico` boot E2E profile.
- **tools (ESP32):** `embr.boot.full_image` writes a raw `.bin` (the
  package overlaid on the merged flash image) and
  `embr.boot.install_bootloader --mcu esp32p4|esp32s3` installs it with
  esptool through the mask ROM's download mode.
- **os (`espidf`):** `embr::os_espidf 1.0.0`, the OS interface on ESP-IDF's
  FreeRTOS (SMP): spinlock critical sections, stacks in words, `heap_caps`
  heap figures.

### Fixed

- **lite_dwc2 1.0.1:** a high-speed core behind an external (UTMI/ULPI) PHY
  now runs at full speed (`DCFG.DSPD` = 1) like every other configuration,
  instead of negotiating high speed the stack does not support.

## 2.2.0 - 2026-12-19

Added full Raspberry Pi Pico 2 / RP2350 support (`rp2350_pico2` for both
ARM Cortex-M33 Secure and Hazard3 RISC-V `rv32imac` architectures) across the
HAL, FreeRTOS port, board support, Embr Boot bootloader and app ports, Python
UF2/image tooling, and Renode digital twins.

### Added

- **hal & os & board (`rp2350`):** `embr::hal_rp2350 1.0.0` (`pico-sdk` 2.1.1
  via `FetchContent`, 150 MHz system clock, GPIO, PWM, PIO quadrature encoders,
  SPI with DMA, UART, USB PCD), `embr::os_freertos 1.0.0` FreeRTOS port
  extensions for RP2350 ARM Cortex-M33 and Hazard3 RISC-V (`FreeRTOS-Kernel`
  V11.3.3 via `FetchContent`), and `embr::board_rp2350_pico2 1.0.0`.
- **boot (`rp2350`):** `embr::boot_port_rp2350 1.0.0` (4 KB flash sector erase,
  256-byte page program, dedicated state sector at `0x10010000`, SRAM mailbox at
  `0x20081FC0`, RP2350 USB CDC-ACM device + DPRAM, ARM Cortex-M33 and RISC-V
  `PICOBIN` app entry), `embr::boot_port_rp2350_display 1.0.0`,
  `embr::boot_app_rp2350 1.0.0`, Pico 2 reference BSP
  (`EMBR_REF_BOARD=rp2350_pico2`, ARM `BOARD_ID = 0x23500E01`, RISC-V
  `BOARD_ID = 0x23500E02`, slot `0x10011000`, load address `0x10011200`),
  `python/embr/boot/uf2.py` + `full_image.py` + `--mcu rp2350` in
  `python/embr/boot/install_bootloader.py` with unit tests.
- **presets & workbench:** `firmware-pico2-arm-{debug,release}` and
  `firmware-pico2-riscv-{debug,release}` CMake presets (`FetchContent` RISC-V
  toolchain `xpack-riscv-none-elf-gcc` when needed), and `rp2350_pico2_arm` /
  `rp2350_pico2_riscv` board registration in `embr.py` and
  `python/embr/renode/boot_e2e.py`.
- **renode:** `renode/boards/rp2350_pico2_{common,arm,riscv}.repl`,
  `renode/embr_rp2350_{arm,arm_usb,riscv,riscv_usb}.resc`,
  `renode/models/EmbrRp2350Flash.cs` (4 MB QSPI XIP flash, SRAM-caller check,
  QMI/BootROM/SoC peripheral twin, Cortex-M33 coprocessor and Hazard3 IRQ CSR
  support), `renode/models/EmbrRp2350Usb.cs` (`usbctrl_hw` + 4 KB
  `usbctrl_dpram` over `EmbrUsbHostServer.cs`), and
  `renode/models/EmbrRp2350PioEncoder.cs` (PIO0 RX FIFO encoder twin).

### Fixed

- **hal (`rp2350`):** GPIO goes through SIO's registers on both ISAs
  (`PICO_USE_GPIO_COPROCESSOR=0`, option `EMBR_RP2350_GPIO_COPROCESSOR`): the
  Cortex-M33 GPIO coprocessor has no Hazard3 counterpart and no Renode model.
  The USB PCD splits IN transfers over 64 bytes into max-packet chunks.
- **os_freertos (`RP2350_RISC-V`):** the tick switches context. The community
  port's single-core tick handler discards `xTaskIncrementTick()`'s result,
  so a task a tick wakes never ran; `rp2350_riscv_tick.c` replaces the port's
  weak `vPortSetupTimerInterrupt()`.
- **boot (`rp2350`):** an app's watchdog feeds reload the bootloader's full
  timeout. pico-sdk's `watchdog_update()` reloads what `watchdog_enable()`
  computed in the same image, so the app fed a zero period; the bootloader now
  leaves its timeout in watchdog scratch 1-2 and `embr::boot_app_rp2350` arms
  with it.
- **renode (`rp2350`):** the DMA twin follows the datasheet's channel alias
  map and RP2350 `CTRL` bits (`INCR_WRITE` bit 6, `IRQ_QUIET`); the SIO
  machine timer honours `MTIME_CTRL.EN` and `FULLSPEED` (clk_sys, not 1 MHz);
  the Cortex-M33 coprocessor trap uses the faulting code's stack (PSP in
  tasks); Hazard3 IRQ-array CSR traps are emulated at trap entry, which a
  late-added vector hook missed; and Hazard3 `h3.bextmi` (pico-sdk's
  soft-float) is a native custom instruction.

## 2.1.0 - 2026-12-19

Added full STM32G474CEU6 (`stm32g474ce_weact`, 170 MHz Cortex-M4F, strict
64-bit dual-bank flash, RM0440 `USB_FS` + PMA SRAM) firmware backends, board
support, bootloader ports, Renode digital twins, and tooling parity alongside
the existing STM32F411CE backend.

### Added

- **hal & board (`stm32g4`):** `embr::hal_stm32g4 1.0.0` (170 MHz PLL in Range 1
  Boost mode, 4 wait states, HSI48 + CRS for USB, GPIO, PWM on `TIM2_CH2`,
  quadrature encoders on `TIM3`/`TIM4`, `SPI1` with `DMAMUX1`, `USART1`,
  `HAL_PCD` `USB_FS` + PMA) and `embr::board_stm32g474ce_weact 1.0.0`.
- **lite (`stm32g4`):** `embr::lite_stm32g4 1.0.0` bare-metal register-level
  flash (`256 x 2 KB` dual-bank pages with `BKER` + 7-bit `PNB`, strict 64-bit
  double-word writes), `IWDG`, `CRC`, `PC13` button, clock, chip UID/reset
  causes/option bytes (`BOR_LEV >= 3`, `WRP1AR`), and RM0440 §48 `USB_FS` CDC
  over 1 KB PMA SRAM (`USB_BCDR_DPPU`).
- **boot (`stm32g4`):** `embr::boot_port_stm32g4 1.0.0`,
  `embr::boot_port_stm32g4_display 1.0.0`, `embr::boot_app_stm32g4 1.0.0` (8-byte
  double-word confirm writes), WeAct G474 reference BSP
  (`EMBR_REF_BOARD=stm32g474ce_weact`, `BOARD_ID = 0x04740E01`, slot
  `0x0800C000`, `stateWordStride = 8`), and `--mcu stm32g4` in
  `python/embr/boot/install_bootloader.py` with unit tests.
- **presets & workbench:** `firmware-g474-debug` and `firmware-g474-release`
  CMake presets and `stm32g474ce_weact` board registration in `embr.py` and
  `python/embr/renode/boot_e2e.py`.
- **renode:** `renode/boards/stm32g474ce_weact.repl`, `renode/embr_stm32g474.resc`,
  `renode/embr_stm32g474_usb.resc`, `renode/models/EmbrStm32G4Flash.cs`
  (dual-bank pages + strict 64-bit ECC `PROGERR`/`PGSERR` validation), and
  `renode/models/EmbrStm32UsbFs.cs` (`USB_FS` + 1 KB PMA SRAM over
  `EmbrUsbHostServer.cs`).

## 2.0.0 - 2026-12-19

Platform-neutral `embr::hal 2.0.0` and geometry-agnostic `embr::boot_* 2.0.0`
contracts for multi-MCU targets (4-byte, 8-byte strict ECC, and 256-byte QSPI
with dedicated state sectors), shared Synopsys DWC2 driver (`embr::lite_dwc2`),
shared Renode USB host server (`EmbrUsbHostServer.cs`), modular CMake toolchain
dispatch, and `--board` support in `embr.workbench`.

### Changed

- **hal:** `embrHalClockConfig_t` is now platform-neutral (`sysClkHz` +
  `pBackendConfig`), with `embrHalStm32ClockConfig_t` moved to
  `<embr/hal/stm32f4/clock.h>`; added `EMBR_HAL_GPIO_PORT_FLAT`,
  `EMBR_HAL_SPI_0`, `EMBR_HAL_UART_0`, `EMBR_HAL_USB_FS_PMA`,
  `EMBR_HAL_USB_RP2350`, and `EMBR_HAL_USB_OTG_HS_FS`; expanded
  opaque storage sizes for multi-MCU backends (`hal 2.0.0`, `hal_host 2.0.0`,
  `hal_stm32f4 2.0.0`, `board_stm32f411ce_blackpill 2.0.0`).
- **boot:** parameterized slot state indexing by `stateWordStride`
  (`embrBootSlotStateOffset()` in `boot_contract 2.0.0`), flash programming by
  `programGranuleBytes` and `bStrictEcc`, target entry validation by
  `embrBootArch_t`, and `embrBootHal_t` (`flashProgram`,
  `flashEraseStart(void*, uint32_t)`) in `boot_core 2.0.0` and
  `boot_port_stm32f4 2.0.0`; updated `embrBootAppPort_t` and
  `embrBootAppConfig_t` (`pfnProgram`, `pfnRead`, `pfnOnConfirm`,
  `stateAddress`, `stateWordStride`, `programGranuleBytes`) in `boot_app 2.0.0`
  and `boot_app_stm32f4 2.0.0`.
- **lite:** refactored `lite_stm32f4` USB CDC onto `embr::lite_dwc2`.

### Added

- **lite_dwc2:** shared register-level Synopsys DWC2 USB OTG device driver
  (`embrHalUsbPcdOps_t` adapter + minimal CDC-ACM transport) with host unit
  tests (`1.0.0`).
- **cmake / renode / python:** modular `EmbrFirmwareTarget.cmake` /
  `EmbrRiscvToolchain.cmake` / `EmbrPicoSdk.cmake` / `EmbrEspIdf.cmake`,
  `EmbrUsbHostServer.cs`, `embr.workbench` `--board` switching and prereq
  installers, and `PowerCutTest` parameterized across 4 B, 8 B strict ECC, and
  256 B QSPI flash geometries.

| Module | Version |
| :-- | :-- |
| `hal`, `hal_host`, `hal_stm32f4` | 2.0.0 |
| `board_stm32f411ce_blackpill` | 2.0.0 |
| `boot_contract`, `boot_core`, `boot_app`, `boot_app_stm32f4`, `boot_port_stm32f4` | 2.0.0 |
| `boot_update` | 1.3.0 |
| `sim_panel`, `boot_bench`, `drv_serial_usb` | 1.1.0 |
| `lite_stm32f4` | 1.0.2 |
| `lite_dwc2` | 1.0.0 |
| Every other module | 1.0.0 |

## 1.9.0 - 2026-12-17

Reusable Python workbench framework in `embr.workbench` (`WorkbenchConfig`,
`PrereqRegistry`, `WorkbenchItem`, `WorkbenchApp`, and composable `cmake` /
`quality` recipe packs): `embr.py` dogfoods it directly, and Embr-based
products plug their own presets, prerequisites, and recipes into the shared
TUI + CLI shell.

### Added

- **python:** `embr.workbench.config` (`WorkbenchConfig`),
  `embr.workbench.prereqs` (`PrereqRegistry`, `PrereqSpec`, standard Embr
  toolchain checks and batched cross-platform installers),
  `embr.workbench.recipes` (`WorkbenchItem`, `PresetSpec`, `status_pill()`,
  `interactive_build_checklist()`, `run_gate()`), `embr.workbench.packs`
  (`cmake` and `quality` recipe packs), and `embr.workbench.app`
  (`WorkbenchApp` with scrollable TUI, on-demand build/install remediation,
  plain-text fallback, and standard CLI), with unit tests in `Workbench.Python`.

| Module | Version |
| :-- | :-- |
| `boot_update` | 1.3.0 |
| `sim_panel` | 1.1.0 |
| `boot_bench` | 1.1.0 |
| `link_channel`, `link_pairing`, `link_secure` | 1.0.0 |
| `link_transport`, `link_serial` | 1.0.0 |
| `boot_app`, `boot_app_stm32f4` | 1.0.0 |
| `board_stm32f411ce_blackpill` | 1.2.0 |
| `drv_serial_usb` | 1.1.0 |
| `hal_stm32f4` | 1.1.0 |
| `lite_stm32f4` | 1.0.1 |
| Every other module | 1.0.0 |

## 1.8.0 - 2026-12-16

End-to-end host device updater in `embr::boot_update` and reusable SWD
full-image / bootloader-install tools in `embr.boot`: products pass their USB
serial prefixes and flash layout instead of owning update orchestration or
OpenOCD scripts.

### Added

- **boot_update:** `DeviceUpdater`, `DeviceUpdaterConfig`,
  `DeviceSerialIdentity`, `DeviceUpdateStage`, `DeviceUpdateProgress` and
  `DeviceUpdateResult` (`DeviceUpdater.h`): touches the app port at 1200 baud,
  matches the bootloader port by shared chip UID, runs `Updater`, and waits for
  the app port to return, plus `findDevicePort()` for port discovery.
- **python:** `embr.boot.full_image` (`FlashLayout`, `segments()`,
  `to_intel_hex()`, `make_full_hex()`, `parse_cmake_hex_vars()`, CLI) and
  `embr.boot.install_bootloader` (`openocd_script()`, `openocd_command()`,
  `program_options()`, CLI) with unit tests in `BootTools.Python`.

| Module | Version |
| :-- | :-- |
| `boot_update` | 1.3.0 |
| `sim_panel` | 1.1.0 |
| `boot_bench` | 1.1.0 |
| `link_channel`, `link_pairing`, `link_secure` | 1.0.0 |
| `link_transport`, `link_serial` | 1.0.0 |
| `boot_app`, `boot_app_stm32f4` | 1.0.0 |
| `board_stm32f411ce_blackpill` | 1.2.0 |
| `drv_serial_usb` | 1.1.0 |
| `hal_stm32f4` | 1.1.0 |
| `lite_stm32f4` | 1.0.1 |
| Every other module | 1.0.0 |

## 1.7.0 - 2026-12-16

Toolkit-free front-panel layout, multi-knob input, CLI scripting and firmware
bench sidebar in `embr::sim_panel` and `embr::boot_bench`: products keep only
their panel configuration and window drawing.

### Added

- **sim_panel:** `computePanelLayout()` (`PanelLayout.h`), `KnobController` and
  `KnobWidget` (`KnobController.h`, supporting any number of knobs with
  per-knob wheel/drag polarity and timed long-press holds), `PanelCli.h`
  (`parsePanelSimOptions()`, `parsePortArg()`, `parseTimedArg()`,
  `takeDueSteps()`, `wrapPanelText()`), and `RenodeBridgeClient::sendCommands()`.
- **boot_bench:** `BenchSidebar` and `sidebarActionFromName()`
  (`BenchSidebar.h`), and drop-in `BenchHost` (`BenchHost.h`) wiring
  `UsbHostLink`, `FirmwareBench`, `BenchSidebar` and timed reset-button holds
  together with customizable labels (`BenchSidebarLabels`).
- **docs:** `docs/topics/digital_twins.md` documenting the 1:1 mapping between
  `embr::drv_*` firmware drivers, `renode/models/` digital twins, and
  `embr::sim_panel` / `embr::boot_bench` host simulator drop-ins.

| Module | Version |
| :-- | :-- |
| `sim_panel` | 1.1.0 |
| `boot_bench` | 1.1.0 |
| `boot_update` | 1.2.0 |
| `link_channel`, `link_pairing`, `link_secure` | 1.0.0 |
| `link_transport`, `link_serial` | 1.0.0 |
| `boot_app`, `boot_app_stm32f4` | 1.0.0 |
| `board_stm32f411ce_blackpill` | 1.2.0 |
| `drv_serial_usb` | 1.1.0 |
| `hal_stm32f4` | 1.1.0 |
| `lite_stm32f4` | 1.0.1 |
| Every other module | 1.0.0 |

## 1.6.0 - 2026-12-16

Firmware release catalog in `embr::boot_update`: discover published
`<product>-firmware-<version>-<board>.embr` packages from a host-agnostic
release list (or GitHub Releases via the built-in adapter), filter them by
board, and verify downloads against `SHA256SUMS`.

### Added

- **boot_update:** `ReleaseCatalog` (`ReleaseCatalog.h`), with host-agnostic
  `ReleaseEntry` / `ReleaseAsset` / `FirmwareRelease` types, a small JSON
  release list parser (`parseReleaseListJson()` / `parseReleaseList()`), a
  GitHub Releases adapter (`parseGitHubReleasesJson()` /
  `parseGitHubReleases()`), board filtering (`filterForBoard()`), packed
  version parsing (`parseVersionCode()`), and `SHA256SUMS` lookup and download
  verification (`checksumFor()`, `verifyDownload()` on `embr::link::Sha256`).

| Module | Version |
| :-- | :-- |
| `boot_update` | 1.2.0 |
| `link_channel`, `link_pairing`, `link_secure` | 1.0.0 |
| `link_transport`, `link_serial` | 1.0.0 |
| `boot_app`, `boot_app_stm32f4` | 1.0.0 |
| `board_stm32f411ce_blackpill` | 1.2.0 |
| `drv_serial_usb` | 1.1.0 |
| `hal_stm32f4` | 1.1.0 |
| `lite_stm32f4` | 1.0.1 |
| Every other module | 1.0.0 |

## 1.5.0 - 2026-12-16

Embr Link's secure channel and pairing: an encrypted channel for a host's
network clients (browser included), pairing codes and access tokens, and
the channel's transports. A product names its own protocol and files, so
two products never accept each other's clients.

### Added

- **link:** `embr::link_channel` (C11, host and WebAssembly): the encrypted
  channel (X25519, XChaCha20-Poly1305, BLAKE2b on Monocypher). The product
  names its protocol with an `embrLinkChannelIdentity_t` (the magic its
  hellos start with and a label mixed into the keys). It is the one Embr
  Link module an Emscripten build gets.
- **link:** `embr::link_pairing`: `PairingStore` (six-digit pairing codes,
  paired clients, access tokens kept as SHA-256 hashes), `HostKey` (the
  host's long-term key), `Sha256`, `Hex` and `SecureRandom`. Each file
  starts with a tag the product passes in.
- **link:** `embr::link_secure`: `SecureHostTransport` (the host's end;
  plain clients allowed unless encryption is required) and
  `SecureClientTransport` (a client's end, pinning the host key's
  fingerprint), around any `ITransport`.

| Module | Version |
| :-- | :-- |
| `link_channel`, `link_pairing`, `link_secure` | 1.0.0 (new) |
| `link_transport`, `link_serial` | 1.0.0 |
| `boot_update` | 1.1.0 |
| `boot_app`, `boot_app_stm32f4` | 1.0.0 |
| `board_stm32f411ce_blackpill` | 1.2.0 |
| `drv_serial_usb` | 1.1.0 |
| `hal_stm32f4` | 1.1.0 |
| `lite_stm32f4` | 1.0.1 |
| Every other module | 1.0.0 |

## 1.4.0 - 2026-12-16

Embr Link: the host byte streams VMX Deck's host programs use, now
reusable, and Embr Boot's updater on them.

### Added

- **link:** `embr::link_transport`: `ITransport`, TCP on Standalone Asio
  (`TcpClientTransport`, `TcpServerTransport`, and `TcpListener`, which hands
  out one transport per client) and `InMemoryTransport`, a connected pair
  for tests.
- **link:** `embr::link_serial`: serial ports listed with their USB strings
  (macOS, Windows, Linux), picked by a product's USB identity
  (`SerialMatchCriteria`), watched as they come and go
  (`SerialPortWatcher`), `SerialTransport`, and the 1200-baud touch
  (`touchSerialPort()`). Both modules build with the new `EMBR_WITH_LINK`
  option, or with `EMBR_WITH_BOOT`.
- **boot:** `LinkByteTransport`: the updater's `ByteTransport` over any Embr
  Link transport.
- **boot:** `embr_boot_tool` finds a device by its USB identity
  (`--usb-manufacturer`, `--usb-product`, `--usb-serial-prefix`) when
  `--port` isn't given, waiting `--open-wait-ms` for it to appear; it prints
  the port it found.

### Changed

- **boot:** `StreamTransport` and `touch1200()` run on Embr Link. A serial
  port is claimed for the process while open, so the updater refuses a port
  another host program holds, with a clear message (H-16).

| Module | Version |
| :-- | :-- |
| `link_transport`, `link_serial` | 1.0.0 (new) |
| `boot_update` | 1.1.0 |
| `boot_app`, `boot_app_stm32f4` | 1.0.0 |
| `board_stm32f411ce_blackpill` | 1.2.0 |
| `drv_serial_usb` | 1.1.0 |
| `hal_stm32f4` | 1.1.0 |
| `lite_stm32f4` | 1.0.1 |
| Every other module | 1.0.0 |

## 1.3.0 - 2026-12-15

Test and CI tooling that holds up on slow CI runners. No module changed.

### Added

- **e2e:** `RenodeClock` reads Renode's emulated time through its console
  monitor; `speed()` says how fast the host ran the machine (CI runners
  manage about a third of real time), for a suite's log. `wait_until()` and
  `PanelClient` can also budget their waits in emulated time, with a cap in
  the host's; each reading pauses the machine briefly, so they read it at
  most once a second. `Processes.tap()` keeps the clock's answers out of the
  Renode log.
- **e2e:** `PanelClient.wait_stable()` waits until a part of the frame (a
  header, a row) is new and has held for a quiet time: the bridge can send a
  frame halfway through a redraw. `wait_for()` and `wait_stable()` print
  the panel's last state on a timeout, and the boot e2e ends with Renode's
  time-source report (how fast the host ran the emulator).
- **workbench:** `EMBR_CLANG_FORMAT` and `EMBR_CLANG_TIDY` name the exact
  binaries `format` and `lint` use, so a local run can match CI's versions.
- **CI:** `rerun-unacquired.yml` reruns a CI run, at most twice, when GitHub
  never gave one of its jobs a runner (its macOS arm64 runners ran short).

### Changed

- **Build:** Clang builds add `-Wimplicit-int-conversion`, the closest check
  to MSVC's C4244 (a conversion that can lose data), which fails CI's
  Windows builds; Embr's own sources already pass it.
- **workbench:** `--run gate` runs every versioning check (the API diff and
  the minimum builds as well as `@since`), not only `@since`.

### Fixed

- **Renode models:** `EmbrPanelBridge` sends a frame when only the LED
  changed; before, the panel saw the change only at the next redraw.
- **CI:** on Windows, the MSVC step reversed `PATH`, so a bash step could
  start the WSL launcher instead of Git's bash. It now adds only vcvars' new
  directories, and a guard step fails the job if `bash` is the launcher.
  `apt-get update` no longer fails a job when a third-party package source
  in the image is down.

| Module | Version |
| :-- | :-- |
| `boot_app`, `boot_app_stm32f4` | 1.0.0 |
| `board_stm32f411ce_blackpill` | 1.2.0 |
| `drv_serial_usb` | 1.1.0 |
| `hal_stm32f4` | 1.1.0 |
| `lite_stm32f4` | 1.0.1 |
| Every other module | 1.0.0 |

## 1.2.1 - 2026-12-14

A fix to the lite USB driver's 1200-baud touch.

### Fixed

- **lite_stm32f4:** `embrLiteUsbTakeTouch()` could lose a touch that
  arrived while it ran: the USB interrupt could set the flag between its
  read and its clear. The app then never reset into update mode. It now
  reads and clears the flag with interrupts masked. This was the flaky "no
  response to command 1" in the Renode bootloader e2e.

| Module | Version |
| :-- | :-- |
| `boot_app`, `boot_app_stm32f4` | 1.0.0 |
| `board_stm32f411ce_blackpill` | 1.2.0 |
| `drv_serial_usb` | 1.1.0 |
| `hal_stm32f4` | 1.1.0 |
| `lite_stm32f4` | 1.0.1 |
| Every other module | 1.0.0 |

## 1.2.0 - 2026-12-14

The app's side of the Embr Boot contract, so an app the bootloader starts can
keep its watchdog fed, confirm itself, report crashes and ask for update
mode.

### Added

- **boot_app** (new, 1.0.0): `embr::boot_app`, platform-free. It detects
  whether the app runs from the slot under a valid bootloader (otherwise
  every call is a no-op). It feeds the watchdog only once every task has
  checked in, confirms the image, clears the crash count, records a fault
  and resets, asks for update mode (the 1200-baud touch), and reads the
  bootloader's info block and the reset cause. Host tests A01-A14.
- **boot_app_stm32f4** (new, 1.0.0): its STM32F4 port, on the lite HAL's
  register code.
- **board_stm32f411ce_blackpill:** `embrBoardBlackPillSetFaultHook()`: the
  fault handlers call the hook with the fault status (`CFSR`) before they
  stop.
- **drv_serial_usb:** `embrDrvSerialUsbLineCodingBaud()`, the host's
  line-coding baud rate, to recognize the 1200-baud touch.

| Module | Version |
| :-- | :-- |
| `boot_app`, `boot_app_stm32f4` | 1.0.0 (new) |
| `board_stm32f411ce_blackpill` | 1.2.0 |
| `drv_serial_usb` | 1.1.0 |
| `hal_stm32f4` | 1.1.0 |
| Every other module | 1.0.0 |

## 1.1.0 - 2026-12-13

Apps for the Embr Boot app slot: the build helpers to link and package them,
and a boot e2e suite a product can run on its own board.

### Added

- **boot:** `cmake/EmbrBootApp.cmake`: `embr_boot_app_link()` links an app
  into the app slot (a generated linker script: the body 0x200 into the
  slot, the mailbox in the top 64 bytes of RAM), and
  `embr_boot_app_package()` packs it into a `.embr` with `embr_boot_tool`.
  The reference test apps now link this way.
- **board_stm32f411ce_blackpill:** an executable that sets
  `EMBR_OWN_LINKER_SCRIPT` (as `embr_boot_app_link()` does) doesn't get
  stm32-cmake's default linker script.
- **hal_stm32f4:** `embrHalSystemInit()` points `VTOR` at the executable's
  own vector table, so the same code runs from the start of flash or from
  the app slot.
- **Python:** `embr.renode.boot_e2e.run()` runs the boot scenarios (E1-E9)
  on any board, described by a `BootBoard`, and then a product's own.

### Fixed

- **Versioning:** `api_diff.py` found no API in the last release on Linux
  (Doxygen records paths there relative to the release's export), so it
  took every symbol for new.

| Module | Version |
| :-- | :-- |
| `board_stm32f411ce_blackpill` | 1.1.0 |
| `hal_stm32f4` | 1.1.0 |
| Every other module | 1.0.0 |

## 1.0.0 - 2026-12-13

The first release: the firmware modules, Embr Boot, the Renode models, the
panel simulator's engine and the Python tooling, moved from
[vmx-deck](https://github.com/kohsh/vmx-deck) (Embr Boot and the codec with
their history). Every module starts at 1.0.0, and every public symbol
carries `@since`.

| Module | Version |
| :-- | :-- |
| `codec` | 1.0.0 |
| `os` | 1.0.0 |
| `os_freertos` | 1.0.0 |
| `hal` | 1.0.0 |
| `hal_host` | 1.0.0 |
| `hal_stm32f4` | 1.0.0 |
| `drv_backlight`, `drv_encoder`, `drv_led`, `drv_serial_uart`, `drv_serial_usb`, `drv_st7789` | 1.0.0 |
| `board_stm32f411ce_blackpill` | 1.0.0 |
| `lite_stm32f4` | 1.0.0 |
| `sim_panel` | 1.0.0 |
| `sim_test_support` | 1.0.0 |
| `boot_image` | 1.0.0 |
| `boot_protocol` | 1.0.0 |
| `boot_contract` | 1.0.0 |
| `boot_core` | 1.0.0 |
| `boot_update` | 1.0.0 |
| `boot_bench` | 1.0.0 |
| `boot_port_stm32f4` | 1.0.0 |
| `boot_port_stm32f4_display` | 1.0.0 |

### Added

- **codec:** COBS, CRC-16/CCITT-FALSE and the frame layer (COBS of a packet and its CRC, with a delimiter)
- **boot:** Embr Boot, a signed single-slot USB bootloader: the image
  format, the wire protocol, the app contract, the boot decision and update
  session, the host updater and tool, and its STM32F4 port configured by a
  board's BSP, with an opt-in status screen
- **os, hal, drv, board:** the OS interface and its FreeRTOS backend, the
  HAL interface and its STM32F4 and host backends, six drivers and the bare
  Black Pill, moved from VMX Deck under Embr's names
- **lite_stm32f4:** a small register-level STM32F4 HAL (chip, clocks, flash,
  button, USB CDC, ST7789), split out of Embr Boot's port
- **reference:** the reference board's BSP, a reference bootloader and the
  five test apps, with Renode models (STM32F4 flash, USB OTG_FS) and Embr
  Boot's end-to-end suite (`embr.py --run renode-boot`)
- **versioning:** `@since` on every public symbol, and checks of the tags
  against `REQUIRES`, of the API against the last release and of each
  module against its oldest dependencies
- **renode:** models of an ST7789 panel, quadrature knobs with switches
  and a front panel bridge that streams the panel to a desktop simulator
- **sim:** the panel simulator's engine (`sim_panel`: the bridge client,
  its wire format and the emulated computer's command port) and test
  helpers (`sim_test_support`); **boot:** the firmware bench
  (`boot_bench`), updating an emulated board with faults injected
- **python:** end-to-end helpers, the emulator launcher, tours, board
  specs from C headers, Embr Boot's test packages, the build graph
  engine, and the workbench (terminal UI, toolchain finders and
  installers, and the recipe book `embr.py` now runs on)
- Module versions with configure-time requirement checks and generated
  version headers
