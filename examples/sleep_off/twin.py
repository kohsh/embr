"""How long the `sleep_off` example really was off, and who turned the chip on again."""

from __future__ import annotations

import re
from typing import Optional

from embr.renode.examples import Result, Twin

#: The slow clock: as slow, as usual and as fast as the datasheet allows.
VARIANTS = ("slow", "usual", "fast")
STM32_RATES = {"slow": 17000, "usual": 32000, "fast": 47000}
#: The pin comes this many ms after the chip is off: too late for all but the long sleep.
PRESS_MS = 700.0
#: From one start to the next, in ms: ten times by the time, once by the pin, once with a watchdog.
OFF = (250.0,) * 10 + (PRESS_MS, 250.0)
#: The Black Pill's key holds PA0 high until it is pressed, here and after each reset.
NO_KEY = ("sysbus.gpioPortA Unregister sysbus.gpioPortA.key", "sysbus.gpioPortA OnGPIO 0 false")


def variant(board: str, name: str) -> list[str]:
    """Monitor commands for this rate."""
    return [f"sysbus.slow_clock LsiHz {STM32_RATES[name]}", f"sysbus.power PressUs {PRESS_MS * 1000:.0f}",
            *(NO_KEY if "f411" in board else [])]


def check(result: Result, _twin: Twin) -> Optional[str]:
    """Real time, by the emulator's clock."""
    wrong = re.search(r"WRONG, .*", result.log)
    if wrong:
        return wrong.group(0)
    if "the watchdog wouldn't let it sleep longer" not in result.console:
        return "it would have slept through the watchdog"
    times = {what: [int(at) / 1000 for at in re.findall(rf"power: {what} at (\d+) us", result.log)]
             for what in ("off", "on")}
    # From one start to the next: the program sleeps right away, and its time counts from there.
    rounds = [on - before for before, on in zip([0.0, *times["on"]], times["on"])]
    print("       on again after " + ", ".join(f"{ms:.1f}" for ms in rounds) + " ms")
    if len(rounds) != len(OFF) or len(times["off"]) != len(OFF):
        return f"off {len(rounds)} times, not {len(OFF)}"
    for ms, meant in zip(rounds, OFF):
        # The pin comes so long after the chip is off, which it is after up to 20 ms.
        if not meant * 0.99 <= ms <= meant * 1.01 + (20 if meant == PRESS_MS else 5):
            return f"{ms:.1f} ms, not {meant:.0f}"
    return None
