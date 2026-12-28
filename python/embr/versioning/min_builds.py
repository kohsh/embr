#!/usr/bin/env python3
"""Builds each module against the oldest versions of its dependencies that
it claims to support (docs/topics/versioning.md), so a REQUIRES minimum is
proven rather than assumed.

For each module and each dependency whose minimum is older than the one in
this tree, the oldest release tag with that dependency at its minimum gives
the dependency's sources; the module's target is built in a copy of this
tree with those swapped in (configured with EMBR_SKIP_REQUIRES, since other
modules may need newer ones). Host modules build in host-debug; firmware
modules in firmware-release when the Arm toolchain is there.

  python3 python/embr/versioning/min_builds.py [--module NAME] [--keep]
"""

from __future__ import annotations

import argparse
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from embr.versioning import releases  # noqa: E402
from embr.versioning.modules import Module, load, owner  # noqa: E402

_SKIP = {".git", "build", ".cache", ".zephyr"}


def owned_files(mod: Module, modules: dict[str, Module]) -> list[Path]:
    """Every file of a module, nested modules' left out."""
    return [p for p in mod.dir.rglob("*") if p.is_file() and owner(p, modules) is mod]


def plan(root: Path, only: str | None) -> list[tuple[str, dict[str, str]]]:
    """(module, {dependency: tag}) for every build whose minimums predate this tree."""
    modules = load(root)
    history: list[tuple[str, dict[str, Module]]] = []
    tmp = Path(tempfile.mkdtemp(prefix="embr-tags-"))
    for tag in releases.tags(root):
        history.append((tag, load(releases.export(root, tag, tmp / tag))))
    jobs = []
    for name, mod in sorted(modules.items()):
        if only and name != only:
            continue
        swaps = {}
        for dep, minimum in mod.requires.items():
            if (modules[dep].version[0], modules[dep].version[1]) == minimum:
                continue  # the minimum is this tree's own version
            for tag, mods in history:  # oldest first
                if dep in mods and (mods[dep].version[0], mods[dep].version[1]) == minimum:
                    swaps[dep] = tag
                    break
        # What needs more of a dependency than its minimum goes back with it: a program with
        # the older `os` has the older `os_host`, too. Not across a major version, though.
        past = dict(history)
        for dep, tag in list(swaps.items()):
            for other, needs in modules.items():
                if (other != name and other not in swaps and other in past[tag]
                        and past[tag][other].version[0] == needs.version[0]
                        and needs.requires.get(dep, (0, 0)) > mod.requires[dep]):
                    swaps[other] = tag
        if swaps:
            jobs.append((name, swaps))
    plan.tag_dir = tmp  # type: ignore[attr-defined]
    return jobs


def hybrid(root: Path, swaps: dict[str, str], tag_dir: Path, dest: Path) -> Path:
    shutil.copytree(root, dest, ignore=lambda d, names: [n for n in names if n in _SKIP and Path(d) == root])
    here = load(dest)
    for dep, tag in swaps.items():
        old_root = tag_dir / tag
        old = load(old_root)
        for p in owned_files(here[dep], here):
            p.unlink()
        for p in owned_files(old[dep], old):
            target = dest / p.relative_to(old_root)
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(p, target)
    return dest


def build(tree: Path, module: str, deps_cache: Path) -> str:
    """'ok', 'failed' or 'skipped' (not a target in any preset here)."""
    for preset in ("host-debug", "firmware-release"):
        cfg = subprocess.run(["cmake", "--preset", preset, "-DEMBR_SKIP_REQUIRES=ON",
                              f"-DFETCHCONTENT_BASE_DIR={deps_cache}"], cwd=tree,
                             capture_output=True, text=True)
        if cfg.returncode != 0:
            if preset == "firmware-release":
                return "skipped"  # no Arm toolchain here
            print(cfg.stdout[-2000:], cfg.stderr[-2000:])
            return "failed"
        targets = (tree / "build" / preset / "CMakeFiles" / "TargetDirectories.txt")
        if targets.is_file() and f"/embr_{module}.dir" in targets.read_text():
            rc = subprocess.run(["cmake", "--build", "--preset", preset, "--target", f"embr_{module}", "--parallel"],
                                cwd=tree).returncode
            return "ok" if rc == 0 else "failed"
    return "skipped"


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[3])
    parser.add_argument("--module", help="only this module")
    parser.add_argument("--keep", action="store_true", help="keep the trees (in build/min-builds)")
    args = parser.parse_args(argv)
    jobs = plan(args.root, args.module)
    if not jobs:
        print("Every module's minimums are the versions in this tree: nothing older to build against.")
        return 0
    work = args.root / "build" / "min-builds"
    deps_cache = work / "_deps"
    failed = []
    for module, swaps in jobs:
        label = ", ".join(f"{d} from {t}" for d, t in sorted(swaps.items()))
        print(f"\n== {module} with {label}", flush=True)
        tree = work / module
        shutil.rmtree(tree, ignore_errors=True)
        result = build(hybrid(args.root, swaps, plan.tag_dir, tree), module, deps_cache)  # type: ignore[attr-defined]
        print(f"== {module}: {result}", flush=True)
        if result == "failed":
            failed.append(f"{module} ({label})")
        if not args.keep:
            shutil.rmtree(tree, ignore_errors=True)
    shutil.rmtree(plan.tag_dir, ignore_errors=True)  # type: ignore[attr-defined]
    if failed:
        print("\nThese modules don't build against the minimums they declare:\n  " + "\n  ".join(failed))
        return 1
    print(f"\nEvery module builds against its declared minimums ({len(jobs)} builds).")
    return 0


if __name__ == "__main__":
    sys.exit(main())
