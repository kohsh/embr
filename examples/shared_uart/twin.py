"""What the outside of the chip saw of `shared_uart`."""

from __future__ import annotations

import re
from typing import Optional

from embr.renode.examples import Result, Twin


def check(result: Result, _twin: Twin) -> Optional[str]:
    """All 160 lines came, each whole: 1000 times one letter."""
    lines = [line for line in result.console.splitlines() if re.search(r"[a-d]{4}", line) and "===" not in line
             and re.fullmatch(r"[a-d]*", line)]
    broken = [line for line in lines if len(line) != 1000 or len(set(line)) != 1]
    if broken:
        return f"{len(broken)} broken lines, such as {broken[0][:60]!r}"
    counts = [sum(line[0] == letter for line in lines) for letter in "abcd"]
    return None if counts == [40] * 4 else f"{counts} lines of a, b, c, d, not 40 each"
