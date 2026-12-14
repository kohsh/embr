"""Release tags and the trees behind them."""

from __future__ import annotations

import io
import re
import subprocess
import tarfile
from pathlib import Path


def _git(root: Path, *args: str) -> str:
    return subprocess.run(["git", *args], cwd=root, check=True, capture_output=True, text=True).stdout


def tags(root: Path) -> list[str]:
    """Release tags (vX.Y.Z) reachable from HEAD, oldest first."""
    out = _git(root, "tag", "--merged", "HEAD", "--list", "v*")
    found = [t for t in out.split() if re.fullmatch(r"v\d+\.\d+\.\d+", t)]
    return sorted(found, key=lambda t: tuple(map(int, t[1:].split("."))))


def last_release(root: Path) -> str | None:
    """The newest release before HEAD (a tag on HEAD itself is the release being made)."""
    head = _git(root, "rev-parse", "HEAD").strip()
    for tag in reversed(tags(root)):
        if _git(root, "rev-list", "-n", "1", tag).strip() != head:
            return tag
    return None


def export(root: Path, tag: str, dest: Path) -> Path:
    """Writes the tree at tag into dest."""
    data = subprocess.run(["git", "archive", "--format=tar", tag], cwd=root, check=True, capture_output=True).stdout
    with tarfile.open(fileobj=io.BytesIO(data)) as tar:
        try:
            tar.extractall(dest, filter="data")
        except TypeError:  # Python before 3.12
            tar.extractall(dest)
    return dest


def repo_version(root: Path) -> tuple[int, int, int] | None:
    m = re.search(r"project\(\s*embr\b[^)]*VERSION\s+(\d+)\.(\d+)\.(\d+)", (root / "CMakeLists.txt").read_text(), re.S)
    return (int(m[1]), int(m[2]), int(m[3])) if m else None
