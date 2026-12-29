#!/usr/bin/env python3
"""Runs the example apps (examples/) on a reference board's Renode twin.

An example prints to its board's UART and ends with `PASS` or
`FAIL: <reason>`. This starts each on its own machine, waits for that line, and
then checks what the program can't know: what the outside of the chip saw
(`examples/<name>/twin.py`).

  python3 python/embr/renode/examples.py --board BOARD [--example NAME]... [--firmware-dir DIR]
"""

from __future__ import annotations

import argparse
import contextlib
import importlib.util
import re
import subprocess
import sys
import tempfile
import time
from dataclasses import dataclass, replace
from pathlib import Path
from types import ModuleType
from typing import Callable, Optional

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "python"))
from embr.e2e import find_renode  # noqa: E402
from embr.emulator import compile_models_once, own_settings  # noqa: E402
from embr.reference_boards import find_board  # noqa: E402
from embr.renode.openocd_probe import LOG_MESSAGE  # noqa: E402

#: The emulated time a program has to give its verdict: about 4.5 times the longest one needs
#: (uart_dma, 6.7 s on the ESP32-P4). A twin file may give its own (EMULATED_S).
EMULATED_S = 30.0
#: The host time after which the emulator counts as hung, a backstop only: whether a program
#: passes is up to its emulated time, not to how busy the computer is. The slowest program took
#: 58 s on a fast Windows computer (shared_uart, thread-safe, ESP32-S3); with a runner 1.5 times
#: slower and as much load again, about 130 s: this is 4.5 times that.
BACKSTOP_S = 600.0
#: What Renode prints when a program's emulated time is up.
TIME_UP = "embr: the emulated time is up"
#: The most entries a twin's clock may hold: a few for each of its timers.
CLOCK_ENTRIES = 64
#: Where the probe sits: outside every board's memory.
PROBE_ADDRESS = 0x70000000
#: The probe's input for the LED.
LED = 0
#: Renode's warning when a model doesn't take an access of that width: the program got 0.
UNSUPPORTED = re.compile(r"\S+: \[cpu.*?: 0x\w+\] Attempted \w+ (?:read|write) isn't supported by the peripheral.*")
# What Renode prints when a script or a model of the twin is wrong: nothing will run.
TWIN_ERRORS = ("There was an error executing command", "Errors during compilation or loading")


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
    #: Monitor queries, each with the most it may answer once the program has passed: what the twin
    #: should hold no more of.
    limits: tuple[tuple[str, int], ...] = ()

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
    # The RTC's wake-up timer is started again and again: that must not add up in Renode's clock. All examples
    # end with 86 to 88 entries on the F411 and 51 to 53 on the G474; one action for each start, as before,
    # ended with up to 132 and 296 (1,310 at once while sleep_off_sweep ran).
    "stm32f411ce_blackpill": Twin("embr_stm32f411", "usart1", ("gpioPortC", 13, True),
                                  limits=(("sysbus.slow_clock ClockEntries", 90),)),
    "stm32g474ce_weact": Twin("embr_stm32g474", "usart1", ("gpioPortC", 6, False),
                              limits=(("sysbus.slow_clock ClockEntries", 55),)),
    # Every program traps a coprocessor instruction at start; the hook on its fault handler must go with it.
    # Alarms and the OS's tick are set again and again: that must not add up in Renode's clock.
    "rp2350_pico2_arm": Twin("embr_rp2350_arm", "uart0", ("gpio", 25, False),
                             limits=(("sysbus.flash_ctl FaultHandlerHooks", 0),
                                     ("sysbus.gpio ClockEntries", CLOCK_ENTRIES))),
    "rp2350_pico2_riscv": Twin("embr_rp2350_riscv", "uart0", ("gpio", 25, False),
                               limits=(("sysbus.gpio ClockEntries", CLOCK_ENTRIES),)),
    # ESP-IDF sets its timer's alarm and its watchdogs again and again, too.
    "esp32p4_pico": Twin("embr_esp32p4", "uart0", ("gpio", 54, False), "esp32p4",
                         limits=(("sysbus.systimer ClockEntries", CLOCK_ENTRIES),)),
    "esp32s3_feather": Twin("embr_esp32s3", "uart0", ("gpio", 13, False), "esp32s3",
                            limits=(("sysbus.systimer ClockEntries", CLOCK_ENTRIES),)),
}


#: The machines with both of the RP2350's cores: slower, so only for a program that uses them.
BOTH_CORES = {"rp2350_pico2_arm": "embr_rp2350_arm_cores", "rp2350_pico2_riscv": "embr_rp2350_riscv_cores"}

#: The output and the input of examples/support/include/embr/example/loop_pins.h, each a GPIO port and its pin.
LOOP_PINS: dict[str, tuple[tuple[str, int], tuple[str, int]]] = {
    "stm32f411ce_blackpill": (("gpioPortB", 12), ("gpioPortB", 5)),
    "stm32g474ce_weact": (("gpioPortB", 12), ("gpioPortB", 5)),
    "rp2350_pico2_arm": (("gpio", 3), ("gpio", 2)),
    "rp2350_pico2_riscv": (("gpio", 3), ("gpio", 2)),
    "esp32p4_pico": (("gpio", 21), ("gpio", 20)),
    "esp32s3_feather": (("gpio", 6), ("gpio", 5)),
}


@dataclass
class Result:
    """What a run left behind."""

    #: Everything the program printed.
    console: str
    #: Renode's log. It echoes the monitor's commands broken at 80 columns, anywhere in a word: where
    #: depends on the paths in them, so don't look for a command here.
    log: str
    #: Which board, and which of the twin file's VARIANTS ("": it has none).
    board: str = ""
    variant: str = ""


@dataclass(frozen=True)
class Edge:
    """One change of a probed pin."""

    high: bool
    #: Emulated time in microseconds.
    at: int
    #: What the first core had run by then.
    instructions: int


def edges(result: Result, pin: int) -> list[Edge]:
    """Every edge the probe saw on its input @p pin."""
    found = re.findall(rf"probe: pin {pin} (high|low) at (\d+) us, (\d+) instructions", result.log)
    return [Edge(level == "high", int(at), int(run)) for level, at, run in found]


#: The interrupt that comes at every instruction (examples/support/include/embr/example/sweep.h).
SWEEP_MODEL = "renode/models/EmbrIrqSweep.cs"


def sweep_parts(board: str) -> str:
    """Platform text: the sweep between the two loop pins."""
    (window_port, window_pin), (port, pin) = LOOP_PINS[board]
    return (f"\nsweep: Miscellaneous.EmbrIrqSweep @ sysbus 0x70001000\n    Stimulus -> {port}@{pin}\n"
            f"\n{window_port}:\n    {window_pin} -> sweep@0\n")


def check_sweeps(result: Result, windows: int) -> Optional[str]:
    """What is wrong unless @p windows pieces of code were swept to their end."""
    ended = [int(rounds) for rounds in re.findall(r"sweep: window \d+ round (\d+): closed before", result.log)]
    if len(ended) != windows:
        return f"{len(ended)} sweeps got past the code, not {windows}"
    for window, rounds in enumerate(ended):
        places = re.findall(rf"sweep: window {window} round \d+: at (0x[0-9A-F]+)", result.log)
        if len(places) != rounds - 1:
            return f"sweep {window} has {len(places)} interrupts in {rounds - 1} rounds"
        print(f"       sweep {window}: {len(places)} rounds at {len(set(places))} different instructions")
    return None


def twin_file(name: str) -> Optional[ModuleType]:
    """examples/<name>/twin.py, if there is one. It may define

    - parts(board, twin) -> str: platform text for what is wired to the chip;
    - INCLUDES: the models that needs, as paths from Embr's root;
    - EMULATED_S: the emulated seconds to give it, if EMULATED_S here isn't enough;
    - commands(board, twin) -> list[str]: more monitor commands before the start;
    - VARIANTS and variant(board, name) -> list[str]: runs once for each, with these commands too;
    - check(result, twin) -> Optional[str]: what is wrong after `PASS`, or None.
    """
    path = ROOT / "examples" / name / "twin.py"
    if not path.is_file():
        return None
    spec = importlib.util.spec_from_file_location(f"embr_example_{name}", path)
    assert spec is not None and spec.loader is not None
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def verdict(console: str) -> Optional[str]:
    """The program's last word, once it has said it."""
    for line in console.splitlines(keepends=True):
        if line.endswith("\n") and (line.strip() == "PASS" or line.startswith("FAIL")):
            return line.strip()
    return None


def machine(board: str, twin: Twin, outside: Optional[ModuleType], image: Path, work: Path,
            more: list[str]) -> str:
    """Renode's commands up to the start, with the parts around the chip in a platform file in @p work."""
    gpio, pin, _active_low = twin.led
    parts = work / "parts.repl"
    parts.write_text(
        f"probe: Miscellaneous.EmbrPinProbe @ sysbus {PROBE_ADDRESS:#x}\n\n{gpio}:\n    {pin} -> probe@{LED}\n"
        + (outside.parts(board, twin) if hasattr(outside, "parts") else ""),
        encoding="utf-8",
    )
    return "; ".join([
        *twin.load(image),
        "include @renode/models/EmbrPinProbe.cs",
        *(f"include @{path}" for path in getattr(outside, "INCLUDES", ())),
        f"machine LoadPlatformDescription @{parts}",
        # While every core sleeps, time goes on at once and doesn't wait for the host's clock: a
        # program takes nothing from the host but its start, and gives the same results.
        "emulation SetAdvanceImmediately true",
        *(outside.commands(board, twin) if hasattr(outside, "commands") else ()),
        *more,
    ])


def console_to(uart: str, path: Path) -> str:
    """The monitor command that writes each byte @p uart sends to @p path at once. Renode's own
    file backend doesn't let another program read the file while it runs; a socket needs a port,
    which another run may have taken."""
    return ('python "from System.IO import FileStream, FileMode, FileAccess, FileShare; '
            f"out = FileStream('{path.as_posix()}', FileMode.Create, FileAccess.Write, FileShare.ReadWrite); "
            f"self.Machine['sysbus.{uart}'].CharReceived += lambda byte: (out.WriteByte(byte), out.Flush())\"")


class Console:
    """The program's UART, in the file console_to() has Renode write it to."""

    def __init__(self, path: Path) -> None:
        self.text = ""
        self._path = path
        self._bytes = b""

    def connect(self) -> bool:
        """True once Renode has made the file: the machine is there."""
        return self._path.exists()

    def read(self) -> None:
        """Adds what has come in to `text`, waiting a moment if nothing has."""
        with self._path.open("rb") as file:
            file.seek(len(self._bytes))
            more = file.read()
        if not more:
            time.sleep(0.05)
            return
        self._bytes += more
        self.text = self._bytes.decode("utf-8", errors="replace")

    def close(self) -> None:
        """Nothing to close: Renode owns the file."""


def run_example(renode: str, board: str, twin: Twin, outside: Optional[ModuleType], image: Path, work: Path,
                more: list[str], judge: Callable[[str], Optional[str]] = verdict) -> tuple[Optional[str], Result]:
    """Runs one program until @p judge finds a verdict in what it prints; that (None: it never gave
    one) and the traces."""
    log, console_file = work / "renode.log", work / "console.txt"
    console, said = Console(console_file), None
    limit_s = getattr(outside, "EMULATED_S", EMULATED_S)

    def failed() -> bool:
        text = log.read_text(encoding="utf-8", errors="replace")
        return proc.poll() is not None or any(error in text for error in (*TWIN_ERRORS, TIME_UP))

    with log.open("w", encoding="utf-8") as out:
        proc = subprocess.Popen(
            [renode, *own_settings(work / "renode"), "--disable-xwt", "--console", "--plain", "-e",
             compile_models_once(machine(board, twin, outside, image, work, more), ROOT)],
            cwd=ROOT, stdin=subprocess.PIPE, stdout=out, stderr=subprocess.STDOUT, text=True,
        )
        assert proc.stdin is not None
        try:
            # Renode runs it once the machine is made; the file is there from then on.
            proc.stdin.write(console_to(twin.uart, console_file) + "\n")
            proc.stdin.flush()
            # A backstop for a hung emulator only: this waits on the host's clock.
            deadline = time.monotonic() + BACKSTOP_S
            while not (connected := console.connect()) and not failed() and time.monotonic() < deadline:
                time.sleep(0.2)
            if connected:
                # The end of the program's time, in emulated time: the same on every computer. Renode
                # echoes the command into its log: only the action itself writes TIME_UP whole.
                first, rest = TIME_UP.split(" ", 1)
                proc.stdin.write(
                    'python "import sys; from Antmicro.Renode.Time import TimeInterval; '
                    f'self.Machine.ScheduleAction(TimeInterval.FromSeconds({limit_s}), '
                    f'lambda _: sys.stdout.write(\'{first} \' + \'{rest}\'))"\n')
                proc.stdin.write("start\n")
                proc.stdin.flush()
                while said is None and not failed() and time.monotonic() < deadline:
                    console.read()
                    said = judge(console.text)
                if said is None:
                    # A verdict that came just before the time was up.
                    console.read()
                    said = judge(console.text)
            if said is not None:
                for query, _ in twin.limits:
                    proc.stdin.write(f"{query}\n")
                # Renode logs from a thread of its own: let it write what it still has.
                proc.stdin.write("quit\n")
                proc.stdin.flush()
                with contextlib.suppress(subprocess.TimeoutExpired):
                    proc.wait(timeout=20)
        finally:
            console.close()
            proc.kill()
            proc.wait()
    return said, Result(console.text, log.read_text(encoding="utf-8", errors="replace"))


def over_limit(result: Result, twin: Twin) -> Optional[str]:
    """The first of the twin's `limits` that its answer is over, or None."""
    # Renode may log in the middle of its answer.
    said = LOG_MESSAGE.sub("", result.log)
    for query, most in twin.limits:
        found = re.search(re.escape(query) + r"\s*\n\s*(0x[0-9A-Fa-f]+|\d+)\s*$", said, re.MULTILINE)
        if found is None:
            return f"no answer to `{query}`"
        count = int(found.group(1), 0)
        if count > most:
            return f"`{query}` is {count}, more than {most}"
    return None


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--board", required=True, choices=[*TWINS])
    parser.add_argument("--example", action="append", default=[], help="only this one")
    parser.add_argument("--firmware-dir", type=Path, help="holds embr_example_*.elf (default: the release build's)")
    parser.add_argument("--cores", type=int, choices=(1, 2), default=1, help="the twin with both of the RP2350's cores")
    args = parser.parse_args()

    renode = find_renode(ROOT)
    board = find_board(args.board)
    assert board is not None
    folder = args.firmware_dir or ROOT / "build" / board.release_preset / "examples"
    names = args.example or sorted(p.stem.removeprefix("embr_example_") for p in folder.rglob("embr_example_*.elf"))
    if not names:
        print(f"No examples in {folder}: build {board.release_preset} first.")
        return 1

    failed: set[str] = set()
    for name in names:
        outside = twin_file(name)
        # An example may want another machine, such as the one with both of the RP2350's cores.
        twin = TWINS[args.board]
        twin = replace(twin, script=(BOTH_CORES if args.cores == 2 else getattr(outside, "SCRIPTS", {})).get(
            args.board, twin.script))
        for variant in getattr(outside, "VARIANTS", ("",)):
            started = time.monotonic()
            title = f"{name} {variant}".rstrip()
            more = outside.variant(args.board, variant) if variant and outside else []
            with tempfile.TemporaryDirectory(prefix="embr-example-") as tmp:
                said, result = run_example(renode, args.board, twin, outside, twin.image(folder, name).resolve(),
                                           Path(tmp).resolve(), more)
            result = replace(result, board=args.board, variant=variant)
            problem = said
            if said == "PASS":
                refused = UNSUPPORTED.search(result.log)
                problem = refused.group(0) if refused else over_limit(result, twin)
                if problem is None and hasattr(outside, "check"):
                    problem = outside.check(result, twin)
            if said is None:
                limit_s = getattr(outside, "EMULATED_S", EMULATED_S)
                problem = "no verdict" + (
                    f" within {limit_s:.0f} s of emulated time" if TIME_UP in result.log
                    else f" in {BACKSTOP_S:.0f} s: the emulator seems hung" if time.monotonic() - started >= BACKSTOP_S
                    else "")
            print(f"  {'ok  ' if problem is None else 'FAIL'} {args.board} {title}"
                  f"{'' if problem is None else ': ' + problem} ({time.monotonic() - started:.0f} s)", flush=True)
            if problem is not None:
                failed.add(name)
                print("--- console\n" + result.console[-6000:] + "\n--- Renode\n" + result.log[-6000:])
    print(f"{len(names) - len(failed)} of {len(names)} examples passed on {args.board}.")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
