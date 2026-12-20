"""Fetch and cache the Espressif mask-ROM images the ESP32 Renode twins execute.

The ESP32-P4 twin runs the chip's real ECO5 (rev v3.x) mask ROM, then the real
ESP-IDF 2nd-stage bootloader from the flash image. Embr does not redistribute
the ROM: this module downloads two pinned Espressif releases once, checks
their SHA-256, and keeps only the two files the twin needs under
``.espidf/rom/`` (git-ignored):

* ``esp32p4-rom.bin``: the full ROM dump (code and initialised data) shipped
  with Espressif QEMU, loaded at 0x4FC00000;
* ``esp32p4_rev300_rom.elf``: the matching ROM symbols from
  ``espressif/esp-rom-elfs`` (Apache-2.0), loaded only for symbol names.

Usage::

    python3 -m embr.renode.esp_rom [--dest DIR]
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
    dest.mkdir(parents=True, exist_ok=True)
    paths: Dict[str, Path] = {}
    for asset in ESP32P4_ROM_ASSETS:
        path = dest / asset.name
        if not path.is_file() or _sha256(path.read_bytes()) != asset.sha256:
            print(f"[esp_rom] fetching {asset.name}", file=sys.stderr)
            path.write_bytes(_fetch(asset))
        paths["rom" if asset.name.endswith(".bin") else "romelf"] = path
    return paths


def main(argv: List[str] | None = None) -> int:
    """Command-line entry point: print the cached paths."""
    parser = argparse.ArgumentParser(description="Fetch the ESP32-P4 mask ROM for Renode.")
    parser.add_argument("--dest", type=Path, default=DEFAULT_ROM_DIR)
    args = parser.parse_args(argv)
    for key, path in ensure_esp32p4_rom(args.dest).items():
        print(f"{key}={path}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
