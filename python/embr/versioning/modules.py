"""The modules of an Embr tree, read from their module.cmake manifests."""

from __future__ import annotations

import re
from dataclasses import dataclass, field
from pathlib import Path

Version = tuple[int, int, int]
Minimum = tuple[int, int]

_MODULE_RE = re.compile(
    r"embr_module\(\s*(\w+)\s+VERSION\s+(\d+)\.(\d+)\.(\d+)((?:\s+REQUIRES(?:\s+\w+\s+\d+\.\d+)+)?)\s*\)",
    re.S,
)
_REQ_RE = re.compile(r"(\w+)\s+(\d+)\.(\d+)")


@dataclass
class Module:
    """One module: its name, version, minimums and directory."""

    name: str
    version: Version
    requires: dict[str, Minimum] = field(default_factory=dict)
    dir: Path = Path()
    manifest: Path = Path()

    @property
    def version_text(self) -> str:
        return ".".join(map(str, self.version))


def satisfies(found: Version, minimum: Minimum) -> bool:
    """Same major, and at least the minimum's minor."""
    return found[0] == minimum[0] and found[1] >= minimum[1]


def parse_version(text: str) -> Version | None:
    m = re.fullmatch(r"(\d+)\.(\d+)\.(\d+)", text.strip())
    return (int(m[1]), int(m[2]), int(m[3])) if m else None


def load(root: Path) -> dict[str, Module]:
    """Every module under root/src, by name."""
    modules: dict[str, Module] = {}
    for manifest in sorted((root / "src").rglob("module.cmake")):
        text = re.sub(r"#[^\n]*", "", manifest.read_text())
        m = _MODULE_RE.search(text)
        if not m:
            raise ValueError(f"{manifest}: no embr_module(...) found")
        reqs = {d: (int(a), int(b)) for d, a, b in _REQ_RE.findall(m[5].replace("REQUIRES", ""))}
        modules[m[1]] = Module(m[1], (int(m[2]), int(m[3]), int(m[4])), reqs, manifest.parent, manifest)
    return modules


def owner(path: Path, modules: dict[str, Module]) -> Module | None:
    """The module whose directory holds path most closely."""
    best = None
    for mod in modules.values():
        try:
            path.resolve().relative_to(mod.dir.resolve())
        except ValueError:
            continue
        if best is None or len(mod.dir.parts) > len(best.dir.parts):
            best = mod
    return best


def own_files(mod: Module, modules: dict[str, Module], suffixes: tuple[str, ...]) -> list[Path]:
    """A module's own files: not its tests', and not a nested module's."""
    out = []
    for p in sorted(mod.dir.rglob("*")):
        parts = p.relative_to(mod.dir).parts
        if p.suffix not in suffixes or not p.is_file() or "tests" in parts or "fuzz" in parts:
            continue
        if owner(p, modules) is mod:
            out.append(p)
    return out


def public_headers(mod: Module, modules: dict[str, Module]) -> list[Path]:
    inc = mod.dir / "include"
    return [p for p in sorted(inc.rglob("*.h")) if owner(p, modules) is mod] if inc.is_dir() else []
