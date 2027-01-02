# Host-Test Coverage Plan: Embr

**Status:** done (2027-01-02), in no release yet: it ships with Embr 5.4.0. E1 (PR 104), E2 (114),
E3 (115), E4 (103 macOS, 110 Windows, 111 Linux), E5 (102), E6 (112, 113, 118, 119), E7 (120) and
E8 (101) are merged. On 2027-01-02 (run 53261406678, before 119 and 120) the report read
**94.6 % of lines** (15,742 of 16,634), 97.2 % of functions and **80.4 % of branches**
(8,377 of 10,421): both targets met. The tests found and fixed, among others: a Linux port
list that stopped at an unreadable entry, a Windows port held by another program reported as
failed rather than busy, a Windows PortName read past its buffer, link transports that dropped
data or callbacks, a stopped USB CDC port that answered writes, and a boot_update version
parser and poll interval outside their documentation. Open items moved to
[their own plan](../future_work/2027-01-02_coverage_followups_plan.md). Its siblings:
[VMX Deck's](https://github.com/kohsh/vmx-deck/blob/main/docs/agent_archive/2027-01-01_coverage_plan.md) and [VMX's](https://github.com/kohsh/vmx/blob/main/docs/agent_archive/2027-01-01_coverage_plan.md).

The weekly coverage report (<https://kohsh.github.io/embr/coverage/>, from
`.github/workflows/coverage.yml`) measures what the host tests run on Linux,
macOS and Windows, merged. On 2027-01-01, with each line counted once and the
fuzz harnesses left out, it read **84.2 % of lines** (13261 of 15753),
89.2 % of functions and 55.4 % of branches.

The files under 50 %:

| File | Lines | Covered | Why |
| :-- | --: | --: | :-- |
| `src/boot/tool/main.cpp` | 368 | 0 % | `embr_boot_tool` is only driven by the Renode suites |
| `src/boot/tool/AnswerTimes.cpp` | 44 | 0 % | Same |
| `src/boot/tool/EmulatorClock.cpp` | 37 | 0 % | Same |
| `src/boot/bench/FirmwareBench.cpp` | 238 | 13 % | Needs a board on the far side of its `UsbHostLink` |
| `src/link/serial/SerialEnumerator_linux.cpp` | 53 | 0 % | Reads `/sys/class/tty`; CI has no serial ports |
| `src/link/serial/SerialEnumerator_macos.cpp` | 108 | 0 % | IOKit; same |
| `src/link/serial/SerialEnumerator_windows.cpp` | 117 | 0 % | SetupAPI; same |
| `src/link/serial/SerialPortControl_windows.cpp` | 31 | 0 % | A real COM port |
| `src/hal/host/host_hal_stub.c` | 70 | 0 % | The host HAL stubs: drivers link against them, tests use fakes |
| `src/hal/host/timer_stub.c` | 29 | 0 % | Same |
| `src/hal/host/adc_stub.c` | 10 | 0 % | Same |
| `src/sim/test_support/PseudoTerminal_unsupported.cpp` | 20 | 15 % | Windows' "no pseudo-terminal" stand-in |
| `src/boot/update/include/embr/boot/update/ReleaseCatalog.h` | 17 | 47 % | Inline paths the catalog tests don't reach |

Branches are the larger gap: most missed ones are error handling.

Branches are counted as decisions in the source since 2027-01-01: GCC on Linux, without the exception paths it adds to calls or the branches it proves unreachable (macOS and Windows add lines only). The figures before that date counted about half exception paths; the targets below are on the new measure. On it, branches were at 66.1 % (6,618 of 10,006) when this measure started.

**Target:** lines above 90 %, branches above 75 %, with no host test that
needs hardware.

## Contents

- [How to split the work](#how-to-split-the-work)
- [Workstreams](#workstreams)
- [Order and dependencies](#order-and-dependencies)
- [Left out on purpose](#left-out-on-purpose)
- [Risks](#risks)

## How to split the work

The plan is cut into workstreams that touch **disjoint files**, so several
agents can work at once without conflicts. The rules for every workstream:

- **One branch and one PR per workstream**, named `coverage/<id>-<topic>`
  (`coverage/e1-boot-sim`). Rebase on `main` before the PR; never merge
  another workstream's branch into yours.
- **Only the files the workstream lists.** A workstream that needs a change
  elsewhere stops and says so in its PR, rather than editing shared files.
  A module's `CMakeLists.txt` is shared only inside that module.
- **Measure before and after.** On the platform you can build:
  `cmake --preset host-coverage && cmake --build --preset host-coverage && ctest --preset host-coverage`,
  then the `gcovr` command in [`docs/topics/coverage.md`](../topics/coverage.md).
  Put both numbers for the files you touched in the PR. The merged figure
  comes from running the Coverage workflow on the branch
  (`gh workflow run coverage.yml --ref <branch>`).
- **The usual gate.** Warnings are errors, docs stay in step (the module's
  `README.md`, `docs/topics/coverage.md`, `docs/topics/development.md`), a
  CHANGELOG entry under the next release, conventional commits with the module
  as scope, no AI co-author lines.
- **Public API changes are releases.** A seam that adds to a public header is
  a minor-version change; say so in the CHANGELOG. Prefer seams in private
  headers.

**Who takes what.** Each workstream suggests an agent. *Claude* suits
refactors that thread a new seam through existing code, and CMake changes
across modules. *Antigravity* suits well-specified test writing once the seam
exists, CI YAML, and anything it can check by looking at output. These are
suggestions: any agent can take any stream.

## Workstreams

### E1. A host bootloader anyone can start

*Suggested: Claude. Blocks E2 and VMX Deck's D6.*

The bootloader's host simulation (`src/boot/tests/sim/`: `FakeFlash`,
`SimDevice`, `TcpSimServer`) is compiled into `embr_boot_tests` only. VMX Deck
keeps its own copy of the same files in `tests/bootloader/sim/`.

Files: `src/boot/tests/sim/` (moved), `src/boot/tests/CMakeLists.txt`, a new
module folder `src/boot/sim/` with `CMakeLists.txt`, `module.cmake` and
`README.md`; `docs/navigation.dox`; the build graph if Embr has one for
modules.

1. Move `sim/` into a library `embr::boot_sim` (test support: built with the
   tests, not installed, like `embr::sim_test_support`). Its API: a simulated
   board with flash, the bootloader session on top, and a TCP server that
   serves it.
2. Add a small executable, `embr_boot_sim_server`, that serves one simulated
   board on a TCP port given on the command line (port 0: pick one and print
   it), for tests in other languages and for E2.
3. `embr_boot_tests` links the library instead of compiling the files.
4. It is a module like any other (the Layout and versioning rules in
   `AGENTS.md`): `embr_boot_sim` with alias `embr::boot_sim`, public headers
   in `include/embr/boot/sim/`, a `module.cmake` at 1.0.0 with its `REQUIRES`,
   `@since boot_sim 1.0.0` on each symbol, a `@defgroup`, and its tests in
   `tests/` beside it.

Done when: `embr_boot_tests` passes unchanged, and the module has its README
and navigation entry.

### E2. `embr_boot_tool` under CTest

*Suggested: Antigravity. Needs E1.*

Files: `src/boot/tool/` (a refactor of `main.cpp` into units), a new
`src/boot/tool/tests/` with its `CMakeLists.txt`, and
`src/boot/tool/CMakeLists.txt`.

1. Split `main.cpp` the way the other hosts are split: option parsing, each
   command (`keygen`, `package`, `info`, `update`, `reboot`, `touch`) in a unit
   a test can call with arguments and a transport, and a thin `main` that
   wires them. No change to the command line.
2. Unit tests for the option parsing (every option, every error message).
3. End-to-end tests that start `embr_boot_sim_server`, then run the real
   `embr_boot_tool` against it over TCP: `info`, a full signed `update`, an
   update that the board refuses (bad signature, wrong board), a dropped link
   mid-update and its resume, `reboot`. Reuse `BootTools.Python`'s style, or
   write them in C++ against the units, whichever reads better; both run
   under CTest.
4. `AnswerTimes` and `EmulatorClock` get unit tests of their own.

Done when: the three `src/boot/tool/` files are above 85 %.

### E3. `FirmwareBench` against the simulated board

*Suggested: Claude. Needs E1. Runs alongside E2.*

Files: `src/boot/bench/tests/BenchTest.cpp`, and `FirmwareBench` only if a
seam is needed to reach its link.

`FirmwareBench` drives an update through the panel engine's `UsbHostLink`. A
test that connects that link to `embr::boot_sim` can run the whole bench:
list a folder's packages, update, report stages and progress, and the
injected faults (reset, power cut, sleep mid-update).

Done when: `FirmwareBench.cpp` is above 80 %.

### E4. Serial enumerators with a fake system

*Suggested: Claude for the seam, Antigravity for the tests. Independent.*

Files: `src/link/serial/SerialEnumerator_*.cpp`, a private
`SerialEnumeratorSystem.h`, `src/link/serial/tests/`.

1. **Linux:** let the enumerator take the sysfs root (default `/sys`). A test
   builds a fake tree in a temporary folder (`class/tty/ttyACM0/device/...`
   with the USB `idVendor`, `idProduct`, `serial`, `product` files) and checks
   what is listed: USB ports, a port without USB parents, a missing file.
2. **macOS:** wrap the IOKit calls the enumerator makes
   (`IOServiceGetMatchingServices`, `IOIteratorNext`,
   `IORegistryEntryCreateCFProperty`, `IORegistryEntrySearchCFProperty`, ...)
   in a table the test can replace, and test the same cases.
3. **Windows:** the same for SetupAPI (`SetupDiGetClassDevs`,
   `SetupDiEnumDeviceInfo`, `SetupDiGetDeviceRegistryProperty`,
   `SetupDiOpenDevRegKey`) and for `SerialPortControl_windows.cpp`'s
   `CreateFile`/`SetCommState`/`EscapeCommFunction` calls.

Each platform is its own PR, so three agents can take one each.

Done when: each enumerator is above 85 % on its platform.

### E5. The host HAL stubs: test or delete

*Suggested: Antigravity. Independent.*

Files: `src/hal/host/`, a new `src/hal/host/tests/` if needed.

For each stub at 0 % (`host_hal_stub.c`, `timer_stub.c`, `adc_stub.c`, and
any other that the report shows under 50 %):

- if something links it (a driver's host build, an example, VMX Deck's
  simulator), write one test of what its README says it does (the values it
  returns, that it accepts every call);
- if nothing does, delete it and say so in the CHANGELOG.

Done when: no host stub is at 0 %.

### E6. Faults on demand

*Suggested: Claude. Independent; grows with the others.*

Branches are 55 %. Most missed ones are error returns: a write that fails, a
short read, an allocation that fails, a timeout. A test double that fails on
its Nth call reaches each of them with one line.

Files: `src/sim/test_support/` (a `FaultPlan`: "fail call N of operation X
with error E"), and tests in the modules that use it.

1. Add `FaultPlan` to `embr::sim_test_support`, and use it in the doubles that
   already exist for transports, files and the OS contract.
2. Go module by module (link, boot, drivers) through the report's branch
   view, and add a test per missed error path that has documented behaviour.
   One PR per module, so several agents can take one each.
3. Don't test `assert`s or unreachable `default:`s; mark them
   `// GCOVR_EXCL_LINE` with a reason only when they really can't run.

Done when: branches above 75 % merged.

### E7. The host side of the Renode suites

*Suggested: Antigravity. Independent.*

Files: `.github/workflows/coverage.yml` (the Linux `gcov` job only).

The Renode end-to-end suites drive `embr_boot_tool` and the other host tools
against emulated boards. In the weekly Linux job, install Renode (as the
Renode CI job does), build the host tools with the coverage preset, and run
the boot e2e suite with `EMBR_BOOT_TOOL` pointing at them. The firmware isn't
measured; the host tools' lines join the report.

Keep the job's time under about 20 extra minutes; if the full suite is
longer, pick the tests that reach host code the other streams don't.

Done when: the weekly report includes the Renode run's host lines.

### E8. A weekly trend and a watch list

*Suggested: Antigravity. Independent. Same change in VMX and VMX Deck: one
agent can do all three.*

Files: `python/embr/coverage_report.py` and its test; the `report` job of
`.github/workflows/coverage.yml`.

1. A `compare` command in the helper: given this run's `summary.json` and the
   last main run's (downloaded like the docs step does), print the totals'
   change and the files whose line coverage fell by more than 2 points.
2. Add to the step summary: the totals' change since last week, and the ten
   files with the most missed lines.
3. A drop of more than 1 point in total lines is a workflow **warning**, not
   a failure: the job stays weekly and never blocks a PR.

Done when: a weekly run shows the change and the list, and `Coverage.Python`
covers `compare`.

## Order and dependencies

```text
E1 boot_sim library ──┬─► E2 embr_boot_tool tests
                      ├─► E3 FirmwareBench tests
                      └─► VMX Deck D6 (drops its copy of sim/)
E4 serial enumerators (3 PRs, one per OS)
E5 host HAL stubs
E6 faults on demand (one PR per module)
E7 Renode host lines
E8 trend and watch list
```

E1, E4, E5, E6, E7 and E8 can start together; E2 and E3 when E1 is merged.

## Left out on purpose

- **Firmware coverage.** The code that only runs on a board, or in Renode, is
  not measured; this plan is about the host tests.
- **The fuzz harnesses.** They are test code and stay out of the report. The
  corpora CTest replays still count toward the code they reach.
- **Coverage per PR.** It stays weekly and on demand, as decided.

## Risks

- **`embr::boot_sim` becomes an API.** VMX Deck will depend on it. Keep it
  test support: documented, but outside the installed package and the
  compatibility promise.
- **The Renode run slows the weekly job.** It is weekly; if it passes 30
  minutes, move it to its own job in the same workflow.
