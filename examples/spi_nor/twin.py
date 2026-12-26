"""Renode twin and outside-the-chip verification for the `spi_nor` example."""

from __future__ import annotations

import re
from typing import Optional

from embr.renode.examples import Result, Twin

INCLUDES = ("renode/models/EmbrSpiNor.cs",)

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
nor: Miscellaneous.EmbrSpiNor @ {spi}
    sizeBytes: 0x400000
    jedecId: 0xEF4016

{gpio}:
    {cs} -> nor@0
"""


def commands(_board: str, _twin: Twin) -> list[str]:
    return ["logLevel 1 sysbus.nor"]


def check(result: Result, _twin: Twin) -> Optional[str]:
    """Verifies JEDEC ID, 4K/64K erase, multi-page program with zero wraps, busy polling, and WEL rejection."""
    if "nor: rdid 0xEF4016" not in result.log:
        return "flash twin never saw RDID (0x9F)"
    if "nor: erase4k addr=0x000000" not in result.log:
        return "flash twin never saw 4 KB sector erase"
    if "nor: erase64k addr=0x010000" not in result.log:
        return "flash twin never saw 64 KB block erase"
    pp_matches = re.findall(r"nor: pp addr=0x[0-9A-Fa-f]+ len=(\d+) wraps=(\d+)", result.log)
    if len(pp_matches) < 4:
        return f"expected >= 4 page programs across page boundaries, saw {len(pp_matches)}"
    if any(int(wraps) != 0 for _, wraps in pp_matches):
        return "page wrap occurred during page program"
    if "nor: busy-poll observed" not in result.log:
        return "driver never observed WIP=1 during busy polling"
    if "Page Program (0x02) rejected: WEL is not set" not in result.log:
        return "flash twin did not reject unenabled write"
    return None
