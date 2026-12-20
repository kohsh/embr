#!/usr/bin/env python3
"""Makes an Embr Boot full flash image: the bootloader, and an app package
already installed in its slot, as one Intel HEX, UF2 or raw .bin file.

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

On ESP32 the "bootloader" is the merged flash image the build writes
(<name>-full.bin: ESP-IDF's bootloader, partition table, info block and the
update-mode factory app, from flash offset 0), and the output a raw .bin
with the package overlaid in the slot, for esptool or Renode:

  python3 -m embr.boot.full_image --bootloader embr_reference_bootloader-full.bin \
      --package app.embr --out full.bin --flash-base 0 \
      --slot-address 0x8FE00 --slot-size 0x200200
"""

from __future__ import annotations

import argparse
import re
import struct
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

UF2_MAGIC_START0 = 0x0A324655
UF2_MAGIC_START1 = 0x9E5D5157
UF2_MAGIC_END = 0x0AB16F30
UF2_FLAG_FAMILY_ID_PRESENT = 0x00002000
UF2_BLOCK_SIZE = 512
UF2_PAYLOAD_SIZE = 256
UF2_FAMILY_RP2350_ARM_S = 0xE48BFF59
UF2_FAMILY_RP2350_RISCV = 0xE48BFF5A
UF2_FAMILY_ALIASES = {
    "rp2350-arm": UF2_FAMILY_RP2350_ARM_S,
    "rp2350_arm": UF2_FAMILY_RP2350_ARM_S,
    "arm": UF2_FAMILY_RP2350_ARM_S,
    "rp2350-riscv": UF2_FAMILY_RP2350_RISCV,
    "rp2350_riscv": UF2_FAMILY_RP2350_RISCV,
    "riscv": UF2_FAMILY_RP2350_RISCV,
}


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


def overlay_bin(base: bytes, package: bytes, layout: FlashLayout) -> bytes:
    """A raw flash image from @p layout.flash_base: @p base (a whole flash
    image, which may already span the slot) with @p package installed in the
    slot, the state words erased (0xFF)."""
    if len(package) <= PACKAGE_HEADER_SIZE:
        raise ValueError("the package has no body")
    body = package[PACKAGE_HEADER_SIZE:]
    if SLOT_BODY_OFFSET + len(body) > layout.slot_size:
        raise ValueError(f"the body ({len(body)} bytes) doesn't fit the slot")
    slot = layout.slot_address - layout.flash_base
    if slot < 0:
        raise ValueError("the slot starts below the flash base")
    image = bytearray(base)
    end = slot + SLOT_BODY_OFFSET + len(body)
    if len(image) < end:
        image.extend(b"\xff" * (end - len(image)))
    # Whatever the base held in the slot is erased, as an update leaves it.
    slot_end = min(slot + layout.slot_size, len(image))
    image[slot:slot_end] = b"\xff" * (slot_end - slot)
    image[slot:slot + PACKAGE_HEADER_SIZE] = package[:PACKAGE_HEADER_SIZE]
    image[slot + SLOT_BODY_OFFSET:end] = body
    return bytes(image)


def make_full_bin(base_bin: Path, package: Path, out: Path, layout: FlashLayout) -> None:
    """Writes @p out: @p base_bin with @p package installed, as a raw image."""
    out.write_bytes(overlay_bin(base_bin.read_bytes(), package.read_bytes(), layout))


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


def parse_family_id(value: str) -> int:
    """Parses a UF2 family ID (hex/int or alias like `rp2350-arm` / `rp2350-riscv`)."""
    key = value.strip().lower()
    if key in UF2_FAMILY_ALIASES:
        return UF2_FAMILY_ALIASES[key]
    return int(value, 0)


def to_uf2(runs: list[tuple[int, bytes]], family_id: int = UF2_FAMILY_RP2350_ARM_S) -> bytes:
    """@p runs as UF2: 256-byte payload per 512-byte UF2 block with @p family_id."""
    blocks_data: list[tuple[int, bytes]] = []
    for start, data in runs:
        if start % UF2_PAYLOAD_SIZE:
            raise ValueError(f"run at 0x{start:08X} is not {UF2_PAYLOAD_SIZE}-byte aligned")
        for offset in range(0, len(data), UF2_PAYLOAD_SIZE):
            chunk = data[offset:offset + UF2_PAYLOAD_SIZE]
            if len(chunk) < UF2_PAYLOAD_SIZE:
                chunk = chunk + b"\xff" * (UF2_PAYLOAD_SIZE - len(chunk))
            blocks_data.append((start + offset, chunk))

    num_blocks = len(blocks_data)
    out = bytearray(num_blocks * UF2_BLOCK_SIZE)
    for block_no, (addr, payload) in enumerate(blocks_data):
        struct.pack_into(
            "<IIIIIIII256s220xI",
            out,
            block_no * UF2_BLOCK_SIZE,
            UF2_MAGIC_START0,
            UF2_MAGIC_START1,
            UF2_FLAG_FAMILY_ID_PRESENT,
            addr,
            UF2_PAYLOAD_SIZE,
            block_no,
            num_blocks,
            family_id,
            payload,
            UF2_MAGIC_END,
        )
    return bytes(out)


def make_full_uf2(
    bootloader_bin: Path,
    package: Path,
    out: Path,
    layout: FlashLayout,
    family_id: int = UF2_FAMILY_RP2350_ARM_S,
) -> None:
    """Writes @p out: the bootloader and @p package installed, as RP2350 UF2."""
    out.write_bytes(
        to_uf2(segments(bootloader_bin.read_bytes(), package.read_bytes(), layout), family_id=family_id)
    )


def _int_auto(value: str) -> int:
    return int(value, 0)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--bootloader", required=True, help="bootloader raw .bin")
    parser.add_argument("--package", required=True, help="signed app package (.embr)")
    parser.add_argument("--out", required=True, help="output image (.hex, .uf2 or .bin)")
    parser.add_argument("--slot-address", type=_int_auto, required=True, help="slot base address (e.g. 0x08010000)")
    parser.add_argument("--slot-size", type=_int_auto, required=True, help="slot size in bytes (e.g. 0x70000)")
    parser.add_argument("--flash-base", type=_int_auto, default=DEFAULT_FLASH_BASE)
    parser.add_argument("--bootloader-size", type=_int_auto, default=DEFAULT_BOOTLOADER_SIZE)
    parser.add_argument("--uf2", action="store_true", help="write UF2 instead of Intel HEX")
    parser.add_argument(
        "--family-id",
        default=f"0x{UF2_FAMILY_RP2350_ARM_S:08X}",
        help="UF2 family ID (e.g. 0xE48BFF59 / rp2350-arm or 0xE48BFF5A / rp2350-riscv)",
    )
    args = parser.parse_args(argv)
    layout = FlashLayout(
        slot_address=args.slot_address,
        slot_size=args.slot_size,
        flash_base=args.flash_base,
        bootloader_size=args.bootloader_size,
    )
    out_path = Path(args.out)
    use_uf2 = args.uf2 or out_path.suffix.lower() == ".uf2"
    try:
        if out_path.suffix.lower() == ".bin":
            make_full_bin(Path(args.bootloader), Path(args.package), out_path, layout)
        elif use_uf2:
            make_full_uf2(
                Path(args.bootloader),
                Path(args.package),
                out_path,
                layout,
                family_id=parse_family_id(args.family_id),
            )
        else:
            make_full_hex(Path(args.bootloader), Path(args.package), out_path, layout)
    except (OSError, ValueError) as e:
        print(f"full_image: {e}", file=sys.stderr)
        return 1
    print(f"Wrote {args.out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
