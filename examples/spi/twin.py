"""Renode twin and outside-the-chip verification for the `spi` example."""

from __future__ import annotations

import re
from typing import Optional

from embr.renode.examples import Result, Twin

INCLUDES = ("renode/models/EmbrSpiEcho.cs",)

SPI_WIRING: dict[str, tuple[str, str, int]] = {
    "stm32f411ce_blackpill": ("spi1", "gpioPortA", 4),
    "stm32g474ce_weact": ("spi1", "gpioPortA", 4),
    "rp2350_pico2_arm": ("spi0", "gpio", 5),
    "rp2350_pico2_riscv": ("spi0", "gpio", 5),
    "esp32p4_pico": ("spi2", "gpio", 30),
    "esp32s3_feather": ("spi2", "gpio", 10),
}


def parts(board: str, _twin: Twin) -> str:
    spi, gpio, cs = SPI_WIRING[board]
    return f"""
echo: Miscellaneous.EmbrSpiEcho @ {spi}

{gpio}:
    {cs} -> echo@0
"""


def commands(board: str, _twin: Twin) -> list[str]:
    spi, _gpio, _cs = SPI_WIRING[board]
    return [f"logLevel 1 sysbus.{spi}", "logLevel 1 sysbus.echo"]


def check(result: Result, _twin: Twin) -> Optional[str]:
    """Verifies modes 0-3, 70016-byte transfer, 0xFF NULL-TX frames, and 100-frame chain."""
    modes = {int(m) for m in re.findall(r"spi: mode ([0-3])", result.log)}
    if modes != {0, 1, 2, 3}:
        return f"expected all 4 SPI modes, hardware saw {sorted(modes)}"

    frames = [
        (int(b), int(ff))
        for b, ff in re.findall(r"echo: frame bytes=(\d+) ff=(\d+)", result.log)
    ]
    if not any(b == 70016 for b, _ in frames):
        return "outside twin never saw a 70016-byte frame"
    if not any(b == 64 and ff == 64 for b, ff in frames):
        return "outside twin never saw a 64-byte all-0xFF (NULL pTx) frame"
    chain_frames = sum(1 for b, _ in frames if b == 64)
    if chain_frames < 100:
        return f"expected >= 100 chained 64-byte frames, twin saw {chain_frames}"
    return None
