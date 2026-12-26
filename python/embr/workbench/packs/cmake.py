"""Reusable CMake build, CTest, Ninja parity, and preset-bundle recipes."""

from __future__ import annotations

import shutil
from typing import Mapping, Optional, Sequence

from embr.workbench.config import BoardPresetSpec, WorkbenchConfig
from embr.workbench.recipes import RecipeBook
from embr.workbench.tools import (
    IS_WINDOWS,
    build_child_env,
    configure_and_build_preset,
    run_cmd_live,
    set_config,
)
from embr.workbench.tui import c_cyan, c_yellow


def build_preset(config: WorkbenchConfig, preset: str) -> int:
    """Configure and build CMake @p preset, returning 0 on success and 1 on failure."""
    set_config(config)
    return 0 if configure_and_build_preset(preset) else 1


def run_ctest(config: WorkbenchConfig, preset: str, label: str = "") -> int:
    """Run CTest for @p preset (optionally restricted to @p label)."""
    set_config(config)
    if not any((config.repo_root / "build" / preset).glob("CTestTestfile.cmake")):
        print(c_yellow(f"  {preset} isn't built yet: `{config.prog} --build {preset}` first."))
        return 1
    cmd = ["ctest", "--preset", preset, "--output-on-failure", "--no-tests=error"]
    if label:
        cmd += ["--label-regex", label]
    return run_cmd_live(cmd, cwd=config.repo_root, env=build_child_env())


def build_and_test_ninja(config: WorkbenchConfig, preset: str, *, run_tests: bool = True) -> int:
    """Build @p preset again with Ninja in `build/<preset>-ninja` (and run CTest when requested).

    Skips cleanly (exit 0) when Ninja is not installed on the current machine.
    """
    set_config(config)
    env = build_child_env()
    if not shutil.which("ninja", path=env.get("PATH")):
        print(c_yellow("  Ninja not found: skipping the Ninja build (CI runs it)."))
        return 0
    build_dir = str(config.repo_root / "build" / f"{preset}-ninja")
    print(c_cyan(f"\nBuilding {preset} with Ninja..."))
    for cmd in (
        ["cmake", "--preset", preset, "-G", "Ninja", "-B", build_dir],
        ["cmake", "--build", build_dir, "--parallel"],
    ):
        if run_cmd_live(cmd, cwd=config.repo_root, env=env) != 0:
            return 1
    if run_tests:
        return run_cmd_live(
            ["ctest", "--test-dir", build_dir, "--output-on-failure", "--parallel"],
            cwd=config.repo_root,
            env=env,
        )
    return 0


def resolve_build_bundle(
    bundle: str,
    *,
    host_presets: Sequence[str] = ("host-debug", "host-release"),
    firmware_presets: Sequence[str] = ("firmware-debug", "firmware-release"),
    boards: Sequence[BoardPresetSpec] = (),
    extra_bundles: Optional[Mapping[str, Sequence[str]]] = None,
) -> list[str]:
    """Expand a named `--build` bundle (or comma-separated preset list) into preset names."""
    if extra_bundles and bundle in extra_bundles:
        return list(extra_bundles[bundle])
    if bundle == "standard":
        out: list[str] = []
        if host_presets:
            out.append(host_presets[0])
        if firmware_presets:
            out.append(firmware_presets[0])
        return out
    if bundle == "all":
        base_host = [p for p in host_presets if not p.endswith(("-asan", "-tsan"))]
        return list(base_host) + list(firmware_presets)
    if bundle == "everything":
        presets = [p for p in host_presets if not (IS_WINDOWS and p.endswith(("-asan", "-tsan")))]
        return presets + list(firmware_presets)
    if bundle == "host":
        return [host_presets[0]] if host_presets else []
    if bundle == "firmware":
        return [firmware_presets[0]] if firmware_presets else []
    if bundle == "firmware-all":
        if boards:
            seen: set[str] = set()
            fw_all: list[str] = []
            for b in boards:
                for p in (b.firmware_debug_preset, b.firmware_release_preset):
                    if p and p not in seen:
                        seen.add(p)
                        fw_all.append(p)
            return fw_all
        return list(firmware_presets)
    return [p.strip() for p in bundle.split(",") if p.strip()]


def register_cmake_recipes(
    book: RecipeBook,
    config: WorkbenchConfig,
    *,
    preset_attr: str = "host_preset",
    include_build: bool = True,
    include_test: bool = True,
    test_name: str = "ctest",
    build_before_test: bool = False,
) -> None:
    """Register standard CMake `build` and `test`/`ctest` recipes into @p book."""
    if include_build:
        book.add(
            "build",
            "Configure and build a preset",
            lambda a: build_preset(config, getattr(a, preset_attr)),
        )
    if include_test:

        def _run_test(args: object) -> int:
            preset = getattr(args, preset_attr)
            if build_before_test:
                rc = build_preset(config, preset)
                if rc != 0:
                    return rc
            return run_ctest(config, preset)

        help_text = (
            "Build and run the unit tests"
            if build_before_test
            else "Run Host CTest Suite (all unit & integration tests)"
        )
        book.add(test_name, help_text, _run_test)
