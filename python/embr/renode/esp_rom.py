"""Fetch and cache the Espressif mask-ROM images the ESP32 Renode twins execute.

The ESP32 twins run the chip's real mask ROM, then the real ESP-IDF 2nd-stage
bootloader from the flash image. Embr does not redistribute the ROMs: this
module downloads pinned Espressif releases once, checks their SHA-256, and
keeps only the files a twin needs under ``.espidf/rom/`` (git-ignored).

ESP32-P4 (ECO5, rev v3.x):

* ``esp32p4-rom.bin``: the full ROM dump (code and initialised data) shipped
  with Espressif QEMU, loaded at 0x4FC00000;
* ``esp32p4_rev300_rom.elf``: the matching ROM symbols from
  ``espressif/esp-rom-elfs`` (Apache-2.0), loaded only for symbol names.

ESP32-S3 (rev v0.x, ``--chip esp32s3``):

* ``esp32s3-rom.bin``: the 384 KB ROM dump shipped with Espressif QEMU, loaded
  at 0x40000000;
* ``esp32s3-drom.bin``: its data-bus view (ROM offset 0x40000, 128 KB), loaded
  at 0x3FF00000, cut from the dump;
* ``esp32s3_rev0_rom.elf``: the matching ROM symbols.

Usage::

    python3 -m embr.renode.esp_rom [--chip esp32p4|esp32s3] [--dest DIR]
"""

from __future__ import annotations

import argparse
import hashlib
import io
import sys
import tarfile
import urllib.request
from dataclasses import dataclass
from pathlib import Path
from typing import Dict, List

_REPO = Path(__file__).resolve().parents[3]
DEFAULT_ROM_DIR = _REPO / ".espidf" / "rom"


@dataclass(frozen=True)
class RomAsset:
    """A file taken out of a pinned release archive."""

    name: str
    url: str
    archive_sha256: str
    member: str
    sha256: str


# The ROM dump is identical in every host build of a QEMU release, so the
# smallest archive is used on every host.
ESP32P4_ROM_ASSETS: List[RomAsset] = [
    RomAsset(
        name="esp32p4-rom.bin",
        url=(
            "https://github.com/espressif/qemu/releases/download/esp-develop-9.2.2-20261109/"
            "qemu-riscv32-softmmu-esp_develop_9.2.2_20261109-aarch64-apple-darwin.tar.xz"
        ),
        archive_sha256="18b6b9dc75463abce3a2f4c41feb93cc3c400938ced7d60e2cd7634622e250d7",
        member="qemu/share/qemu/esp32p4-rom.bin",
        sha256="bc3adbf938e7bc24ccdbd0ab8e5a27ff2947ba3de25d230a15fe552fcbaa1f09",
    ),
    RomAsset(
        name="esp32p4_rev300_rom.elf",
        url="https://github.com/espressif/esp-rom-elfs/releases/download/20260528/esp-rom-elfs-20260528.tar.gz",
        archive_sha256="caa463d3cbef2430a5a35847c1d9f2f152403b17a802050927ff60c8da54fe46",
        member="esp32p4_rev300_rom.elf",
        sha256="90e723f71fe4701adee7e40bfab6971d8ecf5e356f4d5a81e77743248abc3a97",
    ),
]


_ESP_ROM_ELFS = "https://github.com/espressif/esp-rom-elfs/releases/download/20260528/esp-rom-elfs-20260528.tar.gz"
_ESP_ROM_ELFS_SHA256 = "caa463d3cbef2430a5a35847c1d9f2f152403b17a802050927ff60c8da54fe46"

ESP32S3_ROM_ASSETS: List[RomAsset] = [
    RomAsset(
        name="esp32s3-rom.bin",
        url=(
            "https://github.com/espressif/qemu/releases/download/esp-develop-9.2.2-20261109/"
            "qemu-xtensa-softmmu-esp_develop_9.2.2_20261109-aarch64-apple-darwin.tar.xz"
        ),
        archive_sha256="35d0b68908c90697f997543e0c604d4462b46abff7c4bcb07ba513dcc300c792",
        member="qemu/share/qemu/esp32s3_rev0_rom.bin",
        sha256="b5c7090cc22efce51c1323cef31ca96fcd673a5b1d1b1017e219d393f2659913",
    ),
    RomAsset(
        name="esp32s3_rev0_rom.elf",
        url=_ESP_ROM_ELFS,
        archive_sha256=_ESP_ROM_ELFS_SHA256,
        member="esp32s3_rev0_rom.elf",
        sha256="c0ce0f338d1de1bdc6efbef1591779a2a42c1ab7d759d3c6ae8ae63a7dd34cfd",
    ),
]

# --chip: the chip's assets.
CHIP_ROM_ASSETS: Dict[str, List[RomAsset]] = {
    "esp32p4": ESP32P4_ROM_ASSETS,
    "esp32s3": ESP32S3_ROM_ASSETS,
}

# The ESP32-S3 ROM's data-bus view: (offset, length) in the dump.
_ESP32S3_DROM = (0x40000, 0x20000)


def _sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _fetch(asset: RomAsset) -> bytes:
    with urllib.request.urlopen(asset.url, timeout=120) as resp:  # noqa: S310 - pinned https URL
        archive = resp.read()
    if _sha256(archive) != asset.archive_sha256:
        raise RuntimeError(f"{asset.url}: SHA-256 mismatch")
    with tarfile.open(fileobj=io.BytesIO(archive)) as tar:
        member = tar.extractfile(asset.member)
        if member is None:
            raise RuntimeError(f"{asset.url}: {asset.member} missing")
        data = member.read()
    if _sha256(data) != asset.sha256:
        raise RuntimeError(f"{asset.member}: SHA-256 mismatch")
    return data


def ensure_esp32p4_rom(dest: Path = DEFAULT_ROM_DIR) -> Dict[str, Path]:
    """Return ``{"rom": <bin>, "romelf": <elf>}``, downloading what is missing or stale."""
    return ensure_rom("esp32p4", dest)


def ensure_rom(chip: str, dest: Path = DEFAULT_ROM_DIR) -> Dict[str, Path]:
    """Return the twin's ROM files (``rom``, ``romelf``; ``drom`` on the ESP32-S3).

    Downloads what is missing or stale.
    """
    dest.mkdir(parents=True, exist_ok=True)
    paths: Dict[str, Path] = {}
    for asset in CHIP_ROM_ASSETS[chip]:
        path = dest / asset.name
        if not path.is_file() or _sha256(path.read_bytes()) != asset.sha256:
            print(f"[esp_rom] fetching {asset.name}", file=sys.stderr)
            path.write_bytes(_fetch(asset))
        paths["rom" if asset.name.endswith(".bin") else "romelf"] = path
    if chip == "esp32s3":
        offset, length = _ESP32S3_DROM
        drom = dest / "esp32s3-drom.bin"
        data = paths["rom"].read_bytes()[offset : offset + length]
        if not drom.is_file() or drom.read_bytes() != data:
            drom.write_bytes(data)
        paths["drom"] = drom
    return paths


def main(argv: List[str] | None = None) -> int:
    """Command-line entry point: print the cached paths."""
    parser = argparse.ArgumentParser(description="Fetch an ESP32 mask ROM for Renode.")
    parser.add_argument("--chip", choices=sorted(CHIP_ROM_ASSETS), default="esp32p4")
    parser.add_argument("--dest", type=Path, default=DEFAULT_ROM_DIR)
    args = parser.parse_args(argv)
    for key, path in ensure_rom(args.chip, args.dest).items():
        print(f"{key}={path}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
