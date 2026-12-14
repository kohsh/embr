"""The firmware packages an updater has to cope with, for a board's
bootloader test apps (Embr Boot's test_app kinds: good, nusb, hang, crsh,
late), packed and signed with embr_boot_tool.

Each package is named for what it tests, numbered in a sensible order:
good apps at three versions, the apps that hang or crash, an unsigned image
(the device asks for a button press), one signed by a key it doesn't trust
under a key id it does (refused), and images for another board, another
load address, or too large for the slot.

  python3 -m embr.boot.packages --fwtool ... --apps DIR --prefix embr_test_app_ \
      --key KEY --board-id 0x0F411E01 --load-address 0x08010200 --slot-size 458752
"""

from __future__ import annotations

import argparse
import subprocess
import sys
from dataclasses import dataclass
from pathlib import Path

# A seed no bootloader holds: signatures with it are forged under key id 0.
STRANGER_SEED = "a5" * 32

# (name, test app, version, signing: "test" | "stranger" | None, extra pack options)
PACKAGES = [
    ("01-good-1.0.0", "good", "1.0.0", "test", []),
    ("02-good-1.1.0", "good", "1.1.0", "test", []),
    ("03-good-2.0.0", "good", "2.0.0", "test", []),
    ("04-nousb-1.0.0", "nusb", "1.0.0", "test", []),
    ("05-hang-2.1.0", "hang", "2.1.0", "test", []),
    ("06-crash-2.2.0", "crsh", "2.2.0", "test", []),
    ("07-late-crash-2.3.0", "late", "2.3.0", "test", []),
    ("08-unsigned-good-1.3.0", "good", "1.3.0", None, []),
    ("09-forged-good-1.4.0", "good", "1.4.0", "stranger", []),
    ("10-wrong-board-good-1.5.0", "good", "1.5.0", "test", ["--board-id", "0x0BADB0A2"]),
    ("11-wrong-address-good-1.6.0", "good", "1.6.0", "test", ["--load-address", "0x08020200"]),
    ("12-too-large-9.0.0", "too-large", "9.0.0", "test", []),
    ("13-needs-newer-bootloader-1.7.0", "good", "1.7.0", "test", ["--min-protocol-minor", "99"]),
]


@dataclass(frozen=True)
class Board:
    """What the packages are made for."""

    apps: Path  # the directory holding <prefix><kind>.bin
    prefix: str  # e.g. "embr_test_app_"
    key: Path  # the signing seed the bootloader trusts (key id 0)
    board_id: str
    load_address: str
    slot_size: int

    def app(self, kind: str) -> Path:
        return self.apps / f"{self.prefix}{kind}.bin"


def build(fwtool: Path, board: Board, out: Path) -> list[Path]:
    """Packs every package into @p out; returns them. Raises on failure."""
    out.mkdir(parents=True, exist_ok=True)
    stranger = out / "stranger_seed.hex"
    stranger.write_text(STRANGER_SEED + "\n")
    too_large = out / "too_large.bin"
    # A good app padded past the slot (header included).
    too_large.write_bytes(board.app("good").read_bytes().ljust(board.slot_size + 4096, b"\xff"))

    made = []
    for name, app, version, key, extra in PACKAGES:
        binary = too_large if app == "too-large" else board.app(app)
        target = out / f"{name}.embr"
        cmd = [str(fwtool), "pack", "--in", str(binary), "--out", str(target), "--version", version]
        if key is not None:
            cmd += ["--key", str(board.key if key == "test" else stranger), "--key-id", "0"]
        if "--board-id" not in extra:
            cmd += ["--board-id", board.board_id]
        if "--load-address" not in extra:
            cmd += ["--load-address", board.load_address]
        result = subprocess.run(cmd + extra, capture_output=True, text=True)
        if result.returncode != 0 or not target.exists():
            raise RuntimeError(f"packing {name} failed: {result.stdout}{result.stderr}")
        made.append(target)
    return made


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--fwtool", type=Path, required=True)
    parser.add_argument("--apps", type=Path, required=True, help="the directory of the test apps' .bin files")
    parser.add_argument("--prefix", default="embr_test_app_")
    parser.add_argument("--key", type=Path, required=True)
    parser.add_argument("--board-id", required=True)
    parser.add_argument("--load-address", required=True)
    parser.add_argument("--slot-size", type=int, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    board = Board(args.apps, args.prefix, args.key, args.board_id, args.load_address, args.slot_size)
    try:
        for package in build(args.fwtool, board, args.out):
            print(package)
    except (OSError, RuntimeError) as ex:
        print(f"packages: {ex}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
