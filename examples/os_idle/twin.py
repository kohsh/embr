"""Whether the core stood still while the tasks of the `os_idle` example waited."""

from __future__ import annotations

from typing import Optional

from embr.renode.examples import LED, Result, Twin, edges

#: Percent of a busy core's instructions. ESP-IDF's timer task takes 4 to 5 of them for the 1 kHz tick.
MOST = {"esp32p4": 8.0, "esp32s3": 8.0}


def commands(board: str, _twin: Twin) -> list[str]:
    """Long time slices on the ESP32-S3: at the end of each, Renode lets a stopped Xtensa core go on."""
    return ['emulation SetGlobalQuantum "0.001"'] if board == "esp32s3_feather" else []


def check(result: Result, twin: Twin) -> Optional[str]:
    """What the first core ran while the tasks waited, against a core that is busy."""
    seen = edges(result, LED)
    if len(seen) < 4:
        return f"{len(seen)} changes of the LED, not 4"
    busy, idle = ((off.instructions - on.instructions) / (off.at - on.at) for on, off in (seen[-4:-2], seen[-2:]))
    share = 100 * idle / busy
    print(f"       the core ran {share:.1f} % of the time")
    most = MOST.get(twin.esp or "", 1.5)
    return None if share <= most else f"the core ran {share:.1f} % of the time, not {most} at most"
