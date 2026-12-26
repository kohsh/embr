"""The wire that `gpio_irq` needs."""

from __future__ import annotations

from embr.renode.examples import LOOP_PINS, Twin


def parts(board: str, _twin: Twin) -> str:
    """A wire from the output to the input."""
    (out_port, out_pin), (in_port, in_pin) = LOOP_PINS[board]
    return f"\n{out_port}:\n    {out_pin} -> {in_port}@{in_pin}\n"
