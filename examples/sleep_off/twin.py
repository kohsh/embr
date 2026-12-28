"""How long the `sleep_off` example really was off, and who turned the chip on again."""

from __future__ import annotations

import re
from typing import Optional

from embr.renode.examples import Result, Twin

#: The slow clock: as slow, as usual and as fast as the datasheet allows.
VARIANTS = ("slow", "usual", "fast")
STM32_RATES = {"slow": 17000, "usual": 32000, "fast": 47000}
RP2350_RATES = {"slow": 26215, "usual": 32768, "fast": 39321}
#: The pin comes this many ms after the chip is off: too late for all but the long sleep.
PRESS_MS = 700.0
#: From one wake-up to the next, in ms: nine times by the time, once by the pin, once with a watchdog.
OFF = (250.0,) * 9 + (PRESS_MS, 250.0)
#: The Black Pill's key holds PA0 high until it is pressed, here and after each reset.
NO_KEY = ("sysbus.gpioPortA Unregister sysbus.gpioPortA.key", "sysbus.gpioPortA OnGPIO 0 false")


def variant(board: str, name: str) -> list[str]:
    """Monitor commands for this rate."""
    press = f"{PRESS_MS * 1000:.0f}"
    if board.startswith("rp2350"):
        return [f"sysbus.powman LposcHz {RP2350_RATES[name]}", f"sysbus.powman PressUs {press}", "sysbus.gpio OnGPIO 5 false"]
    return [f"sysbus.slow_clock LsiHz {STM32_RATES[name]}", f"sysbus.power PressUs {press}",
            *(NO_KEY if "f411" in board else [])]


def check(result: Result, _twin: Twin) -> Optional[str]:
    """Real time, by the emulator's clock."""
    wrong = re.search(r"WRONG, .*", result.log)
    if wrong:
        return wrong.group(0)
    # The RP2350's goes off with the chip.
    if "stm32" in result.log and "the watchdog wouldn't let it sleep longer" not in result.console:
        return "it would have slept through the watchdog"
    times = {what: [int(at) / 1000 for at in re.findall(rf"(?:power|sequencer): {what} at (\d+) us", result.log)]
             for what in ("off", "on")}
    # The program sleeps right after its start, and its time counts from there.
    rounds = [on - before for before, on in zip(times["on"], times["on"][1:])]
    print("       on again after " + ", ".join(f"{ms:.1f}" for ms in rounds) + " ms")
    if len(rounds) != len(OFF) or len(times["off"]) != len(times["on"]):
        return f"off {len(times['off'])} times, not {len(OFF) + 1}"
    for ms, meant in zip(rounds, OFF):
        # The pin comes so long after the chip is off, which it is after 5 to 26 ms.
        if not meant * 0.99 <= ms <= meant * 1.01 + (30 if meant == PRESS_MS else 8):
            return f"{ms:.1f} ms, not {meant:.0f}"
    return None
