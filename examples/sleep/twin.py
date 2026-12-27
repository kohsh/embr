"""Whether the core stood still while the `sleep` example slept, and what woke it."""

from __future__ import annotations

import re
from typing import Optional

from embr.renode.examples import LED, SWEEP_MODEL, Result, Twin, edges, sweep_parts

INCLUDES = (SWEEP_MODEL,)
ROUNDS = 400
#: Percent of a busy core's instructions. ESP-IDF's timer task takes 4 to 5 of them for the 1 kHz tick.
MOST = 8


def parts(board: str, _twin: Twin) -> str:
    """The sweep between the two pins."""
    return sweep_parts(board)


def commands(board: str, _twin: Twin) -> list[str]:
    """Long time slices on the ESP32-S3: at the end of each, Renode lets a stopped Xtensa core go on.

    That looks like work, and it makes up for an interrupt that was missed.
    """
    return ['emulation SetGlobalQuantum "0.001"'] if board == "esp32s3_feather" else []


def check(result: Result, _twin: Twin) -> Optional[str]:
    """Next to no instructions ran while it slept, against a core that is busy."""
    seen = edges(result, LED)
    if len(seen) < 6:
        return f"{len(seen)} changes of the LED, not 6"
    # The LED's level depends on the board; its changes come in pairs.
    phases = [(off.instructions - on.instructions) / (off.at - on.at) for on, off in zip(seen[-6::2], seen[-5::2])]
    busy, *asleep = phases
    shares = [100 * rate / busy for rate in asleep]
    print("       the core ran " + " and ".join(f"{share:.1f} %" for share in shares) + " of the time")
    if max(shares) > MOST:
        return f"the core ran {max(shares):.0f} % of the time that it slept"
    places = re.findall(r"sweep: window 0 round \d+: at (0x[0-9A-F]+)", result.log)
    if len(places) != ROUNDS:
        return f"{len(places)} interrupts of the pin, not {ROUNDS}"
    print(f"       {len(places)} interrupts at {len(set(places))} different instructions")
    return None
