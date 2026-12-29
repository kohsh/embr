"""What the outside of the chip saw of `shared_uart`."""

from __future__ import annotations

import re
from typing import Optional

from embr.renode.examples import Result, Twin

#: Each line's mark in Renode's log: when it had gone out, in emulated time, the UART's baud
#: rate then, and the UART model's base class.
MARK = re.compile(r"shared_uart: line at ([\d.]+) us, (\d+) baud, (\w+)")


def commands(_board: str, twin: Twin) -> list[str]:
    """Marks each line of letters in Renode's log as it goes out."""
    return [
        f'sysbus.{twin.uart} AddLineHook "{letter * 10}" "print(\'shared_uart: line at %d us, %d baud, %s\' % '
        f"(self.GetMachine().ElapsedVirtualTime.TimeElapsed.TotalMicroseconds, self.BaudRate, "
        f'self.GetType().BaseType.Name))"'
        for letter in "abcd"
    ]


def check(result: Result, _twin: Twin) -> Optional[str]:
    """All 40 lines came, each whole: 1000 times one letter, and no sooner than the UART can send them."""
    lines = [line for line in result.console.splitlines() if re.search(r"[a-d]{4}", line) and "===" not in line
             and re.fullmatch(r"[a-d]*", line)]
    broken = [line for line in lines if len(line) != 1000 or len(set(line)) != 1]
    if broken:
        return f"{len(broken)} broken lines, such as {broken[0][:60]!r}"
    counts = [sum(line[0] == letter for line in lines) for letter in "abcd"]
    if counts != [10] * 4:
        return f"{counts} lines of a, b, c, d, not 10 each"
    return sent_in_time(result)


def sent_in_time(result: Result) -> Optional[str]:
    """From the end of the first line to the end of the last, 39 lines went out: each at least 1000
    letters and a line end, 10 bits each (8N1, or more). A UART that times its bytes
    (renode/models/EmbrUartLine.cs) can't send them sooner; Renode's own UARTs, the STM32s'
    console, send each byte at once, so there is nothing to check."""
    marks = [(float(at), int(baud), model) for at, baud, model in MARK.findall(result.log)]
    if len(marks) != 40:
        return f"{len(marks)} lines marked in Renode's log, not 40"
    if any(model != "EmbrUartLine" for _, _, model in marks):
        return None
    took_us = marks[-1][0] - marks[0][0]
    baud = marks[-1][1]
    least_us = 39 * 1001 * 10 * 1e6 / baud
    if took_us < least_us:
        return (f"the last 39 lines went out in {took_us:.0f} us, less than their bits take at {baud} baud "
                f"({least_us:.0f} us)")
    return None
