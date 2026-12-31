#!/usr/bin/env python3
"""E-20 of docs/design/embr_boot_design.md: the one-time install, rehearsed on the emulated board.

`embr.boot.install_bootloader` runs as it does at the bench, with OpenOCD, against a chip as the
factory or an old firmware leaves it (embr.renode.openocd_probe stands in for the debug probe):

  I1  the install succeeds; the bootloader starts the app that came with it, which confirms itself
  I2  update mode reports the option bytes that the bootloader expects
  I3  the same install again, over a bootloader that is write-protected by now
  I4  the cable comes off between the erase and the write: the install says so, and the next one works
  I5  a chip with read protection: the install refuses, and changes nothing

  python3 python/embr/renode/boot_install.py [--board BOARD] [--firmware-dir DIR] [--fwtool PATH]
"""

from __future__ import annotations

import argparse
import os
import random
import sys
import tempfile
from pathlib import Path
from typing import Callable, Optional

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from embr.boot import install_bootloader  # noqa: E402
from embr.boot.full_image import FlashLayout, make_full_hex  # noqa: E402
from embr.e2e import find_renode  # noqa: E402
from embr.renode.boot_e2e import (  # noqa: E402
    Bench,
    BootBoard,
    Renode,
    default_fwtool,
    resolve_board,
    suite_ports,
    wait_info,
)
from embr.renode.openocd_probe import PORT_VARIABLE, Probe  # noqa: E402

ROOT = Path(__file__).resolve().parents[3]

F4, G4 = "stm32f4", "stm32g4"
#: Each board's family, and the flash that its app has.
BOARDS = {"stm32f411ce_blackpill": (F4, 0x70000), "stm32g474ce_weact": (G4, 0x74000)}
#: The option bytes from the factory, and the same with read protection (level 1).
FACTORY = {F4: install_bootloader.OPTCR_UNPROTECTED, G4: install_bootloader.G4_OPTR_UNPROTECTED}
RDP_LEVEL_1 = 0xBB


def set_options(probe: Probe, mcu: str, bReadProtected: bool = False) -> None:
    """Gives the emulated chip the factory's option bytes, as if it had been powered on with them."""
    value = FACTORY[mcu]
    if mcu == F4:
        if bReadProtected:
            value = (value & ~0xFF00) | (RDP_LEVEL_1 << 8)
        lines = install_bootloader.program_options(value)
    else:
        if bReadProtected:
            value = (value & ~0xFF) | RDP_LEVEL_1
        lines = install_bootloader.program_g4_options(value, install_bootloader.G4_WRP1AR_UNPROTECTED)
    probe.do_reset("halt")
    for line in lines:
        command, *args = line.split()
        if command == "mww":
            probe.write(int(args[0], 0), int(args[1], 0))
    if mcu == G4:
        probe.do_option_load("0")
    probe.do_reset("run")


def stand_in_command(work: Path) -> Path:
    """What the installer runs for OpenOCD: embr.renode.openocd_probe, through this Python.

    The script runs as itself where its first line (`#!/usr/bin/env python3`) is honoured; Windows
    runs only programs and batch files, so there a batch file in @p work starts it."""
    stand_in = Path(__file__).with_name("openocd_probe.py")
    if os.name != "nt":
        return stand_in
    launcher = work / "openocd_probe.cmd"
    launcher.write_text(f'@"{sys.executable}" -B "{stand_in}" %*\r\n', encoding="utf-8")
    return launcher


def rehearse(bench: Bench, renode: Renode, mcu: str, image: Path, bRuns: Callable[[], bool],
             install: Callable[[list[str]], int], old: Optional[Path] = None,
             bOldRuns: Optional[Callable[[], bool]] = None) -> None:
    """I1 to I5 with the full image @p image. @p bRuns says whether its app runs (waiting for it),
    @p install is the installer's main(), @p old the raw flash to start from (else it stays as it is) and
    @p bOldRuns whether that runs."""
    board = bench.board
    assert board.reset_cause_address
    probe = Probe(renode, mcu, (board.reset_cause_address, board.reset_cause_pin))
    os.environ[PORT_VARIABLE] = str(probe.port)
    work = tempfile.TemporaryDirectory(prefix="embr-install-")
    arguments = ["--image", str(image), "--openocd", str(stand_in_command(Path(work.name)))]

    def bInstalls() -> bool:
        sys.stdout.flush()
        return install(arguments) == 0

    try:
        print("I1 the first install")
        if old is not None:
            renode.monitor("pause")
            probe.ask(f"sysbus LoadBinary @{old} 0x08000000")
        set_options(probe, mcu)
        if bOldRuns is not None:
            bench.check("I1 the old firmware runs", bOldRuns(), "it doesn't answer")
        bench.check("I1 the install succeeds", bInstalls(), "see above")
        bench.check("I1 the app runs", bRuns(), "it doesn't answer")

        print("I2 update mode")
        renode.touch()
        info = wait_info(bench, renode, "requested", 90)
        bench.check("I2 the option bytes", info.get("option_bytes") == board.expected_option_bytes,
                    info.get("_text", ""))
        bench.check("I2 the app is confirmed", info.get("app_status") == "1", info.get("_text", ""))

        print("I3 the install over an installed bootloader")
        probe.power_cycle()
        bench.check("I3 the install succeeds", bInstalls(), "see above")
        bench.check("I3 the app runs", bRuns(), "it doesn't answer")

        print("I4 the cable comes off after the erase")
        probe.unplug_before = "program"
        bench.check("I4 the install reports it", not bInstalls(), "it says that all is well")
        probe.unplug_before = None
        bench.check("I4 the flash is empty", probe.read(0x08000000) == 0xFFFFFFFF, "it isn't")
        bench.check("I4 the next install succeeds", bInstalls(), "see above")
        bench.check("I4 the app runs", bRuns(), "it doesn't answer")

        print("I5 a chip with read protection")
        set_options(probe, mcu, bReadProtected=True)
        bench.check("I5 the app still runs", bRuns(), "it doesn't answer")
        probe.seen.clear()
        bench.check("I5 the install refuses", not bInstalls(), "it went ahead")
        changes = sorted({"mww", "mass_erase", "program"} & set(probe.seen))
        bench.check("I5 it changed nothing", not changes, ", ".join(changes))
    finally:
        probe.close()
        work.cleanup()


def run(repo: Path, board: BootBoard, fwtool: Path, scenario: Callable[[Bench, Renode], None]) -> int:
    """Runs @p scenario on a new emulated @p board; 0 when all its checks pass."""
    renode = Renode(repo, find_renode(repo), board, *suite_ports())
    with tempfile.TemporaryDirectory(prefix="embr-install-") as folder:
        bench = Bench(fwtool, board, Path(folder), renode.data_port, renode)
        try:
            scenario(bench, renode)
        except Exception as problem:  # noqa: BLE001 - reported, with the log
            bench.check("the rehearsal runs to its end", False, repr(problem))
        finally:
            renode.close()
    if bench.failures:
        print("\n--- Renode log tail ---\n" + "".join(renode.log[-40:]) + f"\nFAILED: {', '.join(bench.failures)}")
        return 1
    print("\nThe one-time install works.")
    return 0


def main(argv: Optional[list[str]] = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--board", choices=sorted(BOARDS), default="stm32f411ce_blackpill")
    parser.add_argument("--firmware-dir", type=Path)
    parser.add_argument("--fwtool", type=Path, default=default_fwtool(ROOT))
    args = parser.parse_args(argv)

    board = resolve_board(ROOT, args.board, args.firmware_dir)
    mcu, slot_size = BOARDS[args.board]

    def scenario(bench: Bench, renode: Renode) -> None:
        image = bench.work / "full.hex"
        make_full_hex(board.bootloader_elf.with_suffix(".bin"), bench.pack("good", "1.0.0"), image,
                      FlashLayout(slot_address=int(board.load_address, 16) - 0x200, slot_size=slot_size))

        # Any firmware, as far as the install can tell.
        old = bench.work / "old.bin"
        old.write_bytes(random.Random(1).randbytes(512 * 1024))

        def bRuns() -> bool:
            renode.open_port()
            return bench.ask_app("kind=GOOD version=01000000 confirmed=1").startswith(
                "kind=GOOD version=01000000 confirmed=1")

        rehearse(bench, renode, mcu, image, bRuns,
                 lambda arguments: install_bootloader.main([*arguments, "--mcu", mcu]), old)

    return run(ROOT, board, args.fwtool, scenario)


if __name__ == "__main__":
    sys.exit(main())
