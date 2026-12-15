"""Building blocks for end-to-end tests of firmware in Renode.

A product's suite runs its own checks with these:

- find_renode(), wait_tcp(), wait_until(), recv_exact(): finding Renode and
  waiting on it.
- Processes: starts programs (Renode, a host server) and keeps the tail of
  their output to search.
- PanelClient: the panel window's side of EmbrPanelBridge.cs: frames, the
  LED and backlight, and knob turns and presses; wait_stable() waits out a
  redraw in progress.
- TcpRelay: joins two TCP ports, such as an emulated UART and a host
  server.
- UsbHostControl: the emulated computer's command port (EmbrUsbOtgFs.cs).
- save_rgb565_ppm(): a frame as a PPM picture.
"""

from __future__ import annotations

import hashlib
import shutil
import socket
import struct
import subprocess
import sys
import threading
import time
from collections.abc import Callable
from pathlib import Path


def find_renode(repo: Path) -> str:
    """Renode on PATH, in <repo>/.renode-portable/, or where its installers put it."""
    portable = repo / ".renode-portable"
    for c in (
        shutil.which("renode"),
        shutil.which("Renode"),
        str(portable / "renode"),
        str(portable / "Renode.exe"),
        str(portable / "bin" / "Renode.exe"),
        str(portable / "Renode.app" / "Contents" / "MacOS" / "renode"),
        "/opt/homebrew/bin/renode",
        "/Applications/Renode.app/Contents/MacOS/renode",
        r"C:\Program Files\Renode\bin\Renode.exe",
    ):
        if c and Path(c).is_file():
            return c
    raise FileNotFoundError("Renode not found on PATH, in .renode-portable/, or in standard install paths")


def recv_exact(sock: socket.socket, n: int) -> bytes:
    """Exactly @p n bytes from @p sock; ConnectionError if it closes first."""
    buf = bytearray()
    while len(buf) < n:
        chunk = sock.recv(n - len(buf))
        if not chunk:
            raise ConnectionError("Socket closed")
        buf.extend(chunk)
    return bytes(buf)


def wait_tcp(host: str, port: int, timeout_s: float = 20.0) -> bool:
    """True once something listens on host:port, False after @p timeout_s."""
    deadline = time.monotonic() + timeout_s
    while time.monotonic() < deadline:
        try:
            with socket.create_connection((host, port), timeout=0.3):
                return True
        except OSError:
            time.sleep(0.1)
    return False


def wait_until(pred: Callable[[], bool], timeout_s: float, poll_s: float = 0.05) -> bool:
    """Polls @p pred until it holds or @p timeout_s passes; its last answer."""
    deadline = time.monotonic() + timeout_s
    while time.monotonic() < deadline:
        if pred():
            return True
        time.sleep(poll_s)
    return pred()


def save_rgb565_ppm(fb: bytes, width: int, height: int, path: Path) -> None:
    """Writes a little-endian RGB565 frame as a binary PPM."""
    rgb = bytearray(width * height * 3)
    for i in range(width * height):
        px = fb[i * 2] | (fb[i * 2 + 1] << 8)
        rgb[i * 3 + 0] = ((px >> 11) & 0x1F) * 255 // 31
        rgb[i * 3 + 1] = ((px >> 5) & 0x3F) * 255 // 63
        rgb[i * 3 + 2] = (px & 0x1F) * 255 // 31
    path.write_bytes(f"P6\n{width} {height}\n255\n".encode("ascii") + bytes(rgb))


class Processes:
    """Programs started for a test, each with the tail of its output."""

    def __init__(self, cwd: Path, keep_lines: int = 400) -> None:
        self.cwd = cwd
        self.keep_lines = keep_lines
        self.procs: list[subprocess.Popen] = []
        self.logs: dict[str, list[str]] = {}
        self.lock = threading.Lock()

    def start(self, name: str, cmd: list[str]) -> subprocess.Popen:
        """Starts @p cmd; its output goes to logs[@p name]."""
        dst = self.logs.setdefault(name, [])
        p = subprocess.Popen(
            cmd, cwd=self.cwd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
            text=True, encoding="utf-8", errors="replace", bufsize=1,
        )
        self.procs.append(p)
        threading.Thread(target=self._collect, args=(p, dst), daemon=True).start()
        return p

    def count(self, name: str, text: str) -> int:
        """How many kept lines of @p name contain @p text."""
        with self.lock:
            return sum(text in line for line in self.logs.get(name, []))

    def tail(self, name: str, lines: int = 40) -> list[str]:
        with self.lock:
            return list(self.logs.get(name, [])[-lines:])

    def stop_all(self, timeout_s: float = 5.0) -> None:
        for p in self.procs:
            if p.poll() is None:
                p.terminate()
        for p in self.procs:
            try:
                p.wait(timeout_s)
            except subprocess.TimeoutExpired:
                p.kill()

    def _collect(self, proc: subprocess.Popen, dst: list[str]) -> None:
        assert proc.stdout is not None
        for line in proc.stdout:
            with self.lock:
                dst.append(line.rstrip())
                del dst[: -self.keep_lines]


class PanelClient:
    """The panel window's end of EmbrPanelBridge.cs, without a window."""

    def __init__(self, host: str, port: int, width: int, height: int) -> None:
        self.width = width
        self.height = height
        self.frame_bytes = width * height * 2
        self.sock = socket.create_connection((host, port), timeout=5.0)
        self.sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self.lock = threading.Lock()
        self.fb = bytes(self.frame_bytes)
        self.led_on = False
        self.backlight_pct = 0
        self.frames_rx = 0
        self.size_mismatch: tuple[int, int] | None = None  # a frame of another size
        self.stop_ev = threading.Event()
        self.rx_thread = threading.Thread(target=self._rx_loop, daemon=True)
        self.rx_thread.start()

    def _rx_loop(self) -> None:
        try:
            while not self.stop_ev.is_set():
                hdr = recv_exact(self.sock, 8)
                if hdr[:2] != b"VF":
                    break
                width, height = struct.unpack_from("<HH", hdr, 4)
                if (width, height) != (self.width, self.height):
                    self.size_mismatch = (width, height)
                    break
                data = recv_exact(self.sock, self.frame_bytes)
                with self.lock:
                    self.led_on = hdr[2] != 0
                    self.backlight_pct = hdr[3]
                    self.fb = data
                    self.frames_rx += 1
        except OSError:
            pass

    def snapshot(self) -> tuple[int, bool, int, bytes]:
        """(frames received, LED on, backlight %, the last frame)."""
        with self.lock:
            return self.frames_rx, self.led_on, self.backlight_pct, self.fb

    def wait_for(
        self, predicate: Callable[[int, bool, int, bytes], bool], timeout_s: float = 10.0, desc: str = ""
    ) -> bool:
        """Waits until @p predicate(*snapshot()) holds; on a timeout, says
        what it waited for (@p desc) and what the panel last showed on
        stderr."""
        if wait_until(lambda: predicate(*self.snapshot()), timeout_s):
            return True
        print(f"[e2e] TIMEOUT waiting for: {desc} (last: {self.describe()})", file=sys.stderr)
        return False

    def wait_stable(
        self,
        key: Callable[[bytes], object],
        accept: Callable[[object], bool] = lambda _k: True,
        frames: int = 8,
        timeout_s: float = 15.0,
        desc: str = "",
    ) -> bytes | None:
        """Waits until @p key(frame) has been the same over @p frames frames
        in a row and @p accept(key) holds, and returns that frame (None on a
        timeout, which is reported like wait_for()).

        The bridge sends the frame buffer as it stands on a wall-clock tick,
        so one snapshot can catch the firmware halfway through a redraw,
        more often the slower the host runs the emulator. Keying on the part
        of the screen under test (a header, a row) and asking for it to hold
        still skips half-drawn frames without waiting on the rest of the
        screen, which may animate."""
        deadline = time.monotonic() + timeout_s
        last_n = -1
        last_key: object = None
        same = 0
        while time.monotonic() < deadline:
            n, _led, _bl, fb = self.snapshot()
            if n != last_n:
                k = key(fb)
                same = same + 1 if (last_n >= 0 and k == last_key) else 1
                last_n, last_key = n, k
                if same >= frames and accept(k):
                    return fb
            time.sleep(0.01)
        print(f"[e2e] TIMEOUT waiting for a stable frame: {desc} (last: {self.describe()})", file=sys.stderr)
        return None

    def describe(self) -> str:
        """The panel's state in one line, for failure messages."""
        n, led, bl, fb = self.snapshot()
        return f"frames={n} led={int(led)} backlight={bl}% frame={hashlib.sha256(fb).hexdigest()[:12]}"

    def turn_encoder(self, enc_id: int, detents: int) -> None:
        self.sock.sendall(struct.pack("<BBbB", ord("E"), enc_id, detents, 0))

    def set_button(self, btn_id: int, pressed: bool) -> None:
        self.sock.sendall(struct.pack("<BBBB", ord("B"), btn_id, 1 if pressed else 0, 0))

    def press_button(self, btn_id: int, virtual_ms: int = 80) -> None:
        """Presses a knob for @p virtual_ms of the machine's time (10 ms steps)."""
        units_10ms = max(1, min(255, (virtual_ms + 9) // 10))
        self.sock.sendall(struct.pack("<BBBB", ord("P"), btn_id, units_10ms, 0))

    def close(self) -> None:
        self.stop_ev.set()
        try:
            self.sock.close()
        except OSError:
            pass


class TcpRelay:
    """Joins two local TCP ports once both listen (within 15 s of start())."""

    def __init__(self, port_a: int, port_b: int) -> None:
        self.port_a = port_a
        self.port_b = port_b
        self.stop_ev = threading.Event()
        self.thread = threading.Thread(target=self._run, daemon=True)

    def start(self) -> None:
        self.thread.start()

    def stop(self) -> None:
        self.stop_ev.set()

    def _pipe(self, src: socket.socket, dst: socket.socket) -> None:
        try:
            while not self.stop_ev.is_set():
                d = src.recv(1024)
                if not d:
                    break
                dst.sendall(d)
        except OSError:
            pass

    def _run(self) -> None:
        a = b = None
        deadline = time.monotonic() + 15.0
        while not self.stop_ev.is_set() and time.monotonic() < deadline:
            try:
                a = socket.create_connection(("127.0.0.1", self.port_a), timeout=1.0)
                b = socket.create_connection(("127.0.0.1", self.port_b), timeout=1.0)
                break
            except OSError:
                for s in (a, b):
                    if s is not None:
                        s.close()
                a = b = None
                time.sleep(0.1)
        if a is None or b is None:
            return
        for s in (a, b):
            s.settimeout(None)
            s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        t1 = threading.Thread(target=self._pipe, args=(a, b), daemon=True)
        t2 = threading.Thread(target=self._pipe, args=(b, a), daemon=True)
        t1.start()
        t2.start()
        while not self.stop_ev.is_set() and t1.is_alive() and t2.is_alive():
            time.sleep(0.05)
        for s in (a, b):
            try:
                s.close()
            except OSError:
                pass


class UsbHostControl:
    """Line client for the emulated computer's command port (EmbrUsbOtgFs.cs)."""

    def __init__(self, port: int) -> None:
        self.sock = socket.create_connection(("127.0.0.1", port), timeout=10.0)
        self.stream = self.sock.makefile("rw", encoding="ascii", newline="\n")

    def send(self, cmd: str) -> dict[str, bool]:
        """Sends @p cmd (state, open, close, touch, suspend, ...); the flags it reports."""
        self.stream.write(cmd + "\n")
        self.stream.flush()
        line = self.stream.readline().strip()
        return {k: v == "1" for k, v in (kv.split("=") for kv in line.split())}

    def close(self) -> None:
        try:
            self.sock.close()
        except OSError:
            pass
