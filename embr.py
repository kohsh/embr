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
    PrereqStatus,
    build_child_env,
    find_built_binary,
    run_cmd_live,
)
from embr.workbench.tui import c_cyan  # noqa: E402

CONFIG = WorkbenchConfig(
    repo_root=REPO_ROOT,
    title="Embr",
    prog="python3 embr.py",
    host_presets=("host-debug", "host-release"),
    firmware_presets=(
        "firmware-debug",
        "firmware-release",
        "firmware-g474-debug",
        "firmware-g474-release",
        "firmware-pico2-arm-debug",
        "firmware-pico2-arm-release",
        "firmware-pico2-riscv-debug",
        "firmware-pico2-riscv-release",
        "firmware-esp32p4-debug",
        "firmware-esp32p4-release",
        "firmware-esp32s3-debug",
        "firmware-esp32s3-release",
    ),
    default_host_preset="host-debug",
    default_firmware_preset="firmware-debug",
    boards=(
        BoardPresetSpec(
            name="stm32f411ce_blackpill",
            label="Black Pill STM32F411CE",
            firmware_debug_preset="firmware-debug",
            firmware_release_preset="firmware-release",
            bootloader_board="stm32f411ce_blackpill",
            required_prereqs=("arm_gcc",),
        ),
        BoardPresetSpec(
            name="stm32g474ce_weact",
            label="WeAct STM32G474CE",
            firmware_debug_preset="firmware-g474-debug",
            firmware_release_preset="firmware-g474-release",
            bootloader_board="stm32g474ce_weact",
            required_prereqs=("arm_gcc",),
        ),
        BoardPresetSpec(
            name="rp2350_pico2_arm",
            label="Pico 2 RP2350 (ARM)",
            firmware_debug_preset="firmware-pico2-arm-debug",
            firmware_release_preset="firmware-pico2-arm-release",
            bootloader_board="rp2350_pico2_arm",
            required_prereqs=("arm_gcc", "picotool"),
        ),
        BoardPresetSpec(
            name="rp2350_pico2_riscv",
            label="Pico 2 RP2350 (RISC-V)",
            firmware_debug_preset="firmware-pico2-riscv-debug",
            firmware_release_preset="firmware-pico2-riscv-release",
            bootloader_board="rp2350_pico2_riscv",
            required_prereqs=("riscv_gcc", "picotool"),
        ),
        BoardPresetSpec(
            name="esp32p4_pico",
            label="Waveshare ESP32-P4-Pico",
            firmware_debug_preset="firmware-esp32p4-debug",
            firmware_release_preset="firmware-esp32p4-release",
            bootloader_board="esp32p4_pico",
            required_prereqs=("esp_idf",),
        ),
        BoardPresetSpec(
            name="esp32s3_feather",
            label="Adafruit ESP32-S3 Feather",
            firmware_debug_preset="firmware-esp32s3-debug",
            firmware_release_preset="firmware-esp32s3-release",
            bootloader_board="esp32s3_feather",
            required_prereqs=("esp_idf",),
        ),
    ),
    default_board="stm32f411ce_blackpill",
    format_roots=("src", "reference"),
    lint_roots=("src", "reference"),
    lint_shard_env="EMBR_LINT_SHARD",
)

PREREQS = PrereqRegistry().add_standard(
    ("git", "cmake", "cxx", "arm_gcc", "riscv_gcc", "picotool", "renode", "docs", "llvm"),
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


def recipe_gate(preset: str) -> int:
    return run_gate(
        [
            ("format-check", lambda: run_format(CONFIG, check_only=True)),
            (f"build {preset}", lambda: build_preset(CONFIG, preset)),
            (f"ctest {preset}", lambda: run_ctest(CONFIG, preset)),
            (f"{preset} (Ninja) and its tests", lambda: build_and_test_ninja(CONFIG, preset, run_tests=True)),
            ("lint", lambda: run_lint(CONFIG, preset)),
            ("docs", lambda: run_docs(CONFIG, clean=False, require_dot=False)),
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
    book.add("gate", "All of the checks, in the order CI runs them", lambda a: recipe_gate(a.preset))
    return book


def _preset_specs(_hp: str, _fp: str, statuses: list[PrereqStatus]) -> list[PresetSpec]:
    pmap = {s.key: s.found for s in statuses}
    has_cmake = pmap.get("cmake", False)
    has_cxx = pmap.get("cxx", False)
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
        PresetSpec(
            "firmware-debug",
            "STM32F411CE Reference Firmware Debug ELF",
            lambda: bool(find_built_binary("firmware-debug", "reference/boot/bootloader", "embr_reference_bootloader.elf")),
            lambda: has_cmake,
        ),
        PresetSpec(
            "firmware-release",
            "STM32F411CE Reference Firmware Release ELF",
            lambda: bool(find_built_binary("firmware-release", "reference/boot/bootloader", "embr_reference_bootloader.elf")),
            lambda: has_cmake,
        ),
        PresetSpec(
            "firmware-g474-debug",
            "STM32G474CE Reference Firmware Debug ELF",
            lambda: bool(
                find_built_binary("firmware-g474-debug", "reference/boot/bootloader", "embr_reference_bootloader.elf")
            ),
            lambda: has_cmake,
        ),
        PresetSpec(
            "firmware-g474-release",
            "STM32G474CE Reference Firmware Release ELF",
            lambda: bool(
                find_built_binary("firmware-g474-release", "reference/boot/bootloader", "embr_reference_bootloader.elf")
            ),
            lambda: has_cmake,
        ),
        PresetSpec(
            "firmware-pico2-arm-debug",
            "RP2350 Pico 2 (ARM) Reference Firmware Debug ELF",
            lambda: bool(
                find_built_binary(
                    "firmware-pico2-arm-debug", "reference/boot/bootloader", "embr_reference_bootloader.elf"
                )
            ),
            lambda: has_cmake,
        ),
        PresetSpec(
            "firmware-pico2-arm-release",
            "RP2350 Pico 2 (ARM) Reference Firmware Release ELF",
            lambda: bool(
                find_built_binary(
                    "firmware-pico2-arm-release", "reference/boot/bootloader", "embr_reference_bootloader.elf"
                )
            ),
            lambda: has_cmake,
        ),
        PresetSpec(
            "firmware-pico2-riscv-debug",
            "RP2350 Pico 2 (RISC-V) Reference Firmware Debug ELF",
            lambda: bool(
                find_built_binary(
                    "firmware-pico2-riscv-debug", "reference/boot/bootloader", "embr_reference_bootloader.elf"
                )
            ),
            lambda: has_cmake,
        ),
        PresetSpec(
            "firmware-pico2-riscv-release",
            "RP2350 Pico 2 (RISC-V) Reference Firmware Release ELF",
            lambda: bool(
                find_built_binary(
                    "firmware-pico2-riscv-release", "reference/boot/bootloader", "embr_reference_bootloader.elf"
                )
            ),
            lambda: has_cmake,
        ),
        PresetSpec(
            "firmware-esp32p4-debug",
            "ESP32-P4 Reference Firmware Debug ELF",
            lambda: bool(
                find_built_binary(
                    "firmware-esp32p4-debug", "reference/boot/bootloader", "embr_reference_bootloader.elf"
                )
            ),
            lambda: has_cmake,
        ),
        PresetSpec(
            "firmware-esp32p4-release",
            "ESP32-P4 Reference Firmware Release ELF",
            lambda: bool(
                find_built_binary(
                    "firmware-esp32p4-release", "reference/boot/bootloader", "embr_reference_bootloader.elf"
                )
            ),
            lambda: has_cmake,
        ),
        PresetSpec(
            "firmware-esp32s3-debug",
            "ESP32-S3 Reference Firmware Debug ELF",
            lambda: bool(
                find_built_binary(
                    "firmware-esp32s3-debug", "reference/boot/bootloader", "embr_reference_bootloader.elf"
                )
            ),
            lambda: has_cmake,
        ),
        PresetSpec(
            "firmware-esp32s3-release",
            "ESP32-S3 Reference Firmware Release ELF",
            lambda: bool(
                find_built_binary(
                    "firmware-esp32s3-release", "reference/boot/bootloader", "embr_reference_bootloader.elf"
                )
            ),
            lambda: has_cmake,
        ),
    ]


def _render_status(hp: str, fp: str, statuses: list[PrereqStatus]) -> list[str]:
    pmap = {s.key: s.found for s in statuses}
    tools_line = "  Tools:     " + "  ".join(
        [
            status_pill("CMake", pmap.get("cmake", False)),
            status_pill("C++20", pmap.get("cxx", False)),
            status_pill("ArmGCC", pmap.get("arm_gcc", False), opt=True),
            status_pill("RiscvGCC", pmap.get("riscv_gcc", False), opt=True),
            status_pill("picotool", pmap.get("picotool", False), opt=True),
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
            label="Run Embr Boot Renode E2E Suite",
            description="Build reference firmware + host tool and run Embr Boot's end-to-end Renode tests.",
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
        description=__doc__ or "",
    )
    return app


def main(argv: list[str] | None = None) -> int:
    return workbench_app().main(argv)


if __name__ == "__main__":
    sys.exit(workbench_app().run_cli())
