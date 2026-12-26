"""What `rng` can't see itself: that a failing generator is noticed, and on the ESP32s that there is noise."""

from __future__ import annotations

import re
from typing import Optional

from embr.renode.examples import Result, Twin

INCLUDES = ("renode/models/EmbrEspNoiseProbe.cs",)

# The ADC's CTRL2 register and the generator's: the model, and the offset in it.
_NOISE = {
    "esp32p4_pico": (("peri1c", 0x6004), ("lpaon", 0x1A4)),
    "esp32s3_feather": (("peri5b", 0x4), ("peri4c", 0x907C)),
}

# main.c fills 3 buffers, then 8 more.
_FILLS = 11


def parts(board: str, _twin: Twin) -> str:
    """The probe on an ESP32's noise."""
    if board not in _NOISE:
        return ""
    (adc, timer), (rng, word) = _NOISE[board]
    return (f"\nnoise: Miscellaneous.EmbrEspNoiseProbe @ sysbus 0x70002000\n    adc: {adc}\n    timerRegister: {timer:#x}\n"
            f"    random: {rng}\n    randomRegister: {word:#x}\n")


def commands(board: str, _twin: Twin) -> list[str]:
    """A failure of the generator while `main.c` draws its fifth buffer."""
    if board == "stm32g474ce_weact":
        return ["sysbus.rng InjectSeedErrorAfter 24"]  # Words: 8 + 8 + 4 + 4
    if board.startswith("rp2350"):
        return ["sysbus.trng InjectErrorAfter 6"]  # Blocks of 6 words: 2 + 2 + 1 + 1
    return []


def check(result: Result, _twin: Twin) -> Optional[str]:
    """The failure was reported and got over, or every buffer was drawn from noise."""
    if "sysbus.noise" in result.log or "noise: noise" in result.log:
        drawn = [int(n) for n in re.findall(r"noise: noise \d+: (\d+) reads", result.log)]
        filled = sum(1 for reads in drawn if reads >= 4)
        return None if filled >= _FILLS else f"{filled} buffers were drawn from noise, not {_FILLS}"
    if "rng recovered" not in result.console:
        return "the failure wasn't reported"
    return None if re.search(r"rng: (seed|health) error recovered", result.log) else "the generator was never restarted"
