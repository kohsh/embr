"""How punctual the tasks of the `os_sleep` example were, and how long the clocks stood still."""

from __future__ import annotations

import re
from typing import Optional

from embr.renode.examples import LED, SWEEP_MODEL, Result, Twin, edges, sweep_parts

INCLUDES = (SWEEP_MODEL,)
#: The ESP32-S3 takes a minute on a fast computer.
TIMEOUT_S = 400.0
#: The LED's period in milliseconds, half of it.
A_MS = 90.0


def parts(board: str, _twin: Twin) -> str:
    """The pin rises a while after the program has asked for it."""
    return sweep_parts(board)


def commands(_board: str, _twin: Twin) -> list[str]:
    """After some 100 ms, in the middle of a sleep."""
    return ["sysbus.sweep Step 12345678"]


def check(result: Result, _twin: Twin) -> Optional[str]:
    """By the emulator's clock."""
    wrong = re.search(r"WRONG, .*", result.log)
    if wrong:
        return wrong.group(0)
    seen = edges(result, LED)[-40:]
    if len(seen) < 40:
        return f"{len(seen)} changes of the LED"
    gaps = [(b.at - a.at) / 1000 for a, b in zip(seen, seen[1:])]
    stops = [int(at) for at in re.findall(r"(?:power|xosc|lpaon|rtccntl): stopped at (\d+) us", result.log)]
    wakes = [int(at) for at in re.findall(r"(?:power|xosc|lpaon|rtccntl): woke at (\d+) us", result.log)]
    still = sum(max(0, min(wake, seen[-1].at) - max(stop, seen[0].at)) for stop, wake in zip(stops, wakes))
    share = 100 * still / (seen[-1].at - seen[0].at)
    ran = seen[-1].instructions - seen[0].instructions
    print(f"       the LED's turns took {min(gaps):.1f} to {max(gaps):.1f} ms; the clocks stood still {share:.1f} % "
          f"of the time; {ran / (seen[-1].at - seen[0].at):.2f} instructions a microsecond")
    if min(gaps) < A_MS - 4 or max(gaps) > A_MS + 4 or abs(sum(gaps) / len(gaps) - A_MS) > 0.5:
        return "the LED's turns aren't even"
    return None if share > 60 else "the clocks hardly stood still"
