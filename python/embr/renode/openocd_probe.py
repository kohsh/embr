#!/usr/bin/env python3
"""A debug probe for a board in Renode, so that a script for OpenOCD can run against it.

OpenOCD itself runs the script, with its own target file: the Tcl, its control flow and the exit
code are real. Only the commands that need the hardware (`mrw`, `mww`, `reset`, `program` and the
flash drivers' `mass_erase` and `option_load`) come here, over a TCP port, and work the emulated
chip's own flash registers, as OpenOCD's drivers do. So a flash that is write-protected refuses.

As a program it takes OpenOCD's place: `install_bootloader.py --openocd openocd_probe.py`.
The port is in EMBR_PROBE_PORT, and OpenOCD is the one on the PATH. With `--ask` it sends one
command and prints the reply: OpenOCD's Tcl (Jim) has no `socket` on Windows, so there the script
asks through it.
"""

from __future__ import annotations

import os
import re
import shutil
import socket
import socketserver
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path
from typing import TYPE_CHECKING, Callable, Optional

if TYPE_CHECKING:
    from embr.renode.boot_e2e import Renode

PORT_VARIABLE = "EMBR_PROBE_PORT"
FLASH = 0x08000000
#: KEYR takes these to unlock CR, OPTKEYR the others to unlock the option bytes.
KEYS, OPTION_KEYS = (0x45670123, 0xCDEF89AB), (0x08192A3B, 0x4C5D6E7F)

#: One of Renode's log messages, with its colour and the end of its line.
LOG_MESSAGE = re.compile(r"(?:\x1b\[\d+m)?\[\d\d:\d\d:\d\d\.\d+\] \[\w+\][^\n]*\n?")

#: What replaces OpenOCD's hardware commands. Each sends itself and gets "ok <result>" or "error <why>".
TCL = """
proc embr_probe {args} {
    if {[llength [info commands socket]]} {
        set probe [socket stream 127.0.0.1:$::env(EMBR_PROBE_PORT)]
        puts $probe $args
        flush $probe
        gets $probe reply
        close $probe
    } else {
        set reply [exec {@PYTHON@} -B {@SCRIPT@} --ask {*}$args]
    }
    if {[lindex $reply 0] ne "ok"} { return -code error $reply }
    return [lindex $reply 1]
}
proc init {} { embr_probe init }
proc reset {{how run}} { embr_probe reset $how }
proc mrw {address} { embr_probe mrw $address }
proc mww {address value} { embr_probe mww $address $value }
proc flash {args} { embr_probe flash {*}$args }
proc program {image args} { embr_probe program $image {*}$args }
foreach driver {stm32f2x stm32l4x} {
    if {[llength [info commands $driver]]} { proc $driver {args} { embr_probe {*}$args } }
}
"""


class ProbeError(RuntimeError):
    """What the chip or the probe refuses."""


def read_hex(image: Path) -> dict[int, bytes]:
    """An Intel HEX file's runs of bytes, by address."""
    runs: dict[int, bytearray] = {}
    base, start, end = 0, -1, -1
    for number, line in enumerate(image.read_text().split(), 1):
        record = bytes.fromhex(line[1:])
        if line[0] != ":" or sum(record) & 0xFF or len(record) != record[0] + 5:
            raise ProbeError(f"{image.name}:{number}: not a valid record")
        kind, data = record[3], record[4:-1]
        if kind == 4:
            base = int.from_bytes(data, "big") << 16
        elif kind == 0:
            address = base + int.from_bytes(record[1:3], "big")
            if address != end:
                start = address
                runs[start] = bytearray()
            runs[start] += data
            end = address + len(data)
    return {address: bytes(data) for address, data in runs.items()}


class Chip:
    """How to work one family's flash registers."""

    #: Offsets from the flash interface's base.
    base, keyr, optkeyr, sr, cr = 0, 0, 0, 0, 0
    bytes = 512 * 1024
    errors, busy = 0, 1 << 16
    mass_erase_bits, start = 0, 1 << 16
    lock = 1 << 31
    #: Monitor commands that let the twin take what only a debugger does.
    prepare: tuple[str, ...] = ()

    def sector_bits(self, address: int) -> tuple[int, int]:
        """CR's bits to erase the sector that holds @p address, and the next sector's address."""
        raise NotImplementedError


class Stm32F4(Chip):
    base, keyr, optkeyr, sr, cr = 0x40023C00, 0x04, 0x08, 0x0C, 0x10
    errors = 0x1F2
    mass_erase_bits = 1 << 2
    prepare = ("sysbus.flash_ctl AllowMassErase true",)
    sizes = (0x4000,) * 4 + (0x10000,) + (0x20000,) * 3

    def sector_bits(self, address: int) -> tuple[int, int]:
        end = FLASH
        for number, size in enumerate(self.sizes):
            end += size
            if address < end:
                return (1 << 1) | (number << 3), end
        raise ProbeError(f"0x{address:08X} is outside the flash")


class Stm32G4(Chip):
    base, keyr, optkeyr, sr, cr = 0x40022000, 0x08, 0x0C, 0x10, 0x14
    errors = 0xC3FA
    mass_erase_bits = (1 << 2) | (1 << 15)
    option_load = 1 << 27
    page = 2048

    def sector_bits(self, address: int) -> tuple[int, int]:
        number = (address - FLASH) // self.page
        if not 0 <= number < self.bytes // self.page:
            raise ProbeError(f"0x{address:08X} is outside the flash")
        bank, page = divmod(number, 128)
        return (1 << 1) | (page << 3) | (bank << 11), FLASH + (number + 1) * self.page


CHIPS: dict[str, Callable[[], Chip]] = {"stm32f4": Stm32F4, "stm32g4": Stm32G4}


class Probe:
    """Serves the commands of one board's OpenOCD, until close()."""

    def __init__(self, renode: Renode, mcu: str, pin_cause: tuple[str, str]) -> None:
        self.renode = renode
        self.chip = CHIPS[mcu]()
        self.pin_cause = pin_cause
        #: The command before which the cable comes off, for a rehearsal of that.
        self.unplug_before: Optional[str] = None
        #: Every command that arrived, by its first word.
        self.seen: list[str] = []
        self.marks = 0
        probe = self

        class Handler(socketserver.StreamRequestHandler):
            def handle(self) -> None:
                words = self.rfile.readline().decode().split()
                try:
                    reply = f"ok {probe.command(words)}"
                except (ProbeError, OSError, ValueError) as problem:
                    reply = f"error {problem}"
                self.wfile.write((reply + "\n").encode())

        self.server = socketserver.TCPServer(("127.0.0.1", 0), Handler)
        self.port: int = self.server.server_address[1]
        threading.Thread(target=self.server.serve_forever, daemon=True).start()

    def close(self) -> None:
        self.server.shutdown()
        self.server.server_close()

    # The chip, over Renode's monitor

    def ask(self, command: str) -> str:
        """What the monitor answers to @p command."""
        self.marks += 1
        mark = f"probe-mark-{self.marks}"
        start = len(self.renode.log)
        self.renode.monitor(command)
        self.renode.monitor(f'echo "{mark}"')
        deadline = time.time() + 30
        while time.time() < deadline:
            # Another thread of Renode's logs, and may do so in the middle of an answer.
            said = LOG_MESSAGE.sub("", "".join(self.renode.log[start:]))
            # Alone on its line: the monitor also prints its input.
            if re.search(rf"^\s*{mark}\s*$", said, re.M):
                return said
            time.sleep(0.001)
        raise ProbeError(f"Renode didn't answer: {command}")

    def read(self, address: int) -> int:
        reply = self.ask(f"sysbus ReadDoubleWord 0x{address:08X}")
        values = re.findall(r"^\s*(?:\(\w+\)\s*)?(0x[0-9A-Fa-f]{8})\s*$", reply, re.M)
        if not values:
            raise ProbeError(f"can't read 0x{address:08X}: {reply.strip()}")
        return int(values[-1], 16)

    def write(self, address: int, value: int) -> None:
        self.renode.monitor(f"sysbus WriteDoubleWord 0x{address:08X} 0x{value:08X}")

    def unlock(self) -> None:
        for command in self.chip.prepare:
            self.renode.monitor(command)
        if self.read(self.chip.base + self.chip.cr) & self.chip.lock:
            for key in KEYS:
                self.write(self.chip.base + self.chip.keyr, key)
        self.write(self.chip.base + self.chip.sr, self.chip.errors)

    def erase(self, bits: int, what: str) -> None:
        control = self.chip.base + self.chip.cr
        self.write(control, bits)
        self.write(control, bits | self.chip.start)
        for _ in range(100000):
            status = self.read(self.chip.base + self.chip.sr)
            if not status & self.chip.busy:
                break
        if status & self.chip.errors:
            self.write(self.chip.base + self.chip.sr, self.chip.errors)
            raise ProbeError(f"{what} failed: the flash reports 0x{status & self.chip.errors:X}")

    def relock(self) -> None:
        self.write(self.chip.base + self.chip.cr, self.chip.lock)

    def power_cycle(self) -> None:
        """The cable out and in again: the option bytes in flash take effect."""
        if isinstance(self.chip, Stm32G4):
            self.renode.monitor("sysbus.flash_ctl LoadOptionBytes")
        self.do_reset("run")

    # OpenOCD's commands

    def command(self, words: list[str]) -> str:
        name, *args = words
        self.seen.append(name)
        if name == self.unplug_before:
            raise ProbeError("the cable came off")
        if name == "init" or (name == "flash" and args[0] == "probe"):
            return ""
        if name == "mrw":
            return f"0x{self.read(int(args[0], 0)):08X}"
        if name == "mww":
            self.write(int(args[0], 0), int(args[1], 0))
            return ""
        handler = getattr(self, "do_" + name, None)
        if handler is None:
            raise ProbeError(f"the probe has no command {' '.join(words)}")
        handler(*args)
        return ""

    def do_reset(self, how: str) -> None:
        if how not in ("halt", "run", "init"):
            raise ProbeError(f"reset {how}?")
        self.renode.monitor("pause")
        self.renode.monitor(f"sysbus WriteDoubleWord {self.pin_cause[0]} {self.pin_cause[1]}")
        self.ask("machine Reset")
        if how == "run":
            self.renode.monitor("start")

    def do_mass_erase(self, _bank: str) -> None:
        self.unlock()
        self.erase(self.chip.mass_erase_bits, "the mass erase")
        self.relock()

    def do_option_load(self, _bank: str) -> None:
        """Which also resets the chip."""
        if not isinstance(self.chip, Stm32G4):
            raise ProbeError("this chip's driver has no option_load")
        self.unlock()
        for key in OPTION_KEYS:
            self.write(self.chip.base + self.chip.optkeyr, key)
        self.write(self.chip.base + self.chip.cr, self.chip.option_load)
        self.do_reset("halt")

    def do_program(self, image: str, *options: str) -> None:
        """As OpenOCD's: a reset, an erase of each sector that the image touches, the write, the check."""
        if set(options) - {"verify"}:
            raise ProbeError(f"program {' '.join(options)}?")
        self.do_reset("halt")
        runs = read_hex(Path(image))
        self.unlock()
        erased = FLASH
        for address, data in sorted(runs.items()):
            erased = max(erased, address)
            while erased < address + len(data):
                bits, erased = self.chip.sector_bits(erased)
                self.erase(bits, f"the erase for 0x{address:08X}")
        self.relock()
        self.ask(f"sysbus LoadHEX @{image}")
        if "verify" in options:
            for address, data in runs.items():
                for offset in {0, (len(data) // 2) & ~3, (len(data) - 4) & ~3}:
                    if data[offset:offset + 4] != self.read(address + offset).to_bytes(4, "little"):
                        raise ProbeError(f"0x{address + offset:08X} doesn't read back as written")


def ask(words: list[str]) -> str:
    """The probe's reply to the command @p words, over its port."""
    with socket.create_connection(("127.0.0.1", int(os.environ[PORT_VARIABLE]))) as connection:
        connection.sendall((" ".join(words) + "\n").encode())
        return connection.makefile().readline().strip()


def main() -> int:
    """OpenOCD's command line, with the probe's own settings left out; or `--ask` and a command."""
    if sys.argv[1:2] == ["--ask"]:
        print(ask(sys.argv[2:]))
        return 0
    openocd = shutil.which("openocd")
    if openocd is None or PORT_VARIABLE not in os.environ:
        print(f"openocd_probe: needs OpenOCD on the PATH, and {PORT_VARIABLE}", file=sys.stderr)
        return 2
    files = [value for option, value in zip(sys.argv[1:], sys.argv[2:]) if option == "-f"]
    target = next(name for name in files if name.startswith("target/"))
    with tempfile.TemporaryDirectory(prefix="embr-probe-") as folder:
        commands = Path(folder) / "probe.tcl"
        commands.write_text(TCL.replace("@PYTHON@", sys.executable).replace("@SCRIPT@", str(Path(__file__).resolve())))
        return subprocess.run([openocd, "-c", "adapter driver dummy", "-f", target, "-f", str(commands),
                               "-f", files[-1]]).returncode


if __name__ == "__main__":
    sys.exit(main())
