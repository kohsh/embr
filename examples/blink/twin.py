"""What the outside of the chip saw of `blink`."""

from __future__ import annotations

from typing import Optional

from embr.renode.examples import LED, Result, Twin, edges


def check(result: Result, twin: Twin) -> Optional[str]:
    """The LED lit ten times, for 50 ms each, seen from its pin."""
    lit_level = not twin.led[2]
    seen = edges(result, LED)
    lit = [b.at - a.at for a, b in zip(seen, seen[1:]) if a.high == lit_level]
    if len(lit) != 10:
        return f"the LED lit up {len(lit)} times, not 10"
    wrong = [us for us in lit if not 50_000 <= us <= 52_500]
    return f"the LED was on for {wrong} us, not 50 to 52 ms" if wrong else None
