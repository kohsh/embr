"""What the outside of the chip saw of `timer`."""

from __future__ import annotations

from typing import Optional

from embr.renode.examples import LED, Result, Twin, edges


def check(result: Result, twin: Twin) -> Optional[str]:
    """The LED turned over a hundred times, 1 ms apart and without drifting."""
    seen = [e.at for e in edges(result, LED)][-100:]
    if len(seen) != 100:
        return f"the LED turned over {len(seen)} times, not 100"
    gaps = [b - a for a, b in zip(seen, seen[1:])]
    if min(gaps) < 850 or max(gaps) > 1150:
        return f"periods from {min(gaps)} to {max(gaps)} us, not 1000"
    total = seen[-1] - seen[0]
    return None if abs(total - 99_000) <= 200 else f"99 periods took {total} us: they drift"
