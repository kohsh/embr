"""Running firmware in Renode for people: the pieces of a product's emulator
launcher (Renode, the panel window, a host program on the serial port).

- start_renode(): Renode with a monitor script, its output discarded.
- SerialBridge: keeps a host program's TCP port joined to the board's
  serial port (an emulated UART or USB CDC), reconnecting after resets.
- open_usb_port(): has the emulated computer (EmbrUsbOtgFs.cs) open the
  board's serial port once it enumerates.

Finding Renode and waiting on ports: embr.e2e.
"""

from __future__ import annotations

import socket
import subprocess
import threading
import time
from pathlib import Path


def start_renode(renode_bin: str, script: str, cwd: Path, quiet: bool = True) -> subprocess.Popen:
    """Starts Renode headless running @p script (monitor commands)."""
    out = subprocess.DEVNULL if quiet else None
    return subprocess.Popen(
        [renode_bin, "--disable-xwt", "--console", "-e", script],
        cwd=cwd, stdin=subprocess.PIPE, stdout=out, stderr=out,
    )


def open_usb_port(cmd_port: int, timeout_s: float = 30.0) -> bool:
    """Has the emulated computer open the board's serial port (DTR), once enumerated."""
    deadline = time.monotonic() + timeout_s
    while time.monotonic() < deadline:
        try:
            with socket.create_connection(("127.0.0.1", cmd_port), timeout=6.0) as sock:
                stream = sock.makefile("rw", encoding="ascii", newline="\n")
                while time.monotonic() < deadline:
                    stream.write("state\n")
                    stream.flush()
                    if "configured=1" in stream.readline():
                        stream.write("open\n")
                        stream.flush()
                        return "dtr=" in stream.readline()
                    time.sleep(0.2)
        except OSError:
            time.sleep(0.2)
    return False


class SerialBridge:
    """Joins a host program's TCP port to the board's serial TCP port, and
    joins them again whenever either side goes away (a reset, a re-plug)."""

    def __init__(self, host_port: int, serial_port: int, host: str = "127.0.0.1") -> None:
        self.host = host
        self.host_port = host_port
        self.serial_port = serial_port
        self.stop_event = threading.Event()
        self.thread = threading.Thread(target=self._run, daemon=True)

    def start(self) -> None:
        self.thread.start()

    def stop(self) -> None:
        self.stop_event.set()

    def _pipe(self, src: socket.socket, dst: socket.socket) -> None:
        try:
            while not self.stop_event.is_set():
                data = src.recv(1024)
                if not data:
                    break
                dst.sendall(data)
        except OSError:
            pass

    def _connect(self, port: int) -> socket.socket:
        s = socket.create_connection((self.host, port), timeout=1.0)
        s.settimeout(None)
        s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        return s

    def _run(self) -> None:
        while not self.stop_event.is_set():
            socks: list[socket.socket] = []
            try:
                socks.append(self._connect(self.serial_port))
                socks.append(self._connect(self.host_port))
                t1 = threading.Thread(target=self._pipe, args=(socks[0], socks[1]), daemon=True)
                t2 = threading.Thread(target=self._pipe, args=(socks[1], socks[0]), daemon=True)
                t1.start()
                t2.start()
                while t1.is_alive() and t2.is_alive() and not self.stop_event.is_set():
                    time.sleep(0.1)
            except OSError:
                time.sleep(0.25)
            finally:
                for s in socks:
                    try:
                        s.close()
                    except OSError:
                        pass
