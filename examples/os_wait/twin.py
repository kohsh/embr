"""Renode twin and outside-the-chip verification for the `os_wait` example."""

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


def commands(_board: str, _twin: Twin) -> list[str]:
    return ["logLevel 1 sysbus.echo"]


def check(result: Result, _twin: Twin) -> Optional[str]:
    """Verifies the long 12500-byte transfer and post-timeout 64-byte transfer crossed the wire."""
    frames = [int(b) for b in re.findall(r"echo: frame bytes=(\d+)", result.log)]
    if 12500 not in frames:
        return f"outside twin never saw the 12500-byte transfer (saw {frames})"
    if 64 not in frames:
        return f"outside twin never saw the post-timeout 64-byte transfer (saw {frames})"
    return None
