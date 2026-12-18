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
| `embr.boot.full_image` | Builds a full flash Intel HEX image (bootloader + signed `.embr` package in the slot, with state words left erased) |
| `embr.boot.install_bootloader` | One-time SWD bootloader install over OpenOCD (unprotect, mass erase, program+verify, lock STM32F4 option bytes) |
| `embr.boot.packages` | Embr Boot's set of update packages an updater has to cope with, for a board's test apps |
| `embr.renode.boot_e2e` | Embr Boot's end-to-end suite on the reference board (`python3 embr.py --run renode-boot`); a product runs it on its own board with `run()` and a `BootBoard`, adding its own scenarios |
| `embr.docs.build_graph` | The drawing and checking engine behind a repository's build graph; the repository keeps its layout |
| `embr.docs.md_filter` | Doxygen's filter for Markdown written for GitHub; `configure()` for a product's repository |
| `embr.format_code` | clang-format plus the function-definition rule; `configure()` for a product's roots |
| `embr.versioning` | The versioning checks: `check_since.py`, `api_diff.py`, `min_builds.py` ([Versioning](../docs/topics/versioning.md)) |
| `embr.workbench.config` | Immutable `WorkbenchConfig` describing a product's repository, presets, pinned tool versions, and quality roots |
| `embr.workbench.tui` | The workbench's terminal: colours, raw keys, menus, checklists and forms, with numbered prompts off a TTY |
| `embr.workbench.tools` | Finding and installing the toolchain (Arm GCC, Renode, LLVM, Doxygen, Graphviz, OpenOCD, Emscripten), building presets, and network/serial helpers |
| `embr.workbench.prereqs` | Declarative `PrereqRegistry` and `PrereqSpec` with Embr's standard toolchain checks, batched OS installers, and interactive prerequisite manager |
| `embr.workbench.recipes` | `RecipeBook`, `WorkbenchItem`, `PresetSpec`, `interactive_build_checklist()`, `status_pill()`, and fail-fast timed `run_gate()` |
| `embr.workbench.packs` | Composable recipe packs: `cmake` (`build`, `ctest`, Ninja parity, bundle expansion) and `quality` (`format`, `format-check`, sharded `lint`, Doxygen `docs`) |
| `embr.workbench.app` | Reusable `WorkbenchApp`: standard CLI flags, scrollable alternate-screen TUI with on-demand build/install remediation, and plain-text fallback |
| `embr.release.changelog` | Keeps `CHANGELOG.md` from conventional commit subjects |

The Renode models these drive are in [renode/](../renode/README.md).
