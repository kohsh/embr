"""Reusable code-quality & documentation recipes: format, clang-tidy lint, Doxygen docs."""

from __future__ import annotations

import fnmatch
import json
import os
import shutil
import subprocess
import sys
import webbrowser
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from typing import Callable, Optional, Sequence, Union

from embr import format_code as _format_code
from embr.workbench.config import WorkbenchConfig
from embr.workbench.recipes import RecipeBook
from embr.workbench.tools import (
    IS_MACOS,
    build_child_env,
    find_brew_prefix,
    find_doxygen,
    find_graphviz_dot,
    find_llvm_tool,
    llvm_tool_problem,
    doxygen_problem,
    run_cmd_live,
    set_config,
)
from embr.workbench.tui import c_cyan, c_dim, c_green, c_red, c_yellow

DocsStep = Union[Sequence[str], Callable[[], int]]


def collect_c_cpp_files(
    repo_root: Path,
    roots: Sequence[str] = ("src", "tests"),
    ignore_file: str = ".clang-format-ignore",
) -> list[Path]:
    """Return sorted C/C++/ObjC++ files under @p roots, honoring @p ignore_file."""
    ignore_patterns: list[str] = []
    ignore_path = repo_root / ignore_file
    if ignore_path.is_file():
        for raw in ignore_path.read_text(encoding="utf-8").splitlines():
            line = raw.strip()
            if line and not line.startswith("#"):
                ignore_patterns.append(line)

    exts = {".c", ".h", ".cpp", ".hpp", ".mm"}
    files: list[Path] = []
    for root_name in roots:
        root_dir = repo_root / root_name
        if not root_dir.is_dir():
            continue
        for p in sorted(root_dir.rglob("*")):
            if not p.is_file() or p.suffix not in exts:
                continue
            rel = p.relative_to(repo_root).as_posix()
            if any(fnmatch.fnmatch(rel, pat) for pat in ignore_patterns):
                continue
            files.append(p)
    return files


def run_format(
    config: WorkbenchConfig,
    check_only: bool = False,
    *,
    formatter_script: Optional[Path] = None,
) -> int:
    """Run canonical clang-format + signature layout across `config.format_roots`."""
    set_config(config)
    env = build_child_env()
    cf = find_llvm_tool("clang-format", env.get("PATH"))
    problem = llvm_tool_problem("clang-format", cf)
    if cf and problem:
        print(c_red(f"  {problem}. `{config.prog}` -> Prerequisites installs it."))
        return 1
    if not cf:
        print(
            c_red(
                f"  clang-format not found (LLVM 23: `pip install clang-format==23.1.5`, "
                f"Homebrew's llvm, or `{config.prog}` -> Prerequisites)."
            )
        )
        return 1

    files = collect_c_cpp_files(config.repo_root, config.format_roots)
    if not files:
        print(c_yellow("  No C/C++ files found to format."))
        return 0

    verb = "Checking formatting of" if check_only else "Formatting"
    suffix = " in-place" if not check_only else ""
    print(c_cyan(f"\n{verb} {len(files)} C/C++ files{suffix} with {cf}..."))

    if formatter_script is not None:
        cmd = [sys.executable, "-B", str(formatter_script), "--clang-format", cf]
        if check_only:
            cmd.append("--check")
        rc = subprocess.run(cmd, cwd=config.repo_root, env=env).returncode
    else:
        _format_code.configure(config.repo_root, config.format_roots, config.title)
        argv = ["--clang-format", cf]
        if check_only:
            argv.append("--check")
        rc = _format_code.main(argv)

    if rc == 0:
        msg = "All C/C++ files match style rules." if check_only else f"Formatted {len(files)} C/C++ files."
        print(c_green(f"  {msg}"))
    elif check_only:
        print(c_yellow(f"  Formatting differences detected. Run `{config.prog} --run format` to auto-fix."))
    return rc


def run_lint(
    config: WorkbenchConfig,
    preset: str,
    *,
    shard_env: Optional[str] = None,
) -> int:
    """Run clang-tidy in parallel across translation units under `config.lint_roots`."""
    set_config(config)
    env = build_child_env()
    ct = find_llvm_tool("clang-tidy", env.get("PATH"))
    problem = llvm_tool_problem("clang-tidy", ct)
    if ct and problem:
        print(c_red(f"  {problem}. `{config.prog}` -> Prerequisites installs it."))
        return 1
    if not ct:
        print(
            c_red(
                f"  clang-tidy not found (LLVM 23: `pip install clang-tidy==23.1.6`, "
                f"Homebrew's llvm, or `{config.prog}` -> Prerequisites)."
            )
        )
        return 1

    build_dir = config.repo_root / "build" / preset
    compdb = build_dir / "compile_commands.json"
    if not compdb.is_file():
        print(c_yellow(f"  {compdb.relative_to(config.repo_root)} not found; configuring `{preset}` first..."))
        cfg_cmd = ["cmake", "--preset", preset]
        if IS_MACOS:
            prefix = find_brew_prefix()
            if prefix:
                cfg_cmd.append(f"-DCMAKE_PREFIX_PATH={prefix}")
        if run_cmd_live(cfg_cmd, cwd=config.repo_root, env=env) != 0 or not compdb.is_file():
            print(c_red(f"  Failed to generate {compdb}."))
            return 1

    entries = json.loads(compdb.read_text(encoding="utf-8"))
    roots = [(config.repo_root / r).resolve() for r in config.lint_roots]
    targets: list[Path] = []
    seen: set[Path] = set()
    for entry in entries:
        fpath = Path(entry.get("file", "")).resolve()
        if fpath in seen or not fpath.is_file():
            continue
        if fpath.suffix not in {".c", ".cpp"}:
            continue
        if any(root in fpath.parents for root in roots):
            seen.add(fpath)
            targets.append(fpath)

    targets.sort()
    env_var = shard_env or config.lint_shard_env
    shard = os.environ.get(env_var, "").strip()
    if shard:
        try:
            k, n = (int(x) for x in shard.split("/"))
            if not 1 <= k <= n:
                raise ValueError
        except ValueError:
            print(c_red(f"  {env_var} must be K/N with 1 <= K <= N, not {shard!r}."))
            return 1
        targets = targets[k - 1 :: n]
        print(c_dim(f"  Shard {k}/{n}."))

    print(c_cyan(f"\nLinting {len(targets)} C/C++ translation units with {ct} (compile_commands: {preset})..."))

    def tidy(fpath: Path) -> subprocess.CompletedProcess[str]:
        return subprocess.run(
            # A GCC build (Linux's default) has warning flags that clang doesn't know
            [ct, "--quiet", "-p", str(build_dir), "--extra-arg=-Wno-unknown-warning-option", str(fpath)],
            cwd=config.repo_root,
            env=env,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            errors="replace",
        )

    overall_rc = 0
    with ThreadPoolExecutor(max_workers=os.cpu_count() or 1) as pool:
        for idx, (fpath, result) in enumerate(zip(targets, pool.map(tidy, targets)), 1):
            rel = fpath.relative_to(config.repo_root).as_posix()
            print(c_dim(f"  [{idx:02d}/{len(targets):02d}] clang-tidy {rel}"))
            if result.stdout.strip():
                print(result.stdout.rstrip(), flush=True)
            if result.returncode != 0:
                overall_rc = result.returncode
    if overall_rc == 0:
        print(c_green(f"  clang-tidy passed cleanly on all {len(targets)} translation units."))
    return overall_rc


def run_docs(
    config: WorkbenchConfig,
    *,
    pre_steps: Sequence[DocsStep] = (),
    post_steps: Sequence[DocsStep] = (),
    clean: bool = True,
    require_dot: bool = True,
    open_browser: bool = False,
) -> int:
    """Build strict Doxygen HTML documentation with optional pre/post hooks."""
    set_config(config)
    env = build_child_env()
    dox = find_doxygen(env.get("PATH"))
    dot = find_graphviz_dot(env.get("PATH"))
    if not dox or (require_dot and not dot):
        print(c_red("  Doxygen and/or Graphviz (dot) not found."))
        return 1
    if doxygen_problem(dox):
        print(c_red(f"  {doxygen_problem(dox)}. `{config.prog}` -> Prerequisites says more."))
        return 1

    docs_dir = config.docs_dir
    if clean and docs_dir.exists():
        shutil.rmtree(docs_dir)
    docs_dir.mkdir(parents=True, exist_ok=True)

    def _run_step(step: DocsStep) -> int:
        if callable(step):
            return step()
        return run_cmd_live(list(step), cwd=config.repo_root, env=env)

    for step in pre_steps:
        rc = _run_step(step)
        if rc != 0:
            return rc

    rc = run_cmd_live([dox, config.doxyfile], cwd=config.repo_root, env=env)
    if rc == 0:
        for step in post_steps:
            rc = _run_step(step)
            if rc != 0:
                return rc

    if rc == 0:
        index_html = config.docs_index_html
        print(c_green(f"  Doxygen HTML built cleanly (0 warnings): {index_html}"))
        if open_browser and index_html.is_file():
            webbrowser.open(index_html.as_uri())
            print(c_dim("  Opened in your default browser."))
    return rc


def register_quality_recipes(
    book: RecipeBook,
    config: WorkbenchConfig,
    *,
    preset_attr: str = "host_preset",
    formatter_script: Optional[Path] = None,
    docs_pre_steps: Sequence[DocsStep] = (),
    docs_post_steps: Sequence[DocsStep] = (),
    docs_clean: bool = True,
    docs_require_dot: bool = True,
) -> None:
    """Register `format`, `format-check`, `lint`, and `docs` recipes into @p book."""
    book.add(
        "format-check",
        "Check C/C++ formatting against .clang-format (dry-run)",
        lambda _a: run_format(config, check_only=True, formatter_script=formatter_script),
    )
    book.add(
        "format",
        "Auto-format all C/C++ sources & headers in-place",
        lambda _a: run_format(config, check_only=False, formatter_script=formatter_script),
    )
    book.add(
        "lint",
        "Run strict clang-tidy linter over compile_commands.json",
        lambda a: run_lint(config, getattr(a, preset_attr)),
    )
    book.add(
        "docs",
        "Build strict Doxygen HTML documentation (warnings are errors)",
        lambda _a: run_docs(
            config,
            pre_steps=docs_pre_steps,
            post_steps=docs_post_steps,
            clean=docs_clean,
            require_dot=docs_require_dot,
            open_browser=False,
        ),
    )
