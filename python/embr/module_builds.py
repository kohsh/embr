#!/usr/bin/env python3
"""Builds every module on its own (`EMBR_MODULES=<module>`), so that a module's
REQUIRES name all it needs, and a product that lists only that module builds
(docs/topics/versioning.md, "Module selection").

A full configure of the preset says which modules exist for its backend. Each
is then configured alone, with that configure's downloads, and its own library
is built, with those of the modules it requires.

  python3 python/embr/module_builds.py [--preset PRESET]... [--module NAME]...
"""

from __future__ import annotations

import argparse
import shutil
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
LIST_FILE = "embr_modules.txt"


def run(cmd: list[str], log: Path) -> bool:
    """Runs @p cmd in the repository with its output in @p log."""
    with log.open("w", encoding="utf-8") as out:
        return subprocess.run(cmd, cwd=ROOT, stdout=out, stderr=subprocess.STDOUT, check=False).returncode == 0


def tail(log: Path, lines: int = 25) -> str:
    return "\n".join(log.read_text(encoding="utf-8", errors="replace").splitlines()[-lines:])


def read_modules(build: Path) -> dict[str, str]:
    """Each module in a configured build, and its library's CMake type."""
    pairs = (line.split() for line in (build / LIST_FILE).read_text(encoding="utf-8").splitlines() if line)
    return {name: kind for name, kind in pairs}


def check_preset(preset: str, only: list[str], work: Path) -> list[str]:
    """Builds the preset's modules one by one and returns those that failed."""
    base = work / preset / "all"
    base.mkdir(parents=True, exist_ok=True)
    log = work / preset / "all.log"
    configure = ["cmake", "--preset", preset, "-G", "Ninja"]
    if not run([*configure, "-B", str(base), "-DEMBR_BUILD_TESTS=OFF"], log):
        print(f"{preset}: the full configure failed\n{tail(log)}")
        return [f"{preset}: configure"]
    modules = read_modules(base)
    # One HAL peripheral alone, too: its backend with that and nothing else.
    backend = next((name for name in modules if name.startswith("hal_")), None)
    folder = ROOT / "src/hal" / (backend or "").removeprefix("hal_") / "peripherals"
    peripherals = {f"hal_{p.stem}": backend for p in folder.glob("*.cmake")}
    failed = []
    for name in sorted(set(only) & {*modules, *peripherals} if only else {*modules, *peripherals}):
        target = peripherals.get(name) or name
        started = time.monotonic()
        build = work / preset / name
        shutil.rmtree(build, ignore_errors=True)
        log = work / preset / f"{name}.log"
        # A static library needs the headers of what it links, not its objects: without
        # CMAKE_OPTIMIZE_DEPENDENCIES, each module on the ESP32s built all of ESP-IDF first.
        ok = run([*configure, "-B", str(build), f"-DEMBR_MODULES={name}",
                  f"-DFETCHCONTENT_BASE_DIR={base / '_deps'}", "-DCMAKE_OPTIMIZE_DEPENDENCIES=ON"], log)
        # An interface library has nothing to build: that it configures is the check.
        if ok and modules[target] == "STATIC_LIBRARY":
            libraries = [f"embr_{m}" for m, kind in read_modules(build).items() if kind == "STATIC_LIBRARY"]
            ok = run(["cmake", "--build", str(build), "--target", *libraries], log)
        count = len(read_modules(build)) if ok else 0
        print(f"  {'ok  ' if ok else 'FAIL'} {preset} {name}: {count} of {len(modules)} modules, "
              f"{time.monotonic() - started:.0f} s", flush=True)
        if ok:
            shutil.rmtree(build, ignore_errors=True)
        else:
            print(tail(log))
            failed.append(f"{preset}: {name}")
    return failed


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--preset", action="append", help="default: host-debug")
    parser.add_argument("--module", action="append", default=[], help="only this module")
    args = parser.parse_args()
    failed: list[str] = []
    for preset in args.preset or ["host-debug"]:
        failed += check_preset(preset, args.module, ROOT / "build/module-builds")
    if failed:
        print("Modules that don't build alone:\n  " + "\n  ".join(failed))
        return 1
    print("Every module builds alone.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
