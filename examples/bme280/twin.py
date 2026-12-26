"""Renode twin wiring and external checks for the `bme280` example."""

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
    return (
        f"\nbme280: Miscellaneous.EmbrBme280 @ {bus} 0x76\n"
        "    TemperatureCentiC: 2345\n"
        "    PressurePa: 101325\n"
        "    HumidityCentiPct: 5520\n"
    )


def check(result: Result, twin: Twin) -> Optional[str]:
    """Verifies SCL frequency (when the twin reports it) and console readings."""
    del twin
    freqs = [int(m) for m in re.findall(r"i2c: scl (\d+) Hz", result.log)]
    for hz in freqs:
        if hz <= 0 or hz > 100_000:
            return f"SCL rate {hz} Hz exceeded 100 kHz limit"
        if hz < 90_000:
            return f"SCL rate {hz} Hz too slow for 100 kHz request"
    if "temp_centi_c: 2345" not in result.console:
        return "expected temp_centi_c: 2345 on console"
    if "press_pa: 101325" not in result.console:
        return "expected press_pa: 101325 on console"
    if "hum_centi_pct: 5520" not in result.console:
        return "expected hum_centi_pct: 5520 on console"
    return None
