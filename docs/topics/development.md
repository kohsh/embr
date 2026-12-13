# Development

## Prerequisites

| Tool | For | Notes |
| :-- | :-- | :-- |
| CMake 3.21+ and a C/C++ compiler | everything | CI uses CMake 4.5; GCC, Clang, AppleClang and MSVC are all built |
| Python 3.10+ | `embr.py` and the tools in `python/` | standard library only |
| clang-format and clang-tidy 23 | `format`, `lint` | `pip install clang-format==23.1.5 clang-tidy==23.1.6`, or Homebrew's `llvm` |
| Doxygen 1.18 and Graphviz | `docs` | |

Dependencies are fetched by CMake (see
[THIRD_PARTY_NOTICES.md](../../THIRD_PARTY_NOTICES.md)).

## Presets

| Preset | What it builds |
| :-- | :-- |
| `host-debug` | Every host module and its tests, Debug, with `compile_commands.json` (lint reads it) |
| `host-release` | The same, Release |
| `host-asan` | Debug with AddressSanitizer and UndefinedBehaviorSanitizer |
| `host-tsan` | Debug with ThreadSanitizer |

Each has a build and a test preset of the same name:

```sh
cmake --preset host-debug
cmake --build --preset host-debug
ctest --preset host-debug
```

Embr's own builds turn on every option (`EMBR_WITH_BOOT`, `EMBR_BUILD_TESTS`);
a product that fetches Embr gets them off unless it sets them.

## The workbench

`embr.py` runs each check with one command; `--run gate` runs them all in
the order CI does:

| Recipe | What it does |
| :-- | :-- |
| `build` | Configure and build `--preset` (default `host-debug`) |
| `test` | `build`, then its tests |
| `format` | clang-format every C/C++ file in `src/`, `reference/` and `tests/`, with the signature layout of `python/embr/format_code.py` |
| `format-check` | Fail if any file needs `format` |
| `lint` | clang-tidy over every translation unit in the preset's `compile_commands.json` (`EMBR_LINT_SHARD=K/N` takes every Nth from the Kth) |
| `docs` | Doxygen into `build/docs/html`, failing on any warning |
| `gate` | `format-check`, `test`, `lint`, `docs` |

## CI

- **Ubuntu CI** (`ci-ubuntu.yml`): host-debug (Makefiles and Ninja),
  host-asan, host-tsan, host-release, and format-check plus clang-tidy in
  three shards.
- **macOS CI** and **Windows CI**: host-debug and host-release (Windows also
  with Ninja and MSVC).
- **Docs** (`docs.yml`): Doxygen on every pull request; on `main` it
  publishes to [kohsh.github.io/embr](https://kohsh.github.io/embr/).

All run on pull requests to `main` and on pushes to it; a newer push to a
pull request cancels its older run.
