"""The other end of the wire for the `uart_dma` example, and what it must have seen."""

from __future__ import annotations

import re
from typing import Optional

from embr.renode.examples import Result, Twin

INCLUDES = ("renode/models/EmbrUartBench.cs",)


def parts(board: str, _twin: Twin) -> str:
    uart = "usart2" if board.startswith("stm32") else "uart1"
    return f"\nbench: Miscellaneous.EmbrUartBench @ none\n    uart: {uart}\n"


def check(result: Result, _twin: Twin) -> Optional[str]:
    """4 KB came back at the line's full speed, and a cancelled reply stopped."""
    errors = re.findall(r"\[ERROR\] ((?:\w+: )?(?:the chip is at|asked for|a byte is written).*)", result.log)
    if errors:
        return errors[0]
    reply = re.search(r"reply of 4096 bytes, (\d+) wrong, in (\d+) us", result.log)
    if reply is None or reply.group(1) != "0":
        return "the 4 KB reply was wrong or didn't come"
    # 4095 bytes of 10 us after the first. More means gaps between them.
    if not 40000 <= int(reply.group(2)) <= 42500:
        return f"the reply took {reply.group(2)} us, not 41 ms"
    cut = re.search(r"reply cut off after (\d+) bytes, (\d+) wrong", result.log)
    # 2 to 3 ms at 100 bytes a millisecond, and what waited in the FIFO.
    if cut is None or cut.group(2) != "0" or not 150 <= int(cut.group(1)) <= 450:
        return "the cancelled reply didn't stop where it should"
    return None
