"""How long the `sleep_clocks` example really slept, and whether its clocks came back."""

from __future__ import annotations

import re
from typing import Optional

from embr.renode.examples import LED, SWEEP_MODEL, Result, Twin, edges, sweep_parts

INCLUDES = (SWEEP_MODEL,)
#: The slow clock's rate in Hz: as slow, as usual and as fast as the datasheet allows.
#: And a chip that is back 8 ms late each time, when its timers were due already.
VARIANTS = ("17000", "32000", "47000", "32000 late")
#: Milliseconds with the LED on: one sleep, 25 periods of a timer, a sleep with a watchdog.
PHASES = (250.0, 1000.0, 3000.0)


def parts(board: str, _twin: Twin) -> str:
    """The sweep between the two pins."""
    return sweep_parts(board)


def variant(name: str) -> list[str]:
    """Monitor commands for this rate, at which the watchdog runs, too."""
    rate, _, late = name.partition(" ")
    watchdog = ("lsi_watchdog: Timers.STM32_IndependentWatchdog @ sysbus 0x40003000 "
                f"{{ frequency: {rate}; windowOption: false; defaultPrescaler: 0x4 }}")
    return [
        f"sysbus.slow_clock LsiHz {rate}",
        f"sysbus.slow_clock LateUs {8000 if late else 0}",
        "sysbus Unregister sysbus.iwdg",
        f'machine LoadPlatformDescriptionFromString "{watchdog}"',
    ]


def check(result: Result, _twin: Twin) -> Optional[str]:
    """Real time, by the emulator's clock."""
    wrong = re.search(r"WRONG, .*", result.log)
    if wrong:
        return wrong.group(0)
    seen = edges(result, LED)[-2 * len(PHASES):]
    if len(seen) != 2 * len(PHASES):
        return f"{len(seen)} changes of the LED"
    slept = [(off.at - on.at) / 1000 for on, off in zip(seen[::2], seen[1::2])]
    stops = [int(at) for at in re.findall(r"power: stopped at (\d+) us", result.log)]
    wakes = [int(at) for at in re.findall(r"power: woke at (\d+) us", result.log)]
    stopped = sum(wake - stop for stop, wake in zip(stops, wakes)
                  if seen[-2].at <= stop < seen[-1].at) / (10 * PHASES[-1])
    print("       it slept " + ", ".join(f"{ms:.1f}" for ms in slept)
          + f" ms; the clocks stood still {stopped:.1f} % of the last")
    for ms, meant in zip(slept, PHASES):
        if not meant * 0.99 <= ms <= meant * 1.01 + 1:
            return f"{ms:.1f} ms, not {meant:.0f}"
    return None if stopped > 95 else "it hardly stopped the clocks"
