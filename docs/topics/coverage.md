# Code Coverage

**[Open the coverage report](https://kohsh.github.io/embr/coverage/)**

The report shows which lines of `src/` the host tests run, merged from Linux,
macOS and Windows: a line counts as covered if a test ran it on any of them, so
each host port (`_windows.cpp`, `_posix.cpp`, ...) is measured by the runners that
build it. It browses by module, down to each file's source with syntax
highlighting, covered lines in green and missed ones in red. Each module's
`tests/` and `fuzz/` folders are left out: they are the tests.

Branch coverage counts decisions in the source: it comes from GCC on Linux, without the exception paths GCC adds to calls (gcovr `--exclude-throw-branches`) or the branches it proves unreachable. Apple's gcov doesn't mark exception paths, so macOS, like Windows, adds lines only.

## When It Runs

The [Coverage workflow](https://github.com/kohsh/embr/actions/workflows/coverage.yml)
(`.github/workflows/coverage.yml`) runs every Monday, and by hand; never on
every commit or pull request. A pull request runs it only when it changes the
coverage tooling itself, and then publishes nothing. To run it now, use **Run
workflow** on that page, or:

```console
gh workflow run coverage.yml -R kohsh/embr
```

When it finishes on `main` it deploys the docs, which take the newest report
(the [Docs workflow](https://github.com/kohsh/embr/actions/workflows/docs.yml)
does so on every deploy). The report's title names the platforms it has and the
commit it measured. A platform whose tests fail still adds its coverage, and
the run fails so that the failure is seen.

## How It Is Measured

| Platform | Build | Tool |
| :-- | :-- | :-- |
| Linux (`ubuntu-latest`) | `host-coverage`: GCC with `--coverage` | gcovr, to JSON |
| macOS (`macos-26`) | `host-coverage`: Apple Clang with `--coverage` | gcovr with `xcrun llvm-cov gcov`, to JSON |
| Windows (`windows-latest`) | `host-debug`: the MSVC build CI tests | OpenCppCoverage, to Cobertura; `python/embr/coverage_report.py` makes its paths relative to the repository |

After the host tests, the Linux job also installs Renode, builds the STM32F411
Black Pill reference bootloader and test apps (`firmware-release`), and runs
Embr Boot's end-to-end (`python/embr/renode/boot_e2e.py`) and stack-depth
(`python/embr/renode/boot_stack.py`) suites with the `host-coverage`
`embr_boot_tool` (and `EMBR_BOOT_E2E_ANSWER_TIMES` set so `--answer-times` runs
too). The emulated firmware isn't measured; `embr_boot_tool`'s counts land in
`build/host-coverage` and join the Linux report before gcovr collects it.

A last job merges them with gcovr into the HTML report, a Cobertura file
(`coverage.xml`) and a summary (`summary.json`), kept as the run's
`coverage-html` artifact for 90 days.

The job summary also compares `summary.json` against the previous `main` run
(via `python/embr/coverage_report.py compare`), showing the change in line,
function and branch totals, any file whose line coverage fell by more than 2
points, and the ten files with the most missed lines (on a first run with no
previous artifact, only the top-ten list). A drop of more than 1 point in total
line coverage emits a workflow warning without failing the run.

Only files a host build compiles appear: code built only for a chip (the
vendor ports, the boards) isn't in the report; Embr Boot's branch check
(`embr.py --run boot-coverage`, see [Development](development.md)) is separate
and runs on every pull request.

## Measuring Locally

On Linux or macOS, with gcovr installed (`python3 -m pip install gcovr`):

```console
cmake --preset host-coverage
cmake --build --preset host-coverage
ctest --preset host-coverage
gcovr --root . --filter src/ --exclude "src/.*/(tests|fuzz)/" --merge-lines --html-nested build/coverage/index.html build/host-coverage
```

On macOS add `--gcov-executable "xcrun llvm-cov gcov"`.
