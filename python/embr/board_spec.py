"""Numbers a board package declares in C, for Python tools.

The firmware and the panel simulator take a board's panel size from a
header; tools (an e2e suite, a GIF recorder) read the same header here so
they never carry their own copy of the numbers.
"""

from __future__ import annotations

import re
from dataclasses import dataclass
from pathlib import Path


def read_defines(header: Path, names: list[str]) -> dict[str, int]:
    """The integer value of each `#define <name> <n>` (an optional U suffix
    and parentheses allowed) in @p header; ValueError if one is missing."""
    text = header.read_text(encoding="utf-8")
    values: dict[str, int] = {}
    for name in names:
        match = re.search(rf"#define\s+{name}\s+\(?\s*(\d+)U?\s*\)?", text)
        if match is None:
            raise ValueError(f"{header}: missing #define {name}")
        values[name] = int(match.group(1))
    return values


@dataclass(frozen=True)
class DisplaySpec:
    """Panel width, height and strip height in pixels."""

    width: int
    height: int
    strip_height: int

    @property
    def frame_bytes(self) -> int:
        """Size of one full RGB565 frame."""
        return self.width * self.height * 2


def read_display_spec(header: Path, prefix: str) -> DisplaySpec:
    """<prefix>WIDTH, <prefix>HEIGHT and <prefix>STRIP_H from @p header."""
    names = [f"{prefix}{n}" for n in ("WIDTH", "HEIGHT", "STRIP_H")]
    v = read_defines(header, names)
    return DisplaySpec(width=v[names[0]], height=v[names[1]], strip_height=v[names[2]])
