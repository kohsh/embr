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
  python3 embr.py --run gate           # format-check, test, lint, docs and since, as CI runs them

Options: --preset <name> picks the host preset; --list-recipes lists them;
--no-color plain output. The recipes are a RecipeBook (embr.workbench).
EMBR_LINT_SHARD=K/N lints every Nth file from the Kth (CI splits lint that way).
Standard library only, so it runs from a fresh checkout or a consumer's fetch.
"""

from __future__ import annotations

import argparse
import json
import os
import platform
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.dont_write_bytecode = True

REPO_ROOT = Path(__file__).resolve().parent
sys.path.insert(0, str(REPO_ROOT / "python"))
from embr.workbench.recipes import RecipeBook  # noqa: E402
IS_WINDOWS = platform.system() == "Windows"
IS_MACOS = platform.system() == "Darwin"
LINT_ROOTS = ("src", "reference", "tests")
USE_COLOR = sys.stdout.isatty()


def _color(code: str, text: str) -> str:
    return f"\033[{code}m{text}\033[0m" if USE_COLOR else text


def info(text: str) -> None:
    print(_color("36", text), flush=True)


def ok(text: str) -> None:
    print(_color("32", f"  {text}"), flush=True)


def fail(text: str) -> None:
    print(_color("31", f"  {text}"), flush=True)


def run(cmd: list[str]) -> int:
    print(_color("2", "  $ " + " ".join(cmd)), flush=True)
    return subprocess.run(cmd, cwd=REPO_ROOT).returncode


def find_tool(name: str) -> str | None:
    """A tool on PATH, preferring Homebrew's LLVM on macOS (Apple's has no clang-tidy)."""
    exe = f"{name}.exe" if IS_WINDOWS else name
    if IS_MACOS:
        for cand in (f"/opt/homebrew/opt/llvm/bin/{exe}", f"/usr/local/opt/llvm/bin/{exe}",
                     f"/opt/homebrew/bin/{exe}", f"/usr/local/bin/{exe}"):
            if Path(cand).is_file():
                return cand
    found = shutil.which(name)
    if found:
        return found
    if IS_WINDOWS:
        for cand in (rf"C:\Program Files\LLVM\bin\{exe}", rf"C:\Program Files\doxygen\bin\{exe}"):
            if Path(cand).is_file():
                return cand
    return None


def recipe_build(preset: str) -> int:
    info(f"\nBuilding {preset}...")
    if run(["cmake", "--preset", preset]) != 0:
        return 1
    return run(["cmake", "--build", "--preset", preset, "--parallel"])


def recipe_test(preset: str) -> int:
    rc = recipe_build(preset)
    if rc != 0:
        return rc
    info(f"\nTesting {preset}...")
    return run(["ctest", "--preset", preset])


def recipe_ninja(preset: str) -> int:
    """@p preset again with Ninja, in build/<preset>-ninja, and its tests, as
    CI does; skipped (with a note) when Ninja isn't installed."""
    if not shutil.which("ninja"):
        info("\nNinja not found: skipping the Ninja build (CI runs it).")
        return 0
    build_dir = str(REPO_ROOT / "build" / f"{preset}-ninja")
    info(f"\nBuilding {preset} with Ninja...")
    for cmd in (["cmake", "--preset", preset, "-G", "Ninja", "-B", build_dir],
                ["cmake", "--build", build_dir, "--parallel"],
                ["ctest", "--test-dir", build_dir, "--output-on-failure", "--parallel"]):
        if run(cmd) != 0:
            return 1
    return 0


def recipe_format(check_only: bool) -> int:
    cf = find_tool("clang-format")
    if not cf:
        fail("clang-format not found (LLVM 23: `pip install clang-format==23.1.5`, or Homebrew's llvm).")
        return 1
    info(f"\n{'Checking' if check_only else 'Formatting'} C/C++ files with {cf}...")
    cmd = [sys.executable, "-B", str(REPO_ROOT / "python/embr/format_code.py"), "--clang-format", cf]
    if check_only:
        cmd.append("--check")
    rc = subprocess.run(cmd, cwd=REPO_ROOT).returncode
    if rc == 0:
        ok("All C/C++ files match style rules." if check_only else "Formatted.")
    elif check_only:
        fail("Formatting differences: run `python3 embr.py --run format`.")
    return rc


def recipe_lint(preset: str) -> int:
    ct = find_tool("clang-tidy")
    if not ct:
        fail("clang-tidy not found (LLVM 23: `pip install clang-tidy==23.1.6`, or Homebrew's llvm).")
        return 1
    build_dir = REPO_ROOT / "build" / preset
    compdb = build_dir / "compile_commands.json"
    if not compdb.is_file() and recipe_build(preset) != 0:
        return 1
    roots = [(REPO_ROOT / r).resolve() for r in LINT_ROOTS]
    files = sorted({Path(e["file"]).resolve() for e in json.loads(compdb.read_text(encoding="utf-8"))
                    if Path(e["file"]).suffix in (".c", ".cpp")
                    and any(r in Path(e["file"]).resolve().parents for r in roots)})
    shard = os.environ.get("EMBR_LINT_SHARD", "").strip()
    if shard:
        try:
            k, n = (int(x) for x in shard.split("/"))
            if not 1 <= k <= n:
                raise ValueError
        except ValueError:
            fail(f"EMBR_LINT_SHARD must be K/N with 1 <= K <= N, not {shard!r}.")
            return 1
        files = files[k - 1::n]
    info(f"\nLinting {len(files)} translation units with {ct} ({preset})...")

    def tidy(path: Path) -> subprocess.CompletedProcess:
        return subprocess.run([ct, "--quiet", "-p", str(build_dir), str(path)], cwd=REPO_ROOT,
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")

    rc = 0
    with ThreadPoolExecutor(max_workers=os.cpu_count() or 1) as pool:
        for i, (path, result) in enumerate(zip(files, pool.map(tidy, files)), 1):
            print(_color("2", f"  [{i:02d}/{len(files):02d}] {path.relative_to(REPO_ROOT).as_posix()}"))
            if result.stdout.strip():
                print(result.stdout.rstrip(), flush=True)
            rc = rc or result.returncode
    if rc == 0:
        ok(f"clang-tidy passed on {len(files)} translation units.")
    return rc


def recipe_docs() -> int:
    dox = find_tool("doxygen")
    if not dox:
        fail("doxygen not found (and Graphviz for the diagrams).")
        return 1
    info("\nBuilding the documentation (warnings are errors)...")
    (REPO_ROOT / "build/docs").mkdir(parents=True, exist_ok=True)
    rc = run([dox, "Doxyfile"])
    if rc == 0:
        ok(f"Doxygen HTML built cleanly (0 warnings): {REPO_ROOT / 'build/docs/html/index.html'}")
    return rc


def recipe_renode_boot() -> int:
    """Builds the reference firmware (firmware-release) and the host tool
    (host-debug), then runs Embr Boot's end-to-end suite in Renode."""
    for preset in ("firmware-release", "host-debug"):
        rc = recipe_build(preset)
        if rc != 0:
            return rc
    info("\nRunning Embr Boot's end-to-end suite in Renode...")
    return run([sys.executable, str(REPO_ROOT / "python/embr/renode/boot_e2e.py")])


def recipe_versioning(step: str = "all") -> int:
    """The versioning checks (docs/topics/versioning.md): `since` alone, or all three."""
    scripts = {"since": "check_since.py", "api-diff": "api_diff.py", "min-builds": "min_builds.py"}
    for name, script in scripts.items():
        if step not in ("all", name):
            continue
        info(f"\nVersioning: {name}...")
        rc = run([sys.executable, str(REPO_ROOT / "python/embr/versioning" / script)])
        if rc != 0:
            return rc
    return 0


def recipe_gate(preset: str) -> int:
    for step in (lambda: recipe_format(True), lambda: recipe_test(preset), lambda: recipe_ninja(preset),
                 lambda: recipe_lint(preset), recipe_docs, lambda: recipe_versioning("all")):
        rc = step()
        if rc != 0:
            return rc
    ok("The gate passed.")
    return 0


def recipe_book() -> RecipeBook:
    """Embr's recipes; a product's script builds its own book the same way."""
    book = RecipeBook("python3 embr.py")
    book.add("build", "Configure and build a preset", lambda a: recipe_build(a.preset))
    book.add("test", "Build and run the unit tests", lambda a: recipe_test(a.preset))
    book.add("format", "clang-format every C/C++ file in place", lambda a: recipe_format(False))
    book.add("format-check", "Fail if any file needs formatting", lambda a: recipe_format(True))
    book.add("lint", "clang-tidy over the preset's compile_commands.json", lambda a: recipe_lint(a.preset))
    book.add("docs", "Doxygen, warnings are errors", lambda a: recipe_docs())
    book.add("renode-boot", "Reference firmware + Embr Boot's e2e suite in Renode", lambda a: recipe_renode_boot())
    book.add("since", "Every public symbol's @since, and REQUIRES covering each use", lambda a: recipe_versioning("since"))
    book.add("versioning", "@since, the API diff against the last release, the minimum builds",
             lambda a: recipe_versioning())
    book.add("gate", "All of the checks, in the order CI runs them", lambda a: recipe_gate(a.preset))
    return book


def main(argv: list[str] | None = None) -> int:
    global USE_COLOR
    book = recipe_book()
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--run", choices=book.names(), help="the recipe to run")
    parser.add_argument("--list-recipes", action="store_true", help="list the recipes")
    parser.add_argument("--preset", default="host-debug", help="host preset (default host-debug)")
    parser.add_argument("--no-color", action="store_true", help="plain output")
    args = parser.parse_args(argv)
    if args.no_color:
        USE_COLOR = False
    if args.list_recipes or not args.run:
        print(book.listing())
        return 0 if args.list_recipes else 2
    return book.run(args.run, args)


if __name__ == "__main__":
    sys.exit(main())
