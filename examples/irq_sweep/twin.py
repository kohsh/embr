"""The interrupt source that `irq_sweep` needs, and whether it came everywhere."""

from __future__ import annotations

from typing import Optional

from embr.renode.examples import SWEEP_MODEL, Result, Twin, check_sweeps, sweep_parts

INCLUDES = (SWEEP_MODEL,)
#: Thousands of rounds on the ESP32s, more than a minute on a fast computer.
TIMEOUT_S = 400.0


def parts(board: str, _twin: Twin) -> str:
    """The sweep between the two pins."""
    return sweep_parts(board)


def check(result: Result, _twin: Twin) -> Optional[str]:
    """The three pieces of code were swept from their first to their last instruction."""
    return check_sweeps(result, 3)
