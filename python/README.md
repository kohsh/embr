# Python

**Tooling.** Embr's Python, run from the fetched source (no package to
install; Python 3.10 or later, standard library only). A product puts
`<embr>/python` on `sys.path` and imports what it needs; Embr's own
`embr.py` does the same.

| Module | What it is for |
| :-- | :-- |
| `embr.e2e` | End-to-end tests in Renode: finding Renode, waiting on ports, a process group with log tails, the panel bridge's client (frames, LED, backlight, knobs), a TCP relay, the emulated computer's USB command port, PPM snapshots |
| `embr.emulator` | Running firmware in Renode for people: starting Renode quietly, a serial bridge that reconnects across resets, opening the USB serial port |
| `embr.tour` | Narrated tours in the panel window: captions, presses and snapshots at set times |
| `embr.board_spec` | Integer `#define`s and display geometry read from a board's C header |
| `embr.reference_boards` | Single source of truth for Embr's six reference boards, presets, and prerequisites |
| `embr.boot.full_image` | Builds a full flash image (Intel HEX for STM32/RP2350 SWD, UF2 for RP2350 BOOTSEL, or merged raw `.bin` for ESP32-P4/ESP32-S3) combining bootloader + signed `.embr` package |
| `embr.boot.install_bootloader` | One-time bootloader install over OpenOCD/SWD (STM32F4, STM32G4, RP2350, locking STM32 option bytes), `picotool` (RP2350 UF2), or `esptool` (ESP32-P4, ESP32-S3) |
| `embr.boot.validate_images` | Validates built firmware images with vendor tools (`picotool info` for RP2350; `esptool image_info`, `gen_esp32part.py`, and layout check for ESP32) |
| `embr.boot.packages` | Embr Boot's set of update packages an updater has to cope with, for a board's test apps |
| `embr.renode.boot_e2e` | Embr Boot's end-to-end suite across all six reference boards (`python3 embr.py --run renode-boot --board <board|all>`); a product runs it on its own board with `run()` and a `BootBoard`, adding its own scenarios |
| `embr.renode.esp_regs` | Generates `renode/boards/esp32{p4,s3}_regs.resc` status-bit presets from ESP-IDF register headers |
| `embr.renode.esp_rom` | Fetches and SHA-256 verifies pinned ESP32-P4 and ESP32-S3 mask ROM images into `.espidf/rom/` |
| `embr.zephyr` | What `embr::os` promises, in a Zephyr application in QEMU (`python3 embr.py --run zephyr`), and the versions of Zephyr and its modules |
| `embr.docs.build_graph` | The drawing and checking engine behind a repository's build graph; the repository keeps its layout |
| `embr.docs.md_filter` | Doxygen's filter for Markdown written for GitHub; `configure()` for a product's repository |
| `embr.format_code` | clang-format plus the function-definition rule; `configure()` for a product's roots |
| `embr.versioning` | The versioning checks: `check_since.py`, `api_diff.py`, `min_builds.py` ([Versioning](../docs/topics/versioning.md)) |
| `embr.workbench.config` | Immutable `WorkbenchConfig` describing a product's repository, boards, presets, pinned tool versions, and quality roots |
| `embr.workbench.tui` | The workbench's terminal: colours, raw keys, menus, checklists and forms, with numbered prompts off a TTY |
| `embr.workbench.tools` | Finding and installing the toolchain (Arm GCC, RISC-V GCC, `picotool`, ESP-IDF, Ninja, Renode, LLVM, Doxygen, Graphviz, OpenOCD, Emscripten), building presets, and network/serial helpers |
| `embr.workbench.prereqs` | Declarative `PrereqRegistry` and `PrereqSpec` with Embr's standard toolchain checks, batched OS installers, and interactive prerequisite manager |
| `embr.workbench.recipes` | `RecipeBook`, `WorkbenchItem`, `PresetSpec`, `interactive_build_checklist()`, `status_pill()`, and fail-fast timed `run_gate()` |
| `embr.workbench.packs` | Composable recipe packs: `cmake` (`build`, `ctest`, Ninja parity, bundle expansion) and `quality` (`format`, `format-check`, sharded `lint`, Doxygen `docs`) |
| `embr.workbench.app` | Reusable `WorkbenchApp`: standard CLI flags, scrollable alternate-screen TUI with on-demand build/install remediation, and plain-text fallback |
| `embr.release.changelog` | Keeps `CHANGELOG.md` from conventional commit subjects |

The Renode models these drive are in [renode/](../renode/README.md).
