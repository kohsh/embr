#!/usr/bin/env python3
"""Embr's workbench: the checks a change must pass, one command each.

  python3 embr.py --run build          # configure and build a preset (default host-debug)
  python3 embr.py --run test           # ...and run its tests
  python3 embr.py --run format         # clang-format every C/C++ file in place
  python3 embr.py --run format-check   # fail if any file needs formatting
  python3 embr.py --run lint           # clang-tidy over the preset's compile_commands.json
  python3 embr.py --run docs           # Doxygen, warnings are errors
  python3 embr.py --run renode-boot    # reference firmware + Embr Boot's e2e suite in Renode
  python3 embr.py --run since          # every public symbol's @since, and REQUIRES covering each use
  python3 embr.py --run versioning     # ...plus the API diff and the minimum builds
  python3 embr.py --run zephyr         # embr::os in a Zephyr application, in QEMU
  python3 embr.py --run gate           # format-check, test, lint, docs and versioning, as CI runs them
  python3 embr.py --menu               # open the interactive TUI workbench
  python3 embr.py --check              # print prerequisite status table

Options: --preset <name> picks the host preset; --firmware-preset <name> picks
the firmware preset; --build [BUNDLE] builds a preset bundle; --list-recipes
lists recipes; --plain / --no-color disable TUI / ANSI colors; --yes /
--skip-install control prerequisite prompts. Built directly on `embr.workbench`
(`WorkbenchApp` + standard packs). EMBR_LINT_SHARD=K/N lints every Nth file
from the Kth. Standard library only, so it runs from a fresh checkout or a
consumer's fetch.
"""

from __future__ import annotations

import argparse
import os
import shutil
import sys
from pathlib import Path

sys.dont_write_bytecode = True

REPO_ROOT = Path(__file__).resolve().parent
sys.path.insert(0, str(REPO_ROOT / "python"))

from embr.workbench import (  # noqa: E402
    BoardPresetSpec,
    PresetSpec,
    PrereqRegistry,
    RecipeBook,
    WorkbenchApp,
    WorkbenchConfig,
    WorkbenchItem,
    run_gate,
    status_pill,
)
from embr.workbench.packs.cmake import (  # noqa: E402
    build_and_test_ninja,
    build_preset,
    register_cmake_recipes,
    run_ctest,
)
from embr.workbench.packs.quality import (  # noqa: E402
    register_quality_recipes,
    run_docs,
    run_format,
    run_lint,
)
from embr.workbench.tools import (  # noqa: E402
    IS_WINDOWS,
    PrereqStatus,
    build_child_env,
    find_built_binary,
    parallel_args,
    run_cmd_live,
    set_config,
)
from embr.workbench.tui import c_cyan, c_green, c_red, c_yellow  # noqa: E402

from embr.reference_boards import DEFAULT_BOARD, REFERENCE_BOARDS  # noqa: E402

CONFIG = WorkbenchConfig(
    repo_root=REPO_ROOT,
    title="Embr",
    prog="python3 embr.py",
    host_presets=("host-debug", "host-release"),
    firmware_presets=tuple(p for b in REFERENCE_BOARDS for p in b.presets),
    default_host_preset="host-debug",
    default_firmware_preset=REFERENCE_BOARDS[0].debug_preset,
    boards=tuple(
        BoardPresetSpec(
            name=b.name,
            label=b.label,
            firmware_debug_preset=b.debug_preset,
            firmware_release_preset=b.release_preset,
            bootloader_board=b.name,
            required_prereqs=b.required_prereqs,
        )
        for b in REFERENCE_BOARDS
    ),
    default_board=DEFAULT_BOARD,
    format_roots=("src", "reference", "examples"),
    lint_roots=("src", "reference", "examples"),
    lint_shard_env="EMBR_LINT_SHARD",
)

PREREQS = PrereqRegistry().add_standard(
    ("git", "cmake", "cxx", "ninja", "arm_gcc", "riscv_gcc", "picotool", "esp_idf", "renode", "docs", "llvm"),
    renode_category="optional",
)


def recipe_renode_boot(board: str | None = None) -> int:
    """Build reference firmware + host tool, then run Embr Boot's Renode e2e suite."""
    board_name = board or CONFIG.default_board
    if board_name == "all":
        presets = [
            *(s.firmware_release_preset for s in CONFIG.boards if s.firmware_release_preset),
            CONFIG.default_host_preset,
        ]
        boot_board = "all"
    else:
        spec = CONFIG.find_board(board_name) if board_name else None
        fw_preset = (spec.firmware_release_preset if spec else None) or "firmware-release"
        presets = [fw_preset, CONFIG.default_host_preset]
        boot_board = spec.bootloader_board if (spec and spec.bootloader_board) else board_name
    for preset in presets:
        rc = build_preset(CONFIG, preset)
        if rc != 0:
            return rc
    print(c_cyan("\nRunning Embr Boot's end-to-end suite in Renode..."), flush=True)
    cmd = [sys.executable, "-B", str(REPO_ROOT / "python/embr/renode/boot_e2e.py")]
    if boot_board:
        cmd += ["--board", boot_board]
    return run_cmd_live(cmd, cwd=REPO_ROOT, env=build_child_env())


def recipe_versioning(step: str = "all") -> int:
    """The versioning checks (docs/topics/versioning.md): `since` alone, or all three."""
    scripts = {"since": "check_since.py", "api-diff": "api_diff.py", "min-builds": "min_builds.py"}
    for name, script in scripts.items():
        if step not in ("all", name):
            continue
        print(c_cyan(f"\nVersioning: {name}..."), flush=True)
        rc = run_cmd_live(
            [sys.executable, "-B", str(REPO_ROOT / "python/embr/versioning" / script)],
            cwd=REPO_ROOT,
            env=build_child_env(),
        )
        if rc != 0:
            return rc
    return 0


def recipe_examples(board: str | None, example: str | None, thread_safe: bool, tick_hz: int | None = None,
                    no_heap: bool = False, auto_sleep: bool = False, insight: bool = False,
                    cores: int = 1) -> int:
    """Builds a board's firmware and runs the examples on its Renode twin."""
    set_config(CONFIG)
    env = build_child_env()
    specs = CONFIG.boards if board == "all" else [CONFIG.find_board(board or str(CONFIG.default_board))]
    for spec in specs:
        if spec is None:
            print(c_red(f"No board {board!r}."))
            return 2
        preset = str(spec.firmware_release_preset)
        variant = ("-thread-safe" if thread_safe else "") + (f"-{tick_hz}hz" if tick_hz else "")
        variant += ("-no-heap" if no_heap else "") + ("-auto-sleep" if auto_sleep else "")
        variant += ("-insight" if insight else "") + ("-cores" if cores > 1 else "")
        build = REPO_ROOT / "build" / f"{preset}{variant}"
        # On the ESP32s the runner needs the whole flash image.
        flash = "_full" if preset.startswith("firmware-esp32") else ""
        target = ["--target", f"embr_example_{example}{flash}"] if example else []
        rc = run_cmd_live(
            ["cmake", "--preset", preset, "-B", str(build), f"-DEMBR_HAL_THREAD_SAFE={'ON' if thread_safe else 'OFF'}",
             f"-DEMBR_OS_TICK_HZ={tick_hz or ''}", f"-DEMBR_FREERTOS_HEAP={'OFF' if no_heap else 'ON'}",
             f"-DEMBR_ESPIDF_AUTO_SLEEP={'ON' if auto_sleep else 'OFF'}",
             f"-DEMBR_OS_CPU_STATS={'ON' if insight else 'OFF'}", f"-DEMBR_OS_CORES={cores}",
             f"-DEMBR_OS_TRACE_HEADER={REPO_ROOT / 'examples/support/include/embr/example/switch_count.h' if insight else ''}"],
            cwd=REPO_ROOT, env=env)
        if rc != 0:
            return rc
        # With Visual Studio's generator the firmware is built in an inner Ninja tree
        # (cmake/EmbrFirmwareVsBridge.cmake): the examples' targets and files are there.
        if (build / "ninja" / "CMakeCache.txt").is_file():
            build = build / "ninja"
        rc = run_cmd_live(["cmake", "--build", str(build), *parallel_args(), *target], cwd=REPO_ROOT, env=env)
        if rc != 0:
            return rc
        cmd = [sys.executable, "-B", str(REPO_ROOT / "python/embr/renode/examples.py"), "--board", spec.name,
               "--firmware-dir", str(build / "examples")]
        cmd += ["--cores", str(cores)] if cores > 1 else []
        rc = run_cmd_live(cmd + (["--example", example] if example else []), cwd=REPO_ROOT, env=env)
        if rc != 0:
            return rc
    return 0


def recipe_os_cost(write: bool) -> int:
    """Measures the parts of `embr::os`, and compares C++ with C (python/embr/os_cost.py)."""
    set_config(CONFIG)
    cmd = [sys.executable, "-B", str(REPO_ROOT / "python/embr/os_cost.py"), *(["--write"] if write else [])]
    return run_cmd_live(cmd, cwd=REPO_ROOT, env=build_child_env())


def recipe_boot_coverage() -> int:
    """Whether the host tests take every branch of the bootloader's core (python/embr/boot/coverage.py)."""
    set_config(CONFIG)
    cmd = [sys.executable, "-B", str(REPO_ROOT / "python/embr/boot/coverage.py")]
    return run_cmd_live(cmd, cwd=REPO_ROOT, env=build_child_env())


def gate_boot_coverage() -> int:
    """boot-coverage, where its tools are: CI has them, so a gate without them says so."""
    places = [os.environ.get("LLVM_BIN", ""), "/opt/homebrew/opt/llvm/bin", "/usr/local/opt/llvm/bin", os.environ.get("PATH", "")]
    if IS_WINDOWS or shutil.which("llvm-cov", path=os.pathsep.join(p for p in places if p)) is None:
        print(c_yellow("  Skipped: it needs LLVM's llvm-cov, not on Windows. CI runs it."))
        return 0
    return recipe_boot_coverage()


def recipe_boot_stack(board: str | None) -> int:
    """How much of its stack the bootloader uses, in Renode (python/embr/renode/boot_stack.py)."""
    set_config(CONFIG)
    cmd = [sys.executable, "-B", str(REPO_ROOT / "python/embr/renode/boot_stack.py"), *(["--board", board] if board else [])]
    return run_cmd_live(cmd, cwd=REPO_ROOT, env=build_child_env())


def recipe_boot_install(board: str | None) -> int:
    """The one-time install with a debug probe, rehearsed in Renode (python/embr/renode/boot_install.py)."""
    set_config(CONFIG)
    cmd = [sys.executable, "-B", str(REPO_ROOT / "python/embr/renode/boot_install.py"), *(["--board", board] if board else [])]
    return run_cmd_live(cmd, cwd=REPO_ROOT, env=build_child_env())


def recipe_template(board: str | None) -> int:
    """The starter project, copied elsewhere, built and run (python/embr/renode/template.py)."""
    set_config(CONFIG)
    env = build_child_env()
    if (REPO_ROOT / ".espidf/esp-idf").is_dir():
        env.setdefault("IDF_PATH", str(REPO_ROOT / ".espidf/esp-idf"))
    cmd = [sys.executable, "-B", str(REPO_ROOT / "python/embr/renode/template.py"), *(["--board", board] if board else [])]
    return run_cmd_live(cmd, cwd=REPO_ROOT, env=env)


def recipe_zephyr(install: bool, variant: str | None) -> int:
    """`embr::os` in a Zephyr application, on emulated boards (python/embr/zephyr.py)."""
    set_config(CONFIG)
    cmd = [sys.executable, "-B", str(REPO_ROOT / "python/embr/zephyr.py"), *(["--install"] if install else []),
           *(["--variant", variant] if variant else [])]
    return run_cmd_live(cmd, cwd=REPO_ROOT, env=build_child_env())


def recipe_module_builds(board: str | None) -> int:
    """Every module built alone (`EMBR_MODULES`): on the host, or on @p board, or everywhere (`all`)."""
    specs = CONFIG.boards if board == "all" else [s for s in [CONFIG.find_board(board or "")] if s]
    presets = [str(s.firmware_release_preset) for s in specs]
    if not presets or board == "all":
        presets.insert(0, CONFIG.default_host_preset)
    cmd = [sys.executable, "-B", str(REPO_ROOT / "python/embr/module_builds.py")]
    for preset in presets:
        cmd += ["--preset", preset]
    return run_cmd_live(cmd, cwd=REPO_ROOT, env=build_child_env())


def recipe_notices() -> int:
    """Third-party notices, in the sources and in the built documentation site."""
    return run_cmd_live(
        [sys.executable, "-B", str(REPO_ROOT / "python/embr/check_notices.py"), "--site"],
        cwd=REPO_ROOT,
        env=build_child_env(),
    )


def _fuzz_targets(target: str | None) -> tuple[list[Path], dict[str, Path]]:
    fuzz_bin_dir = REPO_ROOT / "build" / "host-fuzz" / "fuzz"
    corpora: dict[str, Path] = {}
    for corpus_dir in sorted((REPO_ROOT / "src").glob("*/fuzz/corpus/*")):
        if corpus_dir.is_dir():
            corpora[corpus_dir.name] = corpus_dir
    if target:
        exe = fuzz_bin_dir / (f"{target}.exe" if IS_WINDOWS else target)
        return ([exe] if exe.is_file() else []), corpora
    if not fuzz_bin_dir.is_dir():
        return [], corpora
    bins = [
        p
        for p in sorted(fuzz_bin_dir.iterdir())
        if p.is_file() and (p.stat().st_mode & 0o111) and not p.name.endswith(".dSYM")
    ]
    return bins, corpora


def _build_fuzz(target: str | None) -> int:
    if not target:
        return build_preset(CONFIG, "host-fuzz")
    set_config(CONFIG)
    env = build_child_env()
    if run_cmd_live(["cmake", "--preset", "host-fuzz"], cwd=REPO_ROOT, env=env) != 0:
        return 1
    return run_cmd_live(
        ["cmake", "--build", "--preset", "host-fuzz", "--target", target, *parallel_args()],
        cwd=REPO_ROOT,
        env=env,
    )


def recipe_fuzz(target: str | None = None, seconds: int = 30) -> int:
    """Build host-fuzz and run one or all libFuzzer targets."""
    if seconds <= 0:
        print(c_red("--seconds must be positive."))
        return 2
    rc = _build_fuzz(target)
    if rc != 0:
        return rc
    bins, corpora = _fuzz_targets(target)
    if not bins:
        print(c_red(f"No fuzz binary found for {target or 'host-fuzz'} in build/host-fuzz/fuzz/."))
        return 1
    env = build_child_env()
    for exe in bins:
        name = exe.stem
        work_dir = REPO_ROOT / "build" / "host-fuzz" / "work" / name
        art_dir = REPO_ROOT / "build" / "host-fuzz" / "artifacts" / name
        work_dir.mkdir(parents=True, exist_ok=True)
        art_dir.mkdir(parents=True, exist_ok=True)
        cmd = [str(exe), f"-max_total_time={seconds}", f"-artifact_prefix={art_dir}/", str(work_dir)]
        if name in corpora:
            cmd.append(str(corpora[name]))
        print(c_cyan(f"\nFuzzing {name} for {seconds} s..."), flush=True)
        rc = run_cmd_live(cmd, cwd=REPO_ROOT, env=env)
        if rc != 0:
            return rc
    print(c_green(f"\nFuzzed {len(bins)} target(s) cleanly."))
    return 0


def recipe_fuzz_min(target: str | None = None, crash: str | None = None, seconds: int = 30) -> int:
    """Minimize a crash input (--crash) or merge a target's working corpus."""
    if crash and not target:
        print(c_red("--target is required with --crash."))
        return 2
    rc = _build_fuzz(target)
    if rc != 0:
        return rc
    bins, corpora = _fuzz_targets(target)
    if not bins:
        print(c_red(f"No fuzz binary found for {target or 'host-fuzz'} in build/host-fuzz/fuzz/."))
        return 1
    env = build_child_env()
    if crash:
        crash_path = Path(crash).resolve()
        if not crash_path.is_file():
            print(c_red(f"Crash input not found: {crash}"))
            return 1
        exe = bins[0]
        art_dir = REPO_ROOT / "build" / "host-fuzz" / "artifacts" / exe.stem
        art_dir.mkdir(parents=True, exist_ok=True)
        out_path = art_dir / f"minimized-{crash_path.name}"
        print(c_cyan(f"\nMinimizing {crash_path} with {exe.stem}..."), flush=True)
        return run_cmd_live(
            [
                str(exe),
                "-minimize_crash=1",
                f"-max_total_time={seconds}",
                f"-exact_artifact_path={out_path}",
                str(crash_path),
            ],
            cwd=REPO_ROOT,
            env=env,
        )

    merged_any = False
    for exe in bins:
        name = exe.stem
        work_dir = REPO_ROOT / "build" / "host-fuzz" / "work" / name
        sources = [d for d in (work_dir, corpora.get(name)) if d is not None and d.is_dir()]
        if not sources:
            continue
        merged_any = True
        merged_dir = REPO_ROOT / "build" / "host-fuzz" / "merged" / name
        if merged_dir.exists():
            shutil.rmtree(merged_dir)
        merged_dir.mkdir(parents=True, exist_ok=True)
        print(c_cyan(f"\nMerging corpus for {name}..."), flush=True)
        rc = run_cmd_live([str(exe), "-merge=1", str(merged_dir), *[str(s) for s in sources]], cwd=REPO_ROOT, env=env)
        if rc != 0:
            return rc
        count = sum(1 for p in merged_dir.iterdir() if p.is_file())
        print(c_green(f"  Merged {name}: {count} input(s) in {merged_dir.relative_to(REPO_ROOT)}"))
    if not merged_any:
        print(c_red("No corpus directories found to merge."))
        return 1
    return 0


def recipe_gate(preset: str) -> int:
    return run_gate(
        [
            ("format-check", lambda: run_format(CONFIG, check_only=True)),
            (f"build {preset}", lambda: build_preset(CONFIG, preset)),
            (f"ctest {preset}", lambda: run_ctest(CONFIG, preset)),
            (f"{preset} (Ninja) and its tests", lambda: build_and_test_ninja(CONFIG, preset, run_tests=True)),
            ("module-builds", lambda: recipe_module_builds(None)),
            ("boot-coverage", gate_boot_coverage),
            ("lint", lambda: run_lint(CONFIG, preset)),
            ("docs", lambda: run_docs(CONFIG, clean=False, require_dot=False)),
            ("notices", recipe_notices),
            ("versioning", lambda: recipe_versioning("all")),
        ]
    )


def recipe_book() -> RecipeBook:
    """Embr's recipes; a product's script builds its own book the same way."""
    book = RecipeBook(CONFIG.prog)
    register_cmake_recipes(book, CONFIG, preset_attr="preset", test_name="test", build_before_test=True)
    register_quality_recipes(book, CONFIG, preset_attr="preset", docs_clean=False, docs_require_dot=False)
    book.add(
        "renode-boot",
        "Reference firmware + Embr Boot's e2e suite in Renode",
        lambda a: recipe_renode_boot(getattr(a, "board", None)),
    )
    book.add("since", "Every public symbol's @since, and REQUIRES covering each use", lambda _a: recipe_versioning("since"))
    book.add(
        "versioning",
        "@since, the API diff against the last release, the minimum builds",
        lambda _a: recipe_versioning("all"),
    )
    book.add(
        "examples",
        "The example apps in Renode (--board BOARD or all, --example NAME, --thread-safe)",
        lambda a: recipe_examples(getattr(a, "board", None), a.example, a.thread_safe, a.tick_hz, a.no_heap, a.auto_sleep,
                                  a.insight, a.cores),
    )
    book.add(
        "module-builds",
        "Every module built alone: on the host, on --board BOARD, or --board all",
        lambda a: recipe_module_builds(a.board if "--board" in sys.argv else None),
    )
    book.add(
        "os-cost",
        "What each part of embr::os costs in flash and RAM; --write updates src/os/README.md",
        lambda a: recipe_os_cost(a.write),
    )
    book.add(
        "boot-coverage",
        "Whether Embr Boot's host tests take every branch of its core (needs LLVM)",
        lambda _a: recipe_boot_coverage(),
    )
    book.add(
        "boot-stack",
        "Whether half of the bootloader's stack is left at the worst, in Renode (--board NAME or all)",
        lambda a: recipe_boot_stack(a.board),
    )
    book.add(
        "template",
        "The starter project (template/), built and run on this computer and the boards' twins (--board NAME)",
        lambda a: recipe_template(a.board if "--board" in sys.argv else None),
    )
    book.add(
        "zephyr",
        "embr::os in a Zephyr application, in QEMU (--install fetches Zephyr into .zephyr/, --variant NAME)",
        lambda a: recipe_zephyr(a.install, a.variant),
    )
    book.add(
        "boot-install",
        "The one-time install with a debug probe, rehearsed in Renode (--board NAME of an STM32; needs OpenOCD)",
        lambda a: recipe_boot_install(a.board),
    )
    book.add("notices", "Third-party notices, in the sources and the built docs (run docs first)", lambda _a: recipe_notices())
    book.add("gate", "All of the checks, in the order CI runs them", lambda a: recipe_gate(a.preset))
    book.add(
        "fuzz",
        "Build host-fuzz and run libFuzzer targets (--target NAME, --seconds N)",
        lambda a: recipe_fuzz(a.target, a.seconds),
    )
    book.add(
        "fuzz-min",
        "Minimize a crash (--target NAME --crash FILE) or merge a fuzz corpus",
        lambda a: recipe_fuzz_min(a.target, a.crash, a.seconds),
    )
    return book


def _preset_specs(_hp: str, _fp: str, statuses: list[PrereqStatus]) -> list[PresetSpec]:
    pmap = {s.key: s.found for s in statuses}
    has_cmake = pmap.get("cmake", False)
    has_cxx = pmap.get("cxx", False)
    has_ninja = pmap.get("ninja", False)
    has_esp_idf = pmap.get("esp_idf", False)

    def _board_ready(req: tuple[str, ...]) -> bool:
        if not has_cmake:
            return False
        if "esp_idf" in req:
            return has_esp_idf and has_ninja
        return True

    return [
        PresetSpec(
            "host-debug",
            "Host Debug (all Embr libraries, host tools, and unit tests)",
            lambda: bool(find_built_binary("host-debug", "src/boot/tool", "embr_boot_tool")),
            lambda: has_cmake and has_cxx,
        ),
        PresetSpec(
            "host-release",
            "Host Release (-O3 optimized libraries, host tools, and unit tests)",
            lambda: bool(find_built_binary("host-release", "src/boot/tool", "embr_boot_tool")),
            lambda: has_cmake and has_cxx,
        ),
        *(
            PresetSpec(
                preset,
                f"{b.chip_label} Reference Firmware {kind} ELF",
                lambda p=preset: bool(find_built_binary(p, "reference/boot/bootloader", "embr_reference_bootloader.elf")),
                lambda req=b.required_prereqs: _board_ready(req),
            )
            for b in REFERENCE_BOARDS
            for kind, preset in zip(("Debug", "Release"), b.presets)
        ),
    ]


def _render_status(hp: str, fp: str, statuses: list[PrereqStatus]) -> list[str]:
    pmap = {s.key: s.found for s in statuses}
    tools_line = "  Tools:     " + "  ".join(
        [
            status_pill("CMake", pmap.get("cmake", False)),
            status_pill("C++20", pmap.get("cxx", False)),
            status_pill("Ninja", pmap.get("ninja", False), opt=True),
            status_pill("ArmGCC", pmap.get("arm_gcc", False), opt=True),
            status_pill("RiscvGCC", pmap.get("riscv_gcc", False), opt=True),
            status_pill("picotool", pmap.get("picotool", False), opt=True),
            status_pill("ESP-IDF", pmap.get("esp_idf", False), opt=True),
            status_pill("Renode", pmap.get("renode", False), opt=True),
            status_pill("LLVM", pmap.get("llvm", False), opt=True),
            status_pill("Doxygen", pmap.get("docs", False), opt=True),
        ]
    )
    art_line = "  Artifacts: " + "  ".join(
        [
            status_pill("embr_boot_tool", bool(find_built_binary(hp, "src/boot/tool", "embr_boot_tool"))),
            status_pill(
                "ref_bootloader",
                bool(find_built_binary(fp, "reference/boot/bootloader", "embr_reference_bootloader.elf")),
                opt=True,
            ),
            status_pill("docs", CONFIG.docs_index_html.is_file(), opt=True),
        ]
    )
    return [tools_line, art_line]


def _build_items(
    hp: str,
    fp: str,
    statuses: list[PrereqStatus],
    *,
    board: str | None = None,
) -> list[WorkbenchItem]:
    pmap = {s.key: s.found for s in statuses}
    has_llvm = pmap.get("llvm", False)
    has_docs = pmap.get("docs", False)
    has_renode = pmap.get("renode", False)
    return [
        WorkbenchItem(
            key="test",
            section="BUILD & TEST",
            label=f"Build & Run Unit Tests ({hp})",
            description="Configure, build, and run CTest for the active host preset.",
            badge="ready",
            kind="build",
            on_run=lambda: (build_preset(CONFIG, hp) == 0 and run_ctest(CONFIG, hp)),
        ),
        WorkbenchItem(
            key="gate",
            section="BUILD & TEST",
            label=f"Run Local Gate ({hp})",
            description="Run format-check, build + ctest (+ Ninja), lint, docs, and versioning checks.",
            badge="CI parity",
            kind="build",
            on_run=lambda: recipe_gate(hp),
        ),
        WorkbenchItem(
            key="renode-boot",
            section="EMULATION",
            label=f"Run Embr Boot Renode E2E Suite ({board or CONFIG.default_board})",
            description="Build the active board's reference firmware + host tool and run Embr Boot's Renode E2E tests.",
            enabled=has_renode,
            missing_tools=[] if has_renode else ["Renode"],
            badge="ready" if has_renode else "missing Renode",
            on_run=lambda b=board: recipe_renode_boot(b),
        ),
        WorkbenchItem(
            key="format-check",
            section="CODE QUALITY & DOCS",
            label="Check C/C++ Formatting",
            description="Dry-run clang-format + Embr signature rules across src/ and reference/.",
            enabled=has_llvm,
            missing_tools=[] if has_llvm else ["LLVM"],
            badge="ready" if has_llvm else "missing LLVM",
            kind="docs",
            on_run=lambda: run_format(CONFIG, check_only=True),
        ),
        WorkbenchItem(
            key="lint",
            section="CODE QUALITY & DOCS",
            label=f"Run clang-tidy Linter ({hp})",
            description="Run clang-tidy across all C/C++ translation units in compile_commands.json.",
            enabled=has_llvm,
            missing_tools=[] if has_llvm else ["LLVM"],
            badge="ready" if has_llvm else "missing LLVM",
            kind="docs",
            on_run=lambda: run_lint(CONFIG, hp),
        ),
        WorkbenchItem(
            key="docs",
            section="CODE QUALITY & DOCS",
            label="Build Strict Doxygen HTML Docs",
            description="Run Doxygen (warnings are errors).",
            enabled=has_docs,
            missing_tools=[] if has_docs else ["Doxygen + Graphviz"],
            badge="ready" if has_docs else "missing Doxygen",
            kind="docs",
            on_run=lambda: run_docs(CONFIG, clean=False, require_dot=False),
        ),
        WorkbenchItem(
            key="versioning",
            section="CODE QUALITY & DOCS",
            label="Run Versioning Checks (@since, API diff, min-builds)",
            description="Verify every public symbol's @since tag, API diff vs last release, and minimum builds.",
            badge="ready",
            kind="docs",
            on_run=lambda: recipe_versioning("all"),
        ),
    ]


def workbench_app() -> WorkbenchApp:
    app: WorkbenchApp

    def build_items(hp: str, fp: str, statuses: list[PrereqStatus]) -> list[WorkbenchItem]:
        return _build_items(hp, fp, statuses, board=app.active_board)

    def configure_parser(parser: argparse.ArgumentParser) -> None:
        parser.add_argument("--target", default=None, help="Fuzz target name for --run fuzz / fuzz-min")
        parser.add_argument("--example", default=None, help="Only this example for --run examples")
        parser.add_argument("--thread-safe", action="store_true", help="Build --run examples with EMBR_HAL_THREAD_SAFE")
        parser.add_argument("--tick-hz", type=int, help="Build --run examples with this kernel tick rate (default 1000)")
        parser.add_argument("--no-heap", action="store_true", help="Build --run examples with a FreeRTOS without a heap")
        parser.add_argument("--cores", type=int, choices=(1, 2), default=1,
                            help="Build --run examples with a kernel on both cores (the Pico 2)")
        parser.add_argument("--insight", action="store_true",
                            help="Build --run examples with EMBR_OS_CPU_STATS and a trace header, for os_parts")
        parser.add_argument("--auto-sleep", action="store_true",
                            help="Build --run examples with ESP-IDF's automatic light sleep, for os_sleep")
        parser.add_argument("--install", action="store_true", help="Fetch Zephyr first for --run zephyr")
        parser.add_argument("--variant", default=None, help="Only this variant for --run zephyr")
        parser.add_argument("--write", action="store_true", help="Update the table for --run os-cost")
        parser.add_argument("--seconds", type=int, default=30, help="Seconds per target for --run fuzz (default: 30)")
        parser.add_argument("--crash", default=None, help="Crash input file to minimize with --run fuzz-min")

    app = WorkbenchApp(
        config=CONFIG,
        prereqs=PREREQS,
        recipes=recipe_book(),
        build_items=build_items,
        render_status=_render_status,
        preset_specs=_preset_specs,
        has_firmware_presets=True,
        startup_prereq_check=False,
        bare_mode="list",
        preset_arg_name="--preset",
        configure_parser=configure_parser,
        description=__doc__ or "",
    )
    return app


def main(argv: list[str] | None = None) -> int:
    return workbench_app().main(argv)


if __name__ == "__main__":
    sys.exit(workbench_app().run_cli())
