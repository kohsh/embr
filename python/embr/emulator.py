"""Running firmware in Renode for people: the pieces of a product's emulator
launcher (Renode, the panel window, a host program on the serial port).

- start_renode(): Renode with a monitor script, its output discarded.
- compile_models_once(): the same script, with all of its C# models built as one.
- own_settings(): Renode's settings in a folder of its own, for runs side by side.
- SerialBridge: keeps a host program's TCP port joined to the board's
  serial port (an emulated UART or USB CDC), reconnecting after resets.
- open_usb_port(): has the emulated computer (EmbrUsbOtgFs.cs) open the
  board's serial port once it enumerates.

Finding Renode and waiting on ports: embr.e2e.
"""

from __future__ import annotations

import hashlib
import os
import re
import socket
import subprocess
import threading
import time
from pathlib import Path

#: `include @<path>` on a line of its own, in a script or between the `;` of a monitor line.
_INCLUDE = re.compile(r"^\s*include\s+@(\S+)\s*$")
#: Where the models were, in a script that is being flattened.
_MODELS = "$embr_models"
#: A `using` directive of a C# file.
_USING = re.compile(r"^[ \t]*using\s+[\w.]+\s*;[ \t]*\r?$", re.MULTILINE)


def start_renode(renode_bin: str, script: str, cwd: Path, quiet: bool = True) -> subprocess.Popen:
    """Starts Renode headless running @p script (monitor commands)."""
    out = subprocess.DEVNULL if quiet else None
    return subprocess.Popen(
        [renode_bin, "--disable-xwt", "--console", "-e", script],
        cwd=cwd, stdin=subprocess.PIPE, stdout=out, stderr=out,
    )


def own_settings(folder: Path) -> list[str]:
    """Renode's arguments for settings of its own in @p folder. Renode keeps the monitor's history,
    and a lock on its settings, beside its settings file: two at once with the same file, and one
    of them stops ("The process cannot access the file ... history")."""
    folder.mkdir(parents=True, exist_ok=True)
    config = folder / "renode.config"
    config.write_text(f"[general]\nhistory-path = {folder / 'history'}\n", encoding="utf-8")
    return ["--config", str(config)]


def compile_models_once(script: str, cwd: Path, out: Path | None = None) -> str:
    """@p script (monitor commands, run in @p cwd) with each C# model it includes, also through
    the `.resc` files it includes, built in one file.

    Renode builds each included `.cs` file by itself, about a quarter of a second each: some
    seconds for a machine with twenty models, before the program runs. This includes all the
    models as one file instead, where the first was, and each `.resc` as a copy in @p out
    (default: `build/renode-scripts` in @p cwd) without its `.cs` lines. The other commands
    stay as they were, so Renode's log still shows them; paths are still taken from @p cwd.
    """
    out = out or cwd / "build" / "renode-scripts"
    models: list[str] = []

    def flat(lines: list[str]) -> list[str]:
        kept: list[str] = []
        in_macro = False
        for line in lines:
            found = None if in_macro else _INCLUDE.match(line)
            if line.count('"""') % 2:
                in_macro = not in_macro
            if found is not None and found.group(1).endswith(".cs"):
                if found.group(1) not in models:
                    models.append(found.group(1))
                kept.append(_MODELS)
            elif found is not None and found.group(1).endswith(".resc"):
                kept.extend(flat((cwd / found.group(1)).read_text(encoding="utf-8").splitlines()))
            else:
                kept.append(line)
        return kept

    commands: list[str] = []
    for command in script.split(";"):
        found = _INCLUDE.match(command)
        if found is None or not found.group(1).endswith((".cs", ".resc")):
            commands.append(command)
            continue
        lines = flat([command.strip()])
        if lines == [_MODELS]:
            commands.append(_MODELS)
            continue
        if _MODELS in lines:
            commands.append(_MODELS)
        lines = [line for line in lines if line != _MODELS]
        copy = out / f"script-{_hash(chr(10).join(lines))}.resc"
        _write_once(copy, "\n".join(lines) + "\n")
        commands.append(f" include @{copy.resolve().as_posix()}")
    if not models:
        return script
    usings: list[str] = []
    bodies: list[str] = []
    for model in models:
        text = (cwd / model).read_text(encoding="utf-8")
        usings.extend(u.strip() for u in _USING.findall(text) if u.strip() not in usings)
        bodies.append(f"// {model}\n{_USING.sub('', text)}")
    source = "\n".join([*usings, *bodies])
    built = out / f"models-{_hash(source)}.cs"
    _write_once(built, source)
    first = commands.index(_MODELS)
    return ";".join(f" include @{built.resolve().as_posix()}" if i == first else command
                    for i, command in enumerate(commands) if i == first or command != _MODELS)


def _hash(text: str) -> str:
    return hashlib.sha256(text.encode()).hexdigest()[:16]


def _write_once(path: Path, text: str) -> None:
    """Writes @p path unless it is there: its name is its content's hash. Whole or not at all,
    as another run may read it meanwhile."""
    if path.exists():
        return
    path.parent.mkdir(parents=True, exist_ok=True)
    part = path.with_name(f"{path.name}.{os.getpid()}.{threading.get_ident()}.part")
    part.write_text(text, encoding="utf-8")
    try:
        part.replace(path)
    except OSError:
        part.unlink(missing_ok=True)  # Another run has just written the same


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
