#!/usr/bin/env python3
"""The starter project (template/), as somebody would use it who has only that folder: copied to an
empty place, built with its own presets, run on this computer and on each board's twin.

Only where Embr comes from differs: this checkout, instead of a release.

  python3 python/embr/renode/template.py [--board BOARD]
"""

from __future__ import annotations

import argparse
import json
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path
from typing import Optional

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from embr.e2e import find_renode  # noqa: E402
from embr.renode.examples import TWINS, run_example  # noqa: E402

ROOT = Path(__file__).resolve().parents[3]
TEMPLATE = ROOT / "template"
#: The average of what the program's stand-in for a sensor says, three times in a row.
REPORTS = [f"{number}: average 24 degrees" for number in (9, 19, 29)]


def judge(console: str) -> Optional[str]:
    if all(line in console for line in REPORTS):
        return "ok"
    return "not started" if "can't start" in console else None


def problem_on(preset: str, board: str, project: Path) -> Optional[str]:
    """Builds @p project with @p preset, and runs it. None if it does what it should."""
    for command in (["cmake", "--preset", preset, f"-DFETCHCONTENT_SOURCE_DIR_EMBR={ROOT}"],
                    ["cmake", "--build", "--preset", preset, "--parallel"]):
        result = subprocess.run(command, cwd=project, capture_output=True, text=True)
        if result.returncode != 0:
            print((result.stdout + result.stderr)[-4000:])
            return "it doesn't build"
        warnings = re.findall(r"^.*warning:.*$", result.stdout + result.stderr, re.M | re.I)
        if warnings:
            return f"it builds with a warning: {warnings[0]}"
    if board == "computer":
        tested = subprocess.run(["ctest", "--preset", preset], cwd=project, capture_output=True, text=True)
        return None if tested.returncode == 0 else tested.stdout[-2000:]
    with tempfile.TemporaryDirectory(prefix="embr-template-run-") as work:
        said, result = run_example(find_renode(ROOT), board, TWINS[board], None,
                                   project / "build" / preset / f"my_product{'-full.bin' if TWINS[board].esp else '.elf'}",
                                   Path(work), [], judge)
    if said != "ok":
        return f"{said or 'no reports'}\n--- console\n{result.console[-2000:]}\n--- Renode\n{result.log[-2000:]}"
    return None


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    presets = {p["name"]: p["cacheVariables"]["BOARD"]
               for p in json.loads((TEMPLATE / "CMakePresets.json").read_text())["configurePresets"]}
    parser.add_argument("--board", choices=[*presets.values(), "all"], default="all")
    args = parser.parse_args()

    failed = 0
    with tempfile.TemporaryDirectory(prefix="embr-template-") as folder:
        project = Path(folder) / "my_product"
        shutil.copytree(TEMPLATE, project, ignore=shutil.ignore_patterns("build"))
        for preset, board in presets.items():
            if args.board in (board, "all"):
                problem = problem_on(preset, board, project)
                print(f"  {'ok  ' if problem is None else 'FAIL'} {preset}{': ' + problem if problem else ''}", flush=True)
                failed += problem is not None
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
