#!/usr/bin/env python3
"""Makes an Embr Boot full flash image: the bootloader, and an app package
already installed in its slot, as one Intel HEX file.

The one-time SWD install (embr.boot.install_bootloader) writes it to flash;
Renode and end-to-end suites load it into an emulated board.

  python3 -m embr.boot.full_image --bootloader bootloader.bin \
      --package app.embr --out full.hex \
      --slot-address 0x08010000 --slot-size 0x70000

The slot holds what an update leaves there (boot_contract/slot_layout.h):
the package's 256-byte header at the slot's start, the state words after it
left erased (so the bootloader starts the app on trial and the app confirms
itself), then the body. Erased bytes aren't in the file, so a programmer
leaves them erased.
"""

from __future__ import annotations

import argparse
import re
import sys
from dataclasses import dataclass
from pathlib import Path

#: The package header's size, and where the body starts in the slot
#: (boot_contract/slot_layout.h).
PACKAGE_HEADER_SIZE = 256
SLOT_BODY_OFFSET = 0x200

DEFAULT_FLASH_BASE = 0x08000000
#: Sectors 0-2 on STM32F4, which the bootloader owns (write-protected once installed).
DEFAULT_BOOTLOADER_SIZE = 0xC000


@dataclass(frozen=True)
class FlashLayout:
    """Where the bootloader and app slot sit in flash."""

    slot_address: int
    slot_size: int
    flash_base: int = DEFAULT_FLASH_BASE
    bootloader_size: int = DEFAULT_BOOTLOADER_SIZE


def parse_cmake_hex_vars(cmake_file: Path, prefix: str) -> dict[str, int]:
    """Reads `set(<prefix>... 0x...)` hex constants from a CMake flash map."""
    text = cmake_file.read_text(encoding="utf-8")
    pattern = rf"set\(({re.escape(prefix)}\w+)\s+(0x[0-9A-Fa-f]+)\)"
    return {name: int(value, 16) for name, value in re.findall(pattern, text)}


def segments(bootloader: bytes, package: bytes, layout: FlashLayout) -> list[tuple[int, bytes]]:
    """The full image as (address, bytes) runs: @p bootloader (a raw image
    from @p layout.flash_base) and @p package (a .embr) in the slot."""
    if not bootloader or len(bootloader) > layout.bootloader_size:
        raise ValueError(
            f"the bootloader is {len(bootloader)} bytes; it must fit "
            f"{layout.bootloader_size} bytes"
        )
    if len(package) <= PACKAGE_HEADER_SIZE:
        raise ValueError("the package has no body")
    body = package[PACKAGE_HEADER_SIZE:]
    if SLOT_BODY_OFFSET + len(body) > layout.slot_size:
        raise ValueError(f"the body ({len(body)} bytes) doesn't fit the slot")
    return [
        (layout.flash_base, bootloader),
        (layout.slot_address, package[:PACKAGE_HEADER_SIZE]),
        (layout.slot_address + SLOT_BODY_OFFSET, body),
    ]


def _record(kind: int, address: int, data: bytes) -> str:
    raw = bytes([len(data), (address >> 8) & 0xFF, address & 0xFF, kind]) + data
    return ":" + (raw + bytes([(-sum(raw)) & 0xFF])).hex().upper()


def to_intel_hex(runs: list[tuple[int, bytes]]) -> str:
    """@p runs as Intel HEX: 16-byte data records, an extended linear address
    record at each 64 KB boundary, and the end record."""
    lines = []
    upper = None
    for start, data in runs:
        # Aligned runs keep each 16-byte record inside one 64 KB page.
        if start % 16:
            raise ValueError(f"run at 0x{start:08X} is not 16-byte aligned")
        for offset in range(0, len(data), 16):
            address = start + offset
            if address >> 16 != upper:
                upper = address >> 16
                lines.append(_record(0x04, 0, upper.to_bytes(2, "big")))
            lines.append(_record(0x00, address & 0xFFFF, data[offset:offset + 16]))
    lines.append(_record(0x01, 0, b""))
    return "\n".join(lines) + "\n"


def make_full_hex(bootloader_bin: Path, package: Path, out: Path, layout: FlashLayout) -> None:
    """Writes @p out: the bootloader and @p package installed, as Intel HEX."""
    out.write_text(
        to_intel_hex(segments(bootloader_bin.read_bytes(), package.read_bytes(), layout)),
        encoding="utf-8",
    )


def _int_auto(value: str) -> int:
    return int(value, 0)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--bootloader", required=True, help="bootloader raw .bin")
    parser.add_argument("--package", required=True, help="signed app package (.embr)")
    parser.add_argument("--out", required=True, help="output Intel HEX (.hex)")
    parser.add_argument("--slot-address", type=_int_auto, required=True, help="slot base address (e.g. 0x08010000)")
    parser.add_argument("--slot-size", type=_int_auto, required=True, help="slot size in bytes (e.g. 0x70000)")
    parser.add_argument("--flash-base", type=_int_auto, default=DEFAULT_FLASH_BASE)
    parser.add_argument("--bootloader-size", type=_int_auto, default=DEFAULT_BOOTLOADER_SIZE)
    args = parser.parse_args(argv)
    layout = FlashLayout(
        slot_address=args.slot_address,
        slot_size=args.slot_size,
        flash_base=args.flash_base,
        bootloader_size=args.bootloader_size,
    )
    try:
        make_full_hex(Path(args.bootloader), Path(args.package), Path(args.out), layout)
    except (OSError, ValueError) as e:
        print(f"full_image: {e}", file=sys.stderr)
        return 1
    print(f"Wrote {args.out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
