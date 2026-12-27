"""The three voltages of the `adc` example."""

from __future__ import annotations

import re
from typing import Optional

from embr.renode.examples import Result, Twin

#: The ADC's name and the channels of pins.h: 2.5 V, the one that rises, 0.3 V.
CHANNELS: dict[str, tuple[str, str, str, str]] = {
    "stm32f411ce_blackpill": ("adc1", "8", "0", "1"),
    "stm32g474ce_weact": ("adc1", "15", "1", "2"),
    "rp2350_pico2_arm": ("adc", "2", "0", "1"),
    "rp2350_pico2_riscv": ("adc", "2", "0", "1"),
    # Unit 1 and the channel.
    "esp32p4_pico": ("adc", "1 6", "1 4", "1 5"),
    "esp32s3_feather": ("adc", "1 9", "1 7", "1 8"),
}


def commands(board: str, _twin: Twin) -> list[str]:
    adc, high, rising, low = CHANNELS[board]
    return [
        f"sysbus.{adc} SetChannelMillivolts {high} 2500",
        f"sysbus.{adc} StartRamp {rising} 0 3300 4000000",  # Over 4 s
        f"sysbus.{adc} SetChannelMillivolts {low} 300",
    ]


def check(result: Result, _twin: Twin) -> Optional[str]:
    """Whatever the converter's model found against its manual."""
    errors = re.findall(r"\[ERROR\] ((?:adc1?|ADC1?): .*)", result.log)
    return errors[0] if errors else None
