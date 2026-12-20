"""Validate a reference board's built images with the vendor tools.

What an emulator does not check, the vendor tools do (the plan's
"ROM & binary structural validation" rule):

* every board: the reference bootloader and the ``good`` test app exist;
* RP2350 (``rp2350_pico2_arm`` / ``rp2350_pico2_riscv``): ``picotool info -a``
  on the bootloader's UF2 shows an RP2350 image of the board's ISA
  (``ARM Secure`` / ``RISC-V``) starting at the flash base;
* ESP32 (``esp32p4_pico`` / ``esp32s3_feather``): ``esptool image_info`` on
  ESP-IDF's bootloader, the reference ``factory`` app and every test app
  shows the chip's ID and a valid appended SHA-256; ``gen_esp32part.py``
  parses the partition table, every app partition is 64 KB-aligned; the
  merged ``-full.bin`` is the flash size, with the bootloader image and the
  partition table at their offsets.

Usage::

    python3 -m embr.boot.validate_images --board esp32s3_feather \\
        --build-dir build/firmware-esp32s3-release

The ESP32 checks need ESP-IDF's environment (``esptool.py`` on ``PATH`` and
``IDF_PATH``); ``--esptool`` / ``--picotool`` name the tools explicitly.
"""

from __future__ import annotations

import argparse
import os
import re
import shutil
import subprocess
import sys
from dataclasses import dataclass
from pathlib import Path
from typing import Dict, List, Optional


@dataclass(frozen=True)
class EspBoard:
    """The ESP32 facts the checks compare against."""

    chip: str
    chip_id: int
    bootloader_offset: int
    flash_size: int


ESP_BOARDS: Dict[str, EspBoard] = {
    "esp32p4_pico": EspBoard("esp32p4", 18, 0x2000, 16 * 1024 * 1024),
    "esp32s3_feather": EspBoard("esp32s3", 9, 0x0, 4 * 1024 * 1024),
}

#: RP2350 boards: the ``image type`` picotool reports.
RP2350_BOARDS: Dict[str, str] = {
    "rp2350_pico2_arm": "ARM Secure",
    "rp2350_pico2_riscv": "RISC-V",
}

PARTITION_TABLE_OFFSET = 0x10000
RP2350_FLASH_BASE = 0x10000000


class ValidationError(Exception):
    """An image failed a check."""


def parse_picotool_info(text: str) -> Dict[str, str]:
    """Return picotool's ``key: value`` lines (lower-case keys)."""
    fields: Dict[str, str] = {}
    for line in text.splitlines():
        m = re.match(r"\s*([A-Za-z0-9 _]+?):\s+(\S.*)$", line)
        if m:
            fields.setdefault(m.group(1).strip().lower(), m.group(2).strip())
    return fields


def check_picotool_info(text: str, isa: str) -> None:
    """Raise unless picotool's report is an RP2350 image of @p isa at the flash base."""
    fields = parse_picotool_info(text)
    if fields.get("target chip") != "RP2350":
        raise ValidationError(f"picotool: target chip {fields.get('target chip')!r}, expected 'RP2350'")
    if fields.get("image type") != isa:
        raise ValidationError(f"picotool: image type {fields.get('image type')!r}, expected {isa!r}")
    start = fields.get("binary start", "")
    if not start or int(start, 16) != RP2350_FLASH_BASE:
        raise ValidationError(f"picotool: binary start {start!r}, expected 0x{RP2350_FLASH_BASE:08x}")


def check_esptool_image_info(text: str, board: EspBoard) -> None:
    """Raise unless ``esptool image_info --version 2`` shows @p board's chip and a valid hash."""
    m = re.search(r"Chip ID:\s*(\d+)", text)
    if m is None or int(m.group(1)) != board.chip_id:
        raise ValidationError(f"esptool: chip ID {m.group(1) if m else None}, expected {board.chip_id}")
    if not re.search(r"Validation [Hh]ash:\s*[0-9a-f]{64}\s*\(valid\)", text):
        raise ValidationError("esptool: no valid appended SHA-256 (Validation Hash)")


def parse_partition_csv(text: str) -> List[Dict[str, str]]:
    """Return the rows of ``gen_esp32part.py``'s CSV output."""
    rows: List[Dict[str, str]] = []
    for line in text.splitlines():
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        cols = [c.strip() for c in line.split(",")]
        if len(cols) < 5:
            continue
        rows.append({"name": cols[0], "type": cols[1], "subtype": cols[2], "offset": cols[3], "size": cols[4]})
    return rows


def _size(text: str) -> int:
    m = re.fullmatch(r"(0x[0-9a-fA-F]+|\d+)([KkMm]?)", text)
    if m is None:
        raise ValidationError(f"partition table: unreadable size {text!r}")
    value = int(m.group(1), 0)
    return value * {"": 1, "k": 1024, "m": 1024 * 1024}[m.group(2).lower()]


def check_partitions(rows: List[Dict[str, str]], board: EspBoard) -> None:
    """Raise unless every partition fits the flash and every app partition is 64 KB-aligned."""
    if not rows:
        raise ValidationError("partition table: no partitions")
    for row in rows:
        offset, size = _size(row["offset"]), _size(row["size"])
        if offset % 0x1000 != 0:
            raise ValidationError(f"partition {row['name']}: offset 0x{offset:x} is not 4 KB-aligned")
        if row["type"] == "app" and offset % 0x10000 != 0:
            raise ValidationError(f"partition {row['name']}: app offset 0x{offset:x} is not 64 KB-aligned")
        if offset + size > board.flash_size:
            raise ValidationError(f"partition {row['name']}: ends past the {board.flash_size // 1024 // 1024} MB flash")


def check_full_bin(data: bytes, board: EspBoard) -> None:
    """Raise unless @p data is a merged flash image for @p board."""
    if len(data) != board.flash_size:
        raise ValidationError(f"full image: {len(data)} bytes, expected the flash size {board.flash_size}")
    if data[board.bootloader_offset] != 0xE9:
        raise ValidationError(f"full image: no ESP image (0xE9) at the bootloader offset 0x{board.bootloader_offset:x}")
    if data[PARTITION_TABLE_OFFSET : PARTITION_TABLE_OFFSET + 2] != b"\xaa\x50":
        raise ValidationError(f"full image: no partition table at 0x{PARTITION_TABLE_OFFSET:x}")


def _run(cmd: List[str]) -> str:
    result = subprocess.run(cmd, capture_output=True, text=True)
    if result.returncode != 0:
        raise ValidationError(f"{' '.join(cmd)} failed ({result.returncode}): {result.stderr.strip() or result.stdout.strip()}")
    return result.stdout


def _need(path: Path) -> Path:
    if not path.is_file() or path.stat().st_size == 0:
        raise ValidationError(f"missing or empty: {path}")
    return path


def validate(board: str, build_dir: Path, esptool: Optional[str] = None, picotool: Optional[str] = None) -> List[str]:
    """Run every check for @p board on @p build_dir; return what was checked."""
    boot = build_dir / "reference" / "boot"
    checked = [str(_need(boot / "bootloader" / "embr_reference_bootloader.elf")),
               str(_need(boot / "test_app" / "embr_test_app_good.elf"))]
    if board in RP2350_BOARDS:
        tool = picotool or shutil.which("picotool")
        if not tool:
            raise ValidationError("picotool not found (pass --picotool)")
        uf2 = _need(boot / "bootloader" / "embr_reference_bootloader.uf2")
        check_picotool_info(_run([tool, "info", "-a", str(uf2)]), RP2350_BOARDS[board])
        checked.append(f"{uf2} (picotool)")
    elif board in ESP_BOARDS:
        esp = ESP_BOARDS[board]
        tool = esptool or shutil.which("esptool.py") or shutil.which("esptool")
        if not tool:
            raise ValidationError("esptool not found (export ESP-IDF's environment or pass --esptool)")
        images = [build_dir / "bootloader" / "bootloader.bin", boot / "bootloader" / "embr_reference_bootloader.bin"]
        images += sorted((boot / "test_app").glob("embr_test_app_*.bin"))
        for image in images:
            check_esptool_image_info(
                _run([tool, "--chip", esp.chip, "image_info", "--version", "2", str(_need(image))]), esp
            )
            checked.append(f"{image} (esptool)")
        idf = os.environ.get("IDF_PATH", "")
        gen = Path(idf) / "components" / "partition_table" / "gen_esp32part.py"
        if not gen.is_file():
            raise ValidationError("gen_esp32part.py not found (set IDF_PATH)")
        table = _need(build_dir / "partition_table" / "partition-table.bin")
        check_partitions(parse_partition_csv(_run([sys.executable, str(gen), str(table)])), esp)
        checked.append(f"{table} (gen_esp32part)")
        full = _need(boot / "bootloader" / "embr_reference_bootloader-full.bin")
        check_full_bin(full.read_bytes(), esp)
        checked.append(str(full))
    return checked


def main(argv: Optional[List[str]] = None) -> int:
    """Command-line entry point: 0 when every check passes."""
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--board", required=True)
    parser.add_argument("--build-dir", required=True, type=Path)
    parser.add_argument("--esptool", default=None)
    parser.add_argument("--picotool", default=None)
    args = parser.parse_args(argv)
    try:
        for item in validate(args.board, args.build_dir, args.esptool, args.picotool):
            print(f"ok  {item}")
    except ValidationError as exc:
        print(f"FAIL {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
