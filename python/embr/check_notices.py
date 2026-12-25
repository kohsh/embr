#!/usr/bin/env python3
"""Checks that third-party code in the repository is accounted for.

Embr copies in no third-party code except the documentation theme. This fails
if a source file carries someone else's copyright or licence header, if a
notice file is missing, or if a built documentation site lacks the theme's
licence text.

Usage:
  check_notices.py          # the repository, and build/docs/html if it exists
  check_notices.py --site   # ...and fail if the site hasn't been built
"""
from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
SOURCE_ROOTS = ("cmake", "reference", "renode", "src")
SKIPPED_DIRS = {"__pycache__", "build"}
# A copyright line, or the licence wording vendor templates carry without one.
FOREIGN = re.compile(r"copyright\s*(\(c\)|©|\d{4})|spdx-license-identifier|software( component)? is licensed", re.IGNORECASE)
OWN = re.compile(r"copyright \(c\) \d{4} (embr contributors|kyle o'shaughnessy)", re.IGNORECASE)
MIT_TEXT = "Permission is hereby granted, free of charge"
THEME_LICENSE = Path("docs/theme/LICENSE")


def foreign_headers(root: Path) -> list[str]:
    """`path:line: text` for each line of source that names another owner or licence."""
    found = []
    for top in SOURCE_ROOTS:
        for path in sorted((root / top).rglob("*")):
            relative = path.relative_to(root)
            if not path.is_file() or SKIPPED_DIRS.intersection(relative.parts):
                continue
            text = path.read_text(encoding="utf-8", errors="replace")
            for number, line in enumerate(text.splitlines(), 1):
                if FOREIGN.search(line) and not OWN.search(line):
                    found.append(f"{relative.as_posix()}:{number}: {line.strip()}")
    return found


def check(root: Path, require_site: bool) -> list[str]:
    """Every problem found under @p root, one line each."""
    problems = [
        f"{line}\n    third-party code: write it afresh, or list it in THIRD_PARTY_NOTICES.md and allow it here"
        for line in foreign_headers(root)
    ]
    for name in (Path("LICENSE"), THEME_LICENSE):
        path = root / name
        if not path.is_file() or MIT_TEXT not in path.read_text(encoding="utf-8"):
            problems.append(f"{name.as_posix()}: missing, or not the MIT licence text")
    notices = root / "THIRD_PARTY_NOTICES.md"
    if not notices.is_file() or "doxygen-awesome-css" not in notices.read_text(encoding="utf-8"):
        problems.append("THIRD_PARTY_NOTICES.md: missing, or doesn't list doxygen-awesome-css")

    site = root / "build/docs/html"
    if (site / "index.html").is_file():
        copy = site / THEME_LICENSE.name
        if not copy.is_file() or MIT_TEXT not in copy.read_text(encoding="utf-8"):
            problems.append("build/docs/html/LICENSE: the theme's licence isn't in the built site (HTML_EXTRA_FILES in Doxyfile)")
    elif require_site:
        problems.append("build/docs/html: no built site to check")
    return problems


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--site", action="store_true", help="fail if the documentation site hasn't been built")
    args = parser.parse_args()
    problems = check(REPO_ROOT, args.site)
    for problem in problems:
        print(problem, file=sys.stderr)
    if not problems:
        print("Third-party notices are complete.")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
