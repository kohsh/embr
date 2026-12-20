#!/usr/bin/env python3
"""Embr's reference boards, in one table: each board's name (CMake's
``EMBR_REF_BOARD``), its labels, its CMakePresets.json presets
(``<prefix>-debug`` and ``<prefix>-release``) and the tools it builds with.

The workbench (``embr.py``), the Renode suite (``embr.renode.boot_e2e``) and
CI (``.github/workflows/_reusable-firmware.yml``) read the board-to-preset
mapping from here:

  python3 python/embr/reference_boards.py presets <board>   # FW_DEBUG=..., FW_RELEASE=...
  python3 python/embr/reference_boards.py names             # one board per line

Standard library only.
"""

from __future__ import annotations

import sys
from dataclasses import dataclass
from typing import Optional


@dataclass(frozen=True)
class ReferenceBoard:
    """One reference board."""

    #: The board's name: ``EMBR_REF_BOARD``, the Renode suite's ``--board``.
    name: str
    #: The board, for the workbench's board picker.
    label: str
    #: The chip (and ISA), for the workbench's preset list.
    chip_label: str
    #: Its presets: ``<preset_prefix>-debug`` and ``<preset_prefix>-release``.
    preset_prefix: str
    #: The workbench's prerequisites its firmware builds with.
    required_prereqs: tuple[str, ...]

    @property
    def debug_preset(self) -> str:
        return f"{self.preset_prefix}-debug"

    @property
    def release_preset(self) -> str:
        return f"{self.preset_prefix}-release"

    @property
    def presets(self) -> tuple[str, str]:
        """The debug, then the release preset."""
        return (self.debug_preset, self.release_preset)


REFERENCE_BOARDS: tuple[ReferenceBoard, ...] = (
    ReferenceBoard("stm32f411ce_blackpill", "Black Pill STM32F411CE", "STM32F411CE", "firmware", ("arm_gcc",)),
    ReferenceBoard("stm32g474ce_weact", "WeAct STM32G474CE", "STM32G474CE", "firmware-g474", ("arm_gcc",)),
    ReferenceBoard(
        "rp2350_pico2_arm", "Pico 2 RP2350 (ARM)", "RP2350 Pico 2 (ARM)", "firmware-pico2-arm", ("arm_gcc", "picotool")
    ),
    ReferenceBoard(
        "rp2350_pico2_riscv",
        "Pico 2 RP2350 (RISC-V)",
        "RP2350 Pico 2 (RISC-V)",
        "firmware-pico2-riscv",
        ("riscv_gcc", "picotool"),
    ),
    ReferenceBoard("esp32p4_pico", "Waveshare ESP32-P4-Pico", "ESP32-P4", "firmware-esp32p4", ("esp_idf",)),
    ReferenceBoard("esp32s3_feather", "Adafruit ESP32-S3 Feather", "ESP32-S3", "firmware-esp32s3", ("esp_idf",)),
)

#: The board a bare ``--board`` means.
DEFAULT_BOARD = "stm32f411ce_blackpill"


def find_board(name: str) -> Optional[ReferenceBoard]:
    """The board called @p name, or None."""
    return next((b for b in REFERENCE_BOARDS if b.name == name), None)


def _print_lines(lines: list[str]) -> None:
    # Bytes, so that Windows writes no CR into $GITHUB_ENV.
    sys.stdout.buffer.write("".join(f"{line}\n" for line in lines).encode())
    sys.stdout.flush()


def main(argv: Optional[list[str]] = None) -> int:
    """``presets <board>``: its presets as ``FW_DEBUG=`` / ``FW_RELEASE=`` lines; ``names``: every board."""
    args = sys.argv[1:] if argv is None else argv
    if args == ["names"]:
        _print_lines([b.name for b in REFERENCE_BOARDS])
        return 0
    if len(args) == 2 and args[0] == "presets":
        board = find_board(args[1])
        if board is None:
            print(f"unknown board {args[1]}", file=sys.stderr)
            return 1
        _print_lines([f"FW_DEBUG={board.debug_preset}", f"FW_RELEASE={board.release_preset}"])
        return 0
    print(__doc__, file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main())
