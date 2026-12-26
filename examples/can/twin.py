"""CANHub + second CAN node wiring and outside checks for the `can` example."""

from __future__ import annotations

from typing import Optional

from embr.renode.examples import Result, Twin

INCLUDES = ("renode/models/EmbrCanPeer.cs",)


def _controller(board: str) -> str:
    return "fdcan1" if board == "stm32g474ce_weact" else "twai0"


def parts(board: str, twin: Twin) -> str:
    """Attach the peer CAN node to sysbus so it can be connected to CANHub."""
    del twin
    ctrl = _controller(board)
    return (
        "\ncanpeer: CAN.EmbrCanPeer @ sysbus 0x70001000\n"
        f"    faultTarget: {ctrl}\n"
    )


def commands(board: str, twin: Twin) -> list[str]:
    """Create a Renode CANHub and connect both the chip and the peer node."""
    del twin
    ctrl = _controller(board)
    return [
        'emulation CreateCANHub "canhub"',
        f"connector Connect sysbus.{ctrl} canhub",
        "connector Connect sysbus.canpeer canhub",
    ]


def check(result: Result, twin: Twin) -> Optional[str]:
    """Verify the peer node observed every phase on the outside of the chip."""
    required = [
        "peer: echo ok",
        "peer: filter probe",
        "peer: load 1000 ok",
        "peer: bus-error held",
        "peer: bus-error released after bus-off",
        "peer: post-recovery ok",
    ]
    if twin.script == "embr_stm32g474":
        required.append("peer: fd64 ok")
    for marker in required:
        if marker not in result.log:
            return f"CAN peer did not observe '{marker}'"
    return None
