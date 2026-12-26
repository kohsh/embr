"""Renode twin wiring and external checks for the `i2c` example."""

from __future__ import annotations

import re
from typing import Optional

from embr.renode.examples import Result, Twin

INCLUDES = ("renode/models/EmbrBme280.cs",)


def _i2c_bus(board: str) -> str:
    return "i2c1" if board.startswith("stm32") else "i2c0"


def parts(board: str, twin: Twin) -> str:
    del twin
    bus = _i2c_bus(board)
    return f"\nbme280: Miscellaneous.EmbrBme280 @ {bus} 0x76\n"


def check(result: Result, twin: Twin) -> Optional[str]:
    """Verifies the SCL frequency reported by the twin (if the twin can tell)."""
    del twin
    freqs = [int(m) for m in re.findall(r"i2c: scl (\d+) Hz", result.log)]
    for hz in freqs:
        if hz <= 0 or hz > 400_000:
            return f"SCL rate {hz} Hz exceeded 400 kHz limit"
        if hz < 300_000:
            return f"SCL rate {hz} Hz too slow for 400 kHz request"
    return None
