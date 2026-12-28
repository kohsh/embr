"""The other end of the wire for the `sleep_uart` example, and that the chip really slept."""

from __future__ import annotations

import re
from typing import Optional

from embr.renode.examples import Result, Twin

INCLUDES = ("renode/models/EmbrUartWaker.cs",)
#: The UART and its RX pin (examples/uart_dma/pins.h).
WIRES = {
    "stm32f411ce_blackpill": ("usart2", "gpioPortA", 3),
    "stm32g474ce_weact": ("usart2", "gpioPortA", 3),
    "rp2350_pico2_arm": ("uart1", "gpio", 9),
    "rp2350_pico2_riscv": ("uart1", "gpio", 9),
    "esp32p4_pico": ("uart1", "gpio", 33),
    "esp32s3_feather": ("uart1", "gpio", 18),
}
ROUNDS = 9


def parts(board: str, _twin: Twin) -> str:
    """The other end, on the UART and on its RX pin."""
    uart, port, pin = WIRES[board]
    return f"\nwaker: Miscellaneous.EmbrUartWaker @ none\n    uart: {uart}\n    Rx -> {port}@{pin}\n"


def check(result: Result, _twin: Twin) -> Optional[str]:
    """Each byte came while the clocks stood still, and it was awake long before the message."""
    wrong = re.search(r"WRONG, .*", result.log)
    if wrong:
        return wrong.group(0)
    seen = re.findall(r"(stopped|wakes it|woke) at (\d+) us", result.log)
    took = [int(after[1]) - int(byte[1]) for before, byte, after in zip(seen, seen[1:], seen[2:])
            if (before[0], byte[0], after[0]) == ("stopped", "wakes it", "woke")]
    if len(took) != ROUNDS:
        return f"a byte woke it {len(took)} times, not {ROUNDS}"
    print(f"       awake {min(took)} to {max(took)} us after the byte began")
    return None
