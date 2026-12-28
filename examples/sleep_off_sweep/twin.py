"""The pin of the `sleep_off_sweep` example, which rises later in each round, also after a reset."""

from __future__ import annotations

import re
from typing import Optional

from embr.renode.examples import LOOP_PINS, SWEEP_MODEL, Result, Twin

INCLUDES = (SWEEP_MODEL,)
TIMEOUT_S = 600.0
#: How many instructions later in each round. Most of the way is waiting for the slow clock; the
#: last hundred count, and each step hits others of them.
VARIANTS = ("13", "11", "7", "5")
#: The RP2350 waits for a whole tick of a millisecond.
RP2350_FACTOR = 7
#: The wake-up pin: port and number.
PINS = {"stm32f411ce_blackpill": ("gpioPortA", 0), "stm32g474ce_weact": ("gpioPortA", 0),
        "rp2350_pico2_arm": ("gpio", 5), "rp2350_pico2_riscv": ("gpio", 5)}


def parts(board: str, _twin: Twin) -> str:
    """The sweep, from the window pin to the wake-up pin."""
    port, pin = PINS[board]
    (window_port, window_pin), _ = LOOP_PINS[board]
    return (f"\nsweep: Miscellaneous.EmbrIrqSweep @ sysbus 0x70001000\n    Stimulus -> {port}@{pin}\n"
            f"\n{window_port}:\n    {window_pin} -> sweep@0\n")


def variant(board: str, name: str) -> list[str]:
    """It goes on counting after a reset, and no key holds the pin."""
    port, pin = PINS[board]
    step = int(name) * (RP2350_FACTOR if board.startswith("rp2350") else 1)
    key = [f"sysbus.{port} Unregister sysbus.{port}.key"] if "f411" in board else []
    return [f"sysbus.sweep Step {step}", "sysbus.sweep OutlivesResets true", *key, f"sysbus.{port} OnGPIO {pin} false"]


def check(result: Result, _twin: Twin) -> Optional[str]:
    """What the twins themselves object to."""
    wrong = re.search(r"WRONG, .*", result.log)
    if wrong:
        return wrong.group(0)
    places = set(re.findall(r"round \d+: at (0x[0-9A-F]+)", result.log))
    counts = " ".join(re.findall(r"(?:rounds|faster|already): (\d+)", result.console))
    print(f"       rounds, before, off: {counts}; at {len(places)} different instructions")
    return None
