#!/usr/bin/env python3
"""EmbrUartSocket's check (renode/models/EmbrUartSocket.cs), on the F411 twin running an example.

- The console's bytes from before the first client are kept for it.
- All 256 byte values go through and come back from an echo (EmbrUartEcho.cs), several times over.
- A new client takes the socket over; the one before is closed.
- A reset of the machine leaves the connection alone.
- A client that doesn't read doesn't stop the emulation, and what waits for it stays bounded.

Usage: uart_socket.py --elf <an F411 example's ELF> [--twice]. --twice: two at once, each on free ports.
"""

from __future__ import annotations

import argparse
import re
import socket
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path
from typing import Optional

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "python"))
from embr.e2e import find_renode  # noqa: E402
from embr.emulator import own_settings  # noqa: E402

#: A backstop for an emulator that hangs: a host clock's wait, which only decides then.
BACKSTOP_S = 120.0
LISTENING = re.compile(r"EmbrUartSocket for (\S+) listening on 127\.0\.0\.1:(\d+)")
PARTS = """
echo: Miscellaneous.EmbrUartEcho @ none

echoSocket: Miscellaneous.EmbrUartSocket @ none
    uart: echo
    name: "echo"

consoleSocket: Miscellaneous.EmbrUartSocket @ none
    uart: usart1
"""


class Twin:
    """Renode with the F411 twin, its console and an echo, each on a socket of its own."""

    def __init__(self, renode: str, elf: Path, work: Path) -> None:
        (work / "parts.repl").write_text(PARTS, encoding="utf-8")
        self.log: list[str] = []
        self.proc = subprocess.Popen(
            [renode, *own_settings(work / "renode"), "--disable-xwt", "--console", "--plain"],
            cwd=ROOT, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        threading.Thread(target=self._collect, daemon=True).start()
        for command in ("include @renode/models/EmbrUartSocket.cs", "include @renode/models/EmbrUartEcho.cs",
                        f"$elf=@{elf}", "include @renode/embr_stm32f411.resc", "sysbus LoadELF $elf",
                        f"machine LoadPlatformDescription @{(work / 'parts.repl').as_posix()}"):
            self.monitor(command)
        self.ports = self._ports()

    def _collect(self) -> None:
        assert self.proc.stdout
        for line in self.proc.stdout:
            self.log.append(line)

    def monitor(self, command: str) -> None:
        assert self.proc.stdin
        self.proc.stdin.write(command + "\n")
        self.proc.stdin.flush()

    def _ports(self) -> dict[str, int]:
        """Each UART's socket port, from the log."""
        deadline = time.monotonic() + BACKSTOP_S
        while time.monotonic() < deadline:
            found = {uart: int(port) for uart, port in LISTENING.findall("".join(self.log))}
            if len(found) == 2:
                return found
            if self.proc.poll() is not None:
                break
            time.sleep(0.1)
        raise RuntimeError("the sockets didn't open:\n" + "".join(self.log[-30:]))

    def close(self) -> None:
        self.monitor("quit")
        try:
            self.proc.wait(timeout=20)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            self.proc.wait()


def connect(port: int) -> socket.socket:
    s = socket.create_connection(("127.0.0.1", port), timeout=BACKSTOP_S)
    s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    return s


def read_until(s: socket.socket, done, what: str) -> bytes:
    """Reads until done(bytes so far); the backstop only for an emulator that hangs."""
    got = b""
    deadline = time.monotonic() + BACKSTOP_S
    while not done(got):
        if time.monotonic() > deadline:
            raise AssertionError(f"{what}: {len(got)} bytes in {BACKSTOP_S:.0f} s: {got[-80:]!r}")
        chunk = s.recv(65536)
        if not chunk:
            raise AssertionError(f"{what}: closed after {len(got)} bytes")
        got += chunk
    return got


def check(renode: str, elf: Path) -> Optional[str]:
    with tempfile.TemporaryDirectory(prefix="embr-uart-socket-") as folder:
        twin = Twin(renode, elf, Path(folder))
        try:
            # The console: what the example says before anybody listens is kept. It has said PASS
            # once the hook says so (its marker in two parts, as Renode echoes the command).
            twin.monitor('sysbus.usart1 AddLineHook "PASS" "print(\'uart_socket: \' + \'console said it\')"')
            twin.monitor("start")
            deadline = time.monotonic() + BACKSTOP_S
            while "uart_socket: console said it" not in "".join(twin.log):
                if time.monotonic() > deadline:
                    return "the example said nothing on its console"
                time.sleep(0.05)
            console = connect(twin.ports["sysbus.usart1"])
            said = read_until(console, lambda b: b"PASS" in b or b"FAIL" in b, "the console")
            if b"===" not in said.split(b"PASS")[0]:
                return f"the console's start is missing: {said[:80]!r}"

            every = bytes(range(256)) * 16
            first = connect(twin.ports["echo"])
            first.sendall(every)
            if read_until(first, lambda b: len(b) >= len(every), "the echo") != every:
                return "the echo sent back other bytes"

            # A new client takes over; the first is closed.
            second = connect(twin.ports["echo"])
            first.settimeout(BACKSTOP_S)
            if first.recv(1) != b"":
                return "the first client wasn't closed when a second came"
            # The machine is reset: the connection stays.
            twin.monitor("machine Reset")
            twin.monitor("start")
            second.sendall(every[::-1])
            if read_until(second, lambda b: len(b) >= len(every), "the echo after a reset") != every[::-1]:
                return "after a reset, the echo sent back other bytes"

            # A client that sends but never reads: the emulation goes on, and the bytes that
            # wait for it stop at 1 MiB.
            third = connect(twin.ports["echo"])
            second.close()
            block = bytes(range(256)) * 256
            full = "EmbrUartSocket: 1048576 bytes wait for a client; the next are lost"
            sent = 0
            deadline = time.monotonic() + BACKSTOP_S
            while full not in "".join(twin.log):  # Past 1 MiB and what the socket's buffers hold
                if time.monotonic() > deadline or sent > 256 << 20:
                    return f"no warning when the bytes for a client that doesn't read passed 1 MiB ({sent} sent)"
                third.sendall(block)
                sent += len(block)
            print(f"       the warning came after {sent >> 10} KiB sent", flush=True)
            console.close()
            again = connect(twin.ports["sysbus.usart1"])
            twin.monitor("machine Reset")
            twin.monitor("start")
            said = read_until(again, lambda b: b"PASS" in b or b"FAIL" in b, "the console while the echo waits")
            if b"PASS" not in said:
                return f"the example failed: {said[-80:]!r}"
            for s in (third, again):
                s.close()
            return None
        finally:
            twin.close()


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--elf", type=Path, required=True, help="an F411 example's ELF, one that prints PASS")
    parser.add_argument("--twice", action="store_true", help="two at once, each on free ports")
    args = parser.parse_args()
    renode = find_renode(ROOT)
    runs = 2 if args.twice else 1
    results: list[Optional[str]] = [None] * runs

    def one(i: int) -> None:
        try:
            results[i] = check(renode, args.elf.resolve())
        except (AssertionError, RuntimeError, OSError) as ex:
            results[i] = str(ex)

    threads = [threading.Thread(target=one, args=(i,)) for i in range(runs)]
    for t in threads:
        t.start()
    for t in threads:
        t.join()
    for i, wrong in enumerate(results):
        print(f"run {i + 1}: {'PASS' if wrong is None else 'FAIL: ' + wrong}")
    return 0 if all(r is None for r in results) else 1


if __name__ == "__main__":
    sys.exit(main())
