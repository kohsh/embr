#!/usr/bin/env python3
"""Runs the example apps (examples/) on a reference board's Renode twin.

An example prints to its board's UART and ends with `PASS` or
`FAIL: <reason>`. This starts each on its own machine, waits for that line, and
then checks what the program can't know: what the outside of the chip saw
(`CHECKS`).

  python3 python/embr/renode/examples.py --board BOARD [--example NAME]... [--firmware-dir DIR]
"""

from __future__ import annotations

import argparse
import re
import subprocess
import sys
import tempfile
import time
from dataclasses import dataclass
from pathlib import Path
from typing import Callable, Optional

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "python"))
from embr.e2e import find_renode  # noqa: E402
from embr.reference_boards import find_board  # noqa: E402

TIMEOUT_S = 120.0
#: Where the probe sits: outside every board's memory.
PROBE_ADDRESS = 0x70000000
#: The probe's input for the LED.
LED = 0
MONITOR_ERROR = "There was an error executing command"


@dataclass(frozen=True)
class Twin:
    """How a board's twin runs a bare program."""

    #: The machine, renode/<script>.resc.
    script: str
    #: The console's UART.
    uart: str
    #: The LED: its GPIO port, its pin, and whether low lights it.
    led: tuple[str, int, bool]
    #: The ESP32 whose mask ROM and flash image this runs, if it is one.
    esp: Optional[str] = None

    def image(self, folder: Path, name: str) -> Path:
        """The file to run: a program, or on the ESP32s a whole flash."""
        return folder / f"embr_example_{name}{'-full.bin' if self.esp else '.elf'}"

    def load(self, image: Path) -> list[str]:
        """Renode's commands that make the machine and put @p image in it."""
        include = f"include @renode/{self.script}.resc"
        if not self.esp:
            return [include, f"sysbus LoadELF @{image}"]
        rom = "rev0_rom" if self.esp == "esp32s3" else "rom"
        found = next(iter(sorted((ROOT / ".espidf/rom").glob(f"{self.esp}*{rom}.elf"))), None)
        if found is None:
            raise FileNotFoundError(f"the {self.esp}'s mask ROM: python3 -m embr.renode.esp_rom --chip {self.esp}")
        return [
            f"$rom=@.espidf/rom/{self.esp}-rom.bin",
            f"$drom=@.espidf/rom/{self.esp}-drom.bin",
            f"$romelf=@{found}",
            include,
            f"spiflash LoadImage @{image}",
        ]


TWINS: dict[str, Twin] = {
    "stm32f411ce_blackpill": Twin("embr_stm32f411", "usart1", ("gpioPortC", 13, True)),
    "stm32g474ce_weact": Twin("embr_stm32g474", "usart1", ("gpioPortC", 6, False)),
    "rp2350_pico2_arm": Twin("embr_rp2350_arm", "uart0", ("gpio", 25, False)),
    "rp2350_pico2_riscv": Twin("embr_rp2350_riscv", "uart0", ("gpio", 25, False)),
    "esp32p4_pico": Twin("embr_esp32p4", "uart0", ("gpio", 54, False), "esp32p4"),
    "esp32s3_feather": Twin("embr_esp32s3", "uart0", ("gpio", 13, False), "esp32s3"),
}


@dataclass
class Result:
    """What a run left behind."""

    #: Everything the program printed.
    console: str
    #: Renode's log.
    log: str


@dataclass(frozen=True)
class Edge:
    """One change of a probed pin."""

    high: bool
    #: Emulated time in microseconds.
    at: int


def edges(result: Result, pin: int) -> list[Edge]:
    """Every edge the probe saw on its input @p pin."""
    found = re.findall(rf"probe: pin {pin} (high|low) at (\d+) us", result.log)
    return [Edge(level == "high", int(at)) for level, at in found]


def check_blink(result: Result, twin: Twin) -> Optional[str]:
    """The LED lit ten times, for 50 ms each, seen from its pin."""
    lit_level = not twin.led[2]
    seen = edges(result, LED)
    lit = [b.at - a.at for a, b in zip(seen, seen[1:]) if a.high == lit_level]
    if len(lit) != 10:
        return f"the LED lit up {len(lit)} times, not 10"
    wrong = [us for us in lit if not 50_000 <= us <= 52_500]
    return f"the LED was on for {wrong} us, not 50 to 52 ms" if wrong else None


#: What to check after `PASS`, by example; the reason if it is wrong.
CHECKS: dict[str, Callable[[Result, Twin], Optional[str]]] = {
    "blink": check_blink,
}


def verdict(console: str) -> Optional[str]:
    """The program's last word, once it has said it."""
    for line in console.splitlines(keepends=True):
        if line.endswith("\n") and (line.strip() == "PASS" or line.startswith("FAIL")):
            return line.strip()
    return None


def machine(twin: Twin, image: Path, work: Path) -> str:
    """Renode's commands for one run, with the parts around the chip in a platform file in @p work."""
    port, pin, _active_low = twin.led
    parts = work / "parts.repl"
    parts.write_text(
        f"probe: Miscellaneous.EmbrPinProbe @ sysbus {PROBE_ADDRESS:#x}\n\n{port}:\n    {pin} -> probe@{LED}\n",
        encoding="utf-8",
    )
    return "; ".join([
        *twin.load(image),
        "include @renode/models/EmbrPinProbe.cs",
        f"machine LoadPlatformDescription @{parts}",
        f"{twin.uart} CreateFileBackend @{work / 'console.txt'} true",
        "start",
    ])


def run_example(renode: str, twin: Twin, image: Path, work: Path) -> tuple[Optional[str], Result]:
    """Runs one program; its verdict (None: it never gave one) and the traces."""
    console, log = work / "console.txt", work / "renode.log"
    with log.open("w", encoding="utf-8") as out:
        proc = subprocess.Popen(
            [renode, "--disable-xwt", "--console", "--plain", "-e", machine(twin, image, work)],
            cwd=ROOT, stdin=subprocess.PIPE, stdout=out, stderr=subprocess.STDOUT,
        )
        try:
            said, deadline = None, time.monotonic() + TIMEOUT_S
            while said is None and proc.poll() is None and time.monotonic() < deadline:
                time.sleep(0.2)
                if console.is_file():
                    said = verdict(console.read_text(encoding="utf-8", errors="replace"))
                if said is None and MONITOR_ERROR in log.read_text(encoding="utf-8", errors="replace"):
                    break
        finally:
            proc.kill()
            proc.wait()
    text = console.read_text(encoding="utf-8", errors="replace") if console.is_file() else ""
    return said, Result(text, log.read_text(encoding="utf-8", errors="replace"))


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--board", required=True, choices=[*TWINS])
    parser.add_argument("--example", action="append", default=[], help="only this one")
    parser.add_argument("--firmware-dir", type=Path, help="holds embr_example_*.elf (default: the release build's)")
    args = parser.parse_args()

    renode = find_renode(ROOT)
    board = find_board(args.board)
    assert board is not None
    folder = args.firmware_dir or ROOT / "build" / board.release_preset / "examples"
    names = args.example or sorted(p.stem.removeprefix("embr_example_") for p in folder.rglob("embr_example_*.elf"))
    if not names:
        print(f"No examples in {folder}: build {board.release_preset} first.")
        return 1

    failed = []
    twin = TWINS[args.board]
    for name in names:
        started = time.monotonic()
        with tempfile.TemporaryDirectory(prefix="embr-example-") as tmp:
            said, result = run_example(renode, twin, twin.image(folder, name).resolve(),
                                       Path(tmp).resolve())
        problem = said if said != "PASS" else CHECKS.get(name, lambda _r, _t: None)(result, twin)
        if said is None:
            problem = "no verdict"
        print(f"  {'ok  ' if problem is None else 'FAIL'} {args.board} {name}"
              f"{'' if problem is None else ': ' + problem} ({time.monotonic() - started:.0f} s)", flush=True)
        if problem is not None:
            failed.append(name)
            print("--- console\n" + result.console[-2000:] + "\n--- Renode\n" + result.log[-3000:])
    print(f"{len(names) - len(failed)} of {len(names)} examples passed on {args.board}.")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
