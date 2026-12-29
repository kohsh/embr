# Guidance for AI Coding Agents

This file is the entry point for AI agents working in this repository. It
summarises the rules and links to the documents that hold the details. When
this file and a linked document disagree, the linked document wins; update
this file to match.

> **In-flight work:** if `HANDOFF.md` exists at the repository root, read it
> before anything else. It is the live status left by the previous agent
> (local only, never committed); keep it current as you work.

## Read First

| Document | What it covers |
| :-- | :-- |
| [`README.md`](README.md) | What Embr is, the modules, how a product fetches it |
| [`docs/index.md`](docs/index.md) | The documentation site: topics in `docs/topics/`, and a `README.md` beside each module, arranged in `docs/navigation.dox` |
| [`docs/topics/versioning.md`](docs/topics/versioning.md) | Module versions, requirements, releases; **read before changing any public header** |
| [`docs/topics/digital_twins.md`](docs/topics/digital_twins.md) | 1:1 mapping of `embr::drv_*` drivers to Renode models and `embr::sim_panel` / `embr::boot_bench` host simulator drop-ins |
| [`docs/topics/development.md`](docs/topics/development.md) | Prerequisites, presets, `embr.py` and the gate |
| [`docs/topics/releasing.md`](docs/topics/releasing.md) | The changelog, the Release workflow, tags |
| [`docs/design/`](docs/design/) | Design records the code refers to by ID |
| [`docs/future_work/`](docs/future_work/) | Plans to do or in progress |
| [`docs/agent_archive/`](docs/agent_archive/) | Finished plans (history only; may be stale) |

## Rules

- **No product in Embr.** Nothing here names a product, links a product's
  target or holds a product's pins, strings or keys. A product passes its
  board's values in (a BSP struct, a layout); [`reference/`](reference/)
  holds Embr's own reference boards for its tests.
- **Strict layering.** Firmware: HAL ⟂ OS ⟂ drivers ⟂ app. No vendor
  (STM32Cube, CMSIS, Pico SDK, ESP-IDF) or RTOS types above the HAL and OS
  interfaces, no headers leaking across layers, no global state in drivers.
- **1:1 drivers and digital twins.** Every device driver in `src/drv/` has a
  documented Renode twin (`renode/models/` or a built-in Renode peripheral) and
  host simulator drop-in (`embr::sim_panel`, `embr::boot_bench`, or
  `embr::link_*`) in `docs/topics/digital_twins.md`. When adding a driver, add
  its twin and update the matrix.
- **Embr Boot stays optional.** No module outside `src/boot/` may require a
  `boot_*` module (`embr_check_modules()` fails the configure).
- **Every module is versioned.** A change to a module's public headers bumps
  its `module.cmake` (major: removed or changed; minor: added; patch: fixes
  only) and states its needs in `REQUIRES`. Every public symbol carries
  `@since <module> <version>`, a new one its module's next version
  (`embr.py --run versioning` checks, in the gate: the `@since` tags, the API
  diff against the last release, and each module built against its oldest
  dependencies).
- **Layout.** Module `<part>/<lib>` lives in `src/<part>/<lib>/`, is the
  target `embr_<part>_<lib>` with alias `embr::<part>_<lib>`, has public
  headers in `include/embr/<part>/<lib>/`, a `module.cmake`, a `README.md`,
  and its unit tests in `tests/` beside it (ctest label: the module).
- **C names:** `embr<Part><Name>` functions and `_t` types, `EMBR_<PART>_*`
  macros. Host C++: namespace `embr::<part>`, one primary class per file
  pair, no platform `#if` in shared sources (pick files in CMake).
- **Warnings are errors** everywhere: compilers (`cmake/EmbrWarnings.cmake`
  helpers on every target), clang-tidy (`WarningsAsErrors: '*'`), Doxygen,
  CMake's developer warnings (presets).
- **Docs:** every public symbol has a Doxygen comment, every module a
  `README.md` page and a `@defgroup`; link every symbol you mention.

## Plans

- Plans still to do, or in progress, are in [`docs/future_work/`](docs/future_work/).
  Finished ones are in [`docs/agent_archive/`](docs/agent_archive/): history only, and
  maybe stale. Don't carry out a plan from there.
- **A plan's name starts with the day it was written:** `YYYY-MM-DD_<topic>_plan.md`, so
  that a folder sorts from the oldest to the newest. The date never changes afterwards.
- **Finishing a plan includes moving it.** When its last item is done, in the same change:
  1. set its status to done, with the date and the release;
  2. `git mv` it from `docs/future_work/` to `docs/agent_archive/`;
  3. add a row to `docs/agent_archive/README.md`;
  4. fix the links to it: `git grep <file name>`, in the other two repositories, too.
- A plan with anything open stays in `docs/future_work/`, its status saying what is left.
  Move open items that outlive it to a plan of their own.

## The Gate

Run before every commit; CI runs the same:

```sh
python3 embr.py --run format       # then commit the result
python3 embr.py --run gate         # format-check, build + ctest (+ Ninja), boot coverage, lint, docs, notices, versioning
```

## Git

- Conventional commits with the part or module as scope: `feat(boot): ...`,
  `fix(codec): ...`, `docs: ...`. `feat` and `fix` become the changelog.
- Work on a branch, open a pull request to `main`; CI must pass before
  merging.
