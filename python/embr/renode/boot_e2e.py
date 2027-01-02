#!/usr/bin/env python3
"""
Embr Boot end-to-end test in Renode on the reference board.

Boots embr_reference_bootloader.elf on the emulated STM32F411
(renode/embr_stm32f411_usb.resc, with the stricter EmbrStm32F4Flash and the
USB OTG_FS model) and drives it
with the test host, embr_boot_tool, over the emulated USB cable. The test apps
(embr_test_app_<kind>.bin) are packed and signed with the test key first.

The scenarios run in order on one machine, each starting from the state the
last one left, the way a device lives through its updates:

  E1  a fresh board: update mode, reason no-app
  E2  first install (GOOD 1.0.0): the app boots, confirms itself, answers
  E3  the 1200-baud touch: update mode, reason requested, app still valid
  E4  upgrade to GOOD 1.1.0 from there
  E5  a package signed by an unknown key with a known key ID: refused, the
      installed app untouched
  E6  a reset in the middle of the upload: the next update resumes it
  E7  a HANG app: three watchdog-reset trials, then update mode (failed-trials)
  E8  a LATE app (confirms, then crashes): five crashes, then update mode
      (crash-loop) with the fault recorded
  E9  recovery from the crash loop with GOOD 1.2.0

Usage:
  python3 embr.py --run renode-boot
  python3 python/embr/renode/boot_e2e.py --board stm32f411ce_blackpill
  python3 python/embr/renode/boot_e2e.py --board all

A product runs the same scenarios on its own board with run() and a
BootBoard (its Renode script, bootloader, test apps, key and board ID), and
can add its own scenarios after E9.
"""

from __future__ import annotations

import argparse
import contextlib
import os
import re
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time
from dataclasses import dataclass
from pathlib import Path
from typing import Callable, Optional

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from embr.e2e import find_renode  # noqa: E402
from embr.emulator import compile_models_once, own_settings  # noqa: E402
from embr.reference_boards import DEFAULT_BOARD, find_board  # noqa: E402

# The USB sockets: EMBR_BOOT_E2E_DATA_PORT / EMBR_BOOT_E2E_CMD_PORT move them,
# so that two runs can share a machine.
DATA_PORT = int(os.environ.get("EMBR_BOOT_E2E_DATA_PORT", "19011"))
CMD_PORT = int(os.environ.get("EMBR_BOOT_E2E_CMD_PORT", "19012"))
#: A port for Renode to choose (EmbrUsbHostServer.StartSockets): any one that is free.
ANY_PORT = -1
#: The model's line for each socket it listens on.
LISTENING = re.compile(r"(EmbrUsbData|EmbrUsbCommand) listening on 127\.0\.0\.1:(\d+)")


def default_fwtool(repo: Path) -> Path:
    """The host-debug build's embr_boot_tool: Visual Studio puts it in Debug/, with .exe."""
    folder = repo / "build/host-debug/src/boot/tool"
    for cand in (folder / "embr_boot_tool", folder / "embr_boot_tool.exe", folder / "Debug/embr_boot_tool.exe"):
        if cand.is_file():
            return cand
    return folder / "embr_boot_tool"


def suite_ports() -> tuple[int, int]:
    """The sockets for a suite: any free ones, so that suites can run side by side, unless
    EMBR_BOOT_E2E_DATA_PORT or EMBR_BOOT_E2E_CMD_PORT names them."""
    if "EMBR_BOOT_E2E_DATA_PORT" in os.environ or "EMBR_BOOT_E2E_CMD_PORT" in os.environ:
        return DATA_PORT, CMD_PORT
    return ANY_PORT, ANY_PORT
# The emulator can run well below real time on a loaded machine (CI's macOS
# runners): without its clock (Bench without a machine), give each response
# longer than the tool's 500 ms default, in the computer's time (a board whose
# twin runs slower sets its own, BootBoardProfile.response_timeout_ms). With the
# clock the tool keeps its 500 ms of the device's time (Bench.tool_options).
EMULATOR_RESPONSE_TIMEOUT_MS = 5000
#: How long, in the computer's time, the emulated clock may stand still before a wait gives up
#: (EmulatorStalled): well above what a starved emulator needs to move at all.
STILL_LIMIT_S = 600.0


class EmulatorStalled(RuntimeError):
    """The emulated clock stood still for STILL_LIMIT_S: the emulator has stopped."""


class EmulatedDeadline:
    """A limit that has passed when the emulated clock and the computer's have each had
    @p seconds of their own time, so that a loaded computer that runs the emulator slowly
    doesn't run out of it, and an idle emulator whose time runs ahead doesn't cut it short.
    @p clock: the emulated time in seconds (Renode.emulated_s); None: the computer's only.
    A clock that stands still for @p still_s raises EmulatorStalled; one that fails raises."""

    def __init__(self, clock: Optional[Callable[[], float]], seconds: float,
                 still_s: float = STILL_LIMIT_S) -> None:
        self.clock, self.seconds, self.still_s = clock, seconds, still_s
        self.host_start = self.moved = time.monotonic()
        self.start = self.seen = clock() if clock else 0.0

    def passed(self) -> bool:
        host = time.monotonic()
        if self.clock is None:
            return host - self.host_start >= self.seconds
        now = self.clock()
        if now != self.seen:
            self.seen, self.moved = now, host
        elif host - self.moved >= self.still_s:
            raise EmulatorStalled(f"the emulator stands still ({self.still_s:.0f} s without its "
                                  f"clock moving, at {now:.3f} s)")
        return host - self.host_start >= self.seconds and now - self.start >= self.seconds


@dataclass
class BootBoard:
    """A board the scenarios run on."""

    #: Renode monitor commands that load @c $elf and open the USB sockets
    #: (DATA_PORT, CMD_PORT), run from the repository root.
    renode_script: str
    #: The bootloader's ELF.
    bootloader_elf: Path
    #: The test apps' raw bodies, by kind: @c "good" -> its .bin.
    test_app: Callable[[str], Path]
    #: The test key's seed file (key slot 0).
    key: Path
    #: The board ID packages carry.
    board_id: str
    #: Where app bodies are linked (the slot + 0x200).
    load_address: str = "0x08010200"
    #: Human/CLI board name.
    name: str = "stm32f411ce_blackpill"
    #: Expected INFO option_bytes string for E1, or None to skip F4-specific check.
    expected_option_bytes: Optional[str] = "0xaa0007"
    #: Reset-cause scratch address for E6 pin reset (None uses USB `reset` command).
    reset_cause_address: Optional[str] = "0x60000004"
    #: Value written to @c reset_cause_address for a pin reset.
    reset_cause_pin: str = "0x04000000"
    #: The width of the bootloader's writes to the app slot, if they are plain bus writes: E6
    #: then resets the twin from a watchpoint on one of them. None: use @c reset_flash if set,
    #: else fall back to the tool's first progress line from the writing stage (which can come
    #: too late).
    reset_watch: Optional[str] = None
    #: Renode flash peripheral (e.g. @c "sysbus.flash_ctl", @c "sysbus.spiflash") with a
    #: @c ResetOnProgram / @c ClearResetOnProgram hook for boards whose bootloader writes the
    #: slot through a flash controller rather than bus writes.
    reset_flash: Optional[str] = None
    #: How long the host tool waits for each response, in ms.
    response_timeout_ms: int = EMULATOR_RESPONSE_TIMEOUT_MS

    def timeouts(self) -> tuple[str, str]:
        """The host tool's response-timeout arguments for this board."""
        return ("--response-timeout-ms", str(self.response_timeout_ms))


@dataclass(frozen=True)
class BootBoardProfile:
    """Registered reference-board preset for `--board <name>` dispatch."""

    name: str
    renode_script: str
    board_id: str
    load_address: str
    default_firmware_rel: str
    expected_option_bytes: Optional[str] = "0xaa0007"
    reset_cause_address: Optional[str] = "0x60000004"
    reset_cause_pin: str = "0x04000000"
    reset_watch: Optional[str] = None
    reset_flash: Optional[str] = None
    #: What the Renode script loads as @c $elf, relative to the firmware
    #: directory (a merged flash image on ESP boards).
    bootloader_image_rel: str = "bootloader/embr_reference_bootloader.elf"
    #: How long the host tool waits for each response, in ms.
    response_timeout_ms: int = EMULATOR_RESPONSE_TIMEOUT_MS

    def to_board(self, repo: Path, firmware_dir: Optional[Path] = None) -> BootBoard:
        fw = firmware_dir if firmware_dir is not None else (repo / self.default_firmware_rel)
        parts = Path(self.default_firmware_rel).parts  # build/<preset>/...
        inner = repo.joinpath(*parts[:2], "ninja")
        if firmware_dir is None and (inner / "CMakeCache.txt").is_file():
            # The Visual Studio bridge (cmake/EmbrFirmwareVsBridge.cmake) copies out only the
            # ELFs it stages; the images beside them stay in its inner Ninja build.
            fw = inner.joinpath(*parts[2:])
        return BootBoard(
            renode_script=self.renode_script,
            bootloader_elf=fw / self.bootloader_image_rel,
            test_app=lambda kind, d=fw: d / f"test_app/embr_test_app_{kind}.bin",
            key=repo / "src/boot/tests/keys/test_signing_seed.hex",
            board_id=self.board_id,
            load_address=self.load_address,
            name=self.name,
            expected_option_bytes=self.expected_option_bytes,
            reset_cause_address=self.reset_cause_address,
            reset_cause_pin=self.reset_cause_pin,
            reset_watch=self.reset_watch,
            reset_flash=self.reset_flash,
            response_timeout_ms=self.response_timeout_ms,
        )


def _profile(name: str, renode: str, board_id: str, load_address: str, **twin: object) -> BootBoardProfile:
    """The profile of reference board @p name: its twin's script
    (renode/embr_<renode>_usb.resc) and facts, and its release preset's
    images (embr.reference_boards)."""
    board = find_board(name)
    assert board is not None, name
    return BootBoardProfile(
        name=name,
        renode_script=f"include @renode/embr_{renode}_usb.resc",
        board_id=board_id,
        load_address=load_address,
        default_firmware_rel=f"build/{board.release_preset}/reference/boot",
        **twin,  # type: ignore[arg-type]
    )


# The RP2350 twins (either ISA): one chip, so one INFO option-bytes word,
# one reset-cause register for E6's pin reset, and one flash-controller hook.
_RP2350_TWIN = dict(
    expected_option_bytes="0x3000000",
    reset_cause_address="0x4010002C",
    reset_cause_pin="0x00040000",
    reset_flash="sysbus.flash_ctl",
)
# The ESP32 twins boot a merged flash image, have no option bytes, and run the
# real mask ROM and two cores in serial: on a loaded host they fall well
# behind the Cortex-M twins.
_ESP_TWIN = dict(
    expected_option_bytes=None,
    reset_flash="sysbus.spiflash",
    bootloader_image_rel="bootloader/embr_reference_bootloader-full.bin",
    response_timeout_ms=20000,
)

BOARD_PROFILES: dict[str, BootBoardProfile] = {
    p.name: p
    for p in (
        _profile("stm32f411ce_blackpill", "stm32f411", "0x0F411E01", "0x08010200", reset_watch="DoubleWord"),
        _profile(
            "stm32g474ce_weact", "stm32g474", "0x04740E01", "0x0800C200",
            expected_option_bytes="0x3aa00ff", reset_watch="DoubleWord",
        ),
        _profile("rp2350_pico2_arm", "rp2350_arm", "0x23500E01", "0x10011200", **_RP2350_TWIN),
        _profile("rp2350_pico2_riscv", "rp2350_riscv", "0x23500E02", "0x10011200", **_RP2350_TWIN),
        _profile(
            "esp32p4_pico", "esp32p4", "0xE5329401", "0x90000",
            reset_cause_address="0x50111010", reset_cause_pin="0x4080", **_ESP_TWIN,
        ),
        _profile(
            "esp32s3_feather", "esp32s3", "0xE5325301", "0x90000",
            reset_cause_address="0x60008038", reset_cause_pin="0x41", **_ESP_TWIN,
        ),
    )
}


def registered_boards() -> list[str]:
    """Return the registered reference board names."""
    return list(BOARD_PROFILES.keys())


def resolve_board(repo: Path, name: str, firmware_dir: Optional[Path] = None) -> BootBoard:
    """Resolve a registered board profile by name into a `BootBoard`."""
    if name not in BOARD_PROFILES:
        raise ValueError(f"Unknown board '{name}'. Available: {', '.join(registered_boards())}")
    return BOARD_PROFILES[name].to_board(repo, firmware_dir=firmware_dir)


class Renode:
    """One Renode process running the bootloader machine."""

    def __init__(self, repo: Path, renode: str, board: BootBoard, data_port: int = DATA_PORT,
                 cmd_port: int = CMD_PORT) -> None:
        """Starts Renode with the USB sockets on @p data_port and @p cmd_port (ANY_PORT: any free
        one); `data_port` and `cmd_port` are the ones it listens on."""
        self.log: list[str] = []
        self.settings = Path(tempfile.mkdtemp(prefix="embr-renode-"))
        self.data_port, self.cmd_port = 0, 0
        script = (
            f"$elf=@{board.bootloader_elf}; $usbDataPort={data_port}; $usbCmdPort={cmd_port}; "
            f"{board.renode_script}"
        )
        self.proc = subprocess.Popen(
            [renode, *own_settings(self.settings), "--disable-xwt", "--console", "-e",
             compile_models_once(script, repo)],
            cwd=repo, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT, text=True,
        )
        threading.Thread(target=self._collect, daemon=True).start()
        # A backstop for an emulator that doesn't start: a host clock's wait.
        deadline = time.time() + 60
        while time.time() < deadline:
            ports = {name: int(port) for name, port in LISTENING.findall("".join(self.log))}
            if len(ports) == 2:
                self.data_port, self.cmd_port = ports["EmbrUsbData"], ports["EmbrUsbCommand"]
                return
            if self.proc.poll() is not None:
                break
            time.sleep(0.2)
        raise RuntimeError("Renode didn't open the USB sockets")

    def _collect(self) -> None:
        assert self.proc.stdout
        for line in self.proc.stdout:
            self.log.append(line)

    def monitor(self, command: str) -> None:
        assert self.proc.stdin
        self.proc.stdin.write(command + "\n")
        self.proc.stdin.flush()

    def usb(self, command: str) -> dict[str, int]:
        with socket.create_connection(("127.0.0.1", self.cmd_port), timeout=10) as s:
            s.sendall((command + "\n").encode())
            reply = b""
            while not reply.endswith(b"\n"):
                chunk = s.recv(256)
                if not chunk:
                    break
                reply += chunk
        return {k: int(v) for k, v in re.findall(r"(\w+)=(\d+)", reply.decode())}

    def emulated_s(self) -> float:
        """The machine's emulated time, in seconds (the USB model's "time"); raises when the
        model doesn't answer it."""
        reply = self.usb("time")
        if "time_us" not in reply:
            raise RuntimeError(f"the USB model doesn't tell the time: {reply}")
        return reply["time_us"] / 1e6

    def deadline(self, seconds: float) -> EmulatedDeadline:
        """@p seconds of the emulated time and of the computer's (EmulatedDeadline)."""
        return EmulatedDeadline(self.emulated_s, seconds)

    def open_port(self, timeout_s: float = 60) -> None:
        """Waits for the device to enumerate, then opens its port (DTR)."""
        deadline = self.deadline(timeout_s)
        while not deadline.passed():
            if self.usb("state").get("configured") == 1:
                self.usb("open")
                time.sleep(0.5)
                return
            time.sleep(0.5)
        raise RuntimeError("the device never enumerated")

    def touch(self, timeout_s: float = 10) -> None:
        """The 1200-baud touch, then until the app has left the bus: it is off the bus, or the
        device has been configured again since (the bootloader, which may come back before the
        first look). So the next open_port() doesn't find the app on its way out. @p timeout_s
        (EmulatedDeadline) only ends a touch that the device doesn't follow; wait_info() retries
        either way."""
        before = self.usb("state").get("configurations", 0)
        self.usb("touch")
        deadline = self.deadline(timeout_s)
        while not deadline.passed():
            state = self.usb("state")
            if state.get("configured") != 1 or state.get("configurations", 0) > before:
                return
            time.sleep(0.2)

    def count(self, text: str) -> int:
        return sum(text in line for line in self.log)

    def timing(self, timeout_s: float = 5) -> str:
        """Renode's time-source report (virtual against host time), so a
        log shows how fast the host ran the emulator; empty if Renode
        doesn't answer within @p timeout_s (the computer's time: Renode's monitor answers it,
        not the machine)."""
        start = len(self.log)
        self.monitor("emulation GetTimeSourceInfo")
        deadline = time.time() + timeout_s
        while time.time() < deadline:
            lines = self.log[start:]
            if any("Elapsed Host Time" in line for line in lines):
                time.sleep(0.2)
                return "".join(line for line in self.log[start:] if "Time" in line or "load" in line)
            time.sleep(0.1)
        return ""

    def close(self) -> None:
        try:
            self.monitor("quit")
            self.proc.wait(10)
        except Exception:
            self.proc.kill()
        shutil.rmtree(self.settings, ignore_errors=True)


class Bench:
    def __init__(self, fwtool: Path, board: BootBoard, work: Path, data_port: int = DATA_PORT,
                 renode: Optional["Renode"] = None) -> None:
        """@p renode: the machine whose emulated time the limits count, and the tool's waits too
        (--emulator-clock); None: the computer's time only."""
        self.fwtool = fwtool
        self.data_port = data_port
        self.renode = renode
        self.board = board
        self.work = work
        self.key = board.key
        self.failures: list[str] = []

    def deadline(self, seconds: float) -> EmulatedDeadline:
        """@p seconds of the emulated time (with a machine) and of the computer's."""
        return EmulatedDeadline(self.renode.emulated_s if self.renode else None, seconds)

    def tool_options(self) -> tuple[str, ...]:
        """The host tool's options for its waits. With a machine: its emulated clock, and the
        tool's own response limit (500 ms, what a real board gets), as the device's time is what
        counts then. Without: the board's longer limit in the computer's time
        (BootBoard.response_timeout_ms), for a computer that runs the twin slowly."""
        if self.renode is None:
            return self.board.timeouts()
        # EMBR_BOOT_E2E_ANSWER_TIMES: a file for each command's longest answer, in the twin's time.
        times = os.environ.get("EMBR_BOOT_E2E_ANSWER_TIMES")
        return ("--emulator-clock", f"tcp:127.0.0.1:{self.renode.cmd_port}",
                *(("--answer-times", times) if times else ()))

    def wait(self, proc: subprocess.Popen, timeout: float) -> tuple[str, str]:
        """@p proc's output once it ends; kills it and raises subprocess.TimeoutExpired after
        @p timeout (self.deadline), or EmulatorStalled."""
        try:
            deadline = self.deadline(timeout)
            while True:
                try:
                    return proc.communicate(timeout=0.5)
                except subprocess.TimeoutExpired:
                    pass
                if deadline.passed():
                    raise subprocess.TimeoutExpired(proc.args, timeout)
        except BaseException:
            # The limit, a clock that can't be read or stands still, or an interrupt: the
            # tool doesn't outlive the wait.
            with contextlib.suppress(OSError):
                proc.kill()
            proc.communicate()
            raise

    def run(self, *args: str, timeout: float = 300) -> dict[str, str]:
        proc = subprocess.Popen([str(self.fwtool), *args], stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE, text=True)
        stdout, stderr = self.wait(proc, timeout)
        text = stdout + stderr
        fields: dict[str, str] = {}
        for k, v in re.findall(r'(\w+)=("[^"]*"|\S+)', text):
            fields[k] = v.strip('"')
        fields["_text"] = text
        return fields

    def pack(self, kind: str, version: str, key: Path | None = None,
             body: Path | None = None) -> Path:
        """Packs test app @p kind (or the raw @p body) as @p version."""
        out = self.work / f"{kind}-{version}.embr"
        result = self.run(
            "pack", "--in", str(body or self.board.test_app(kind)),
            "--out", str(out), "--version", version, "--key", str(key or self.key),
            "--key-id", "0", "--board-id", self.board.board_id,
            "--load-address", self.board.load_address,
        )
        if "package" not in result:
            raise RuntimeError(f"pack failed: {result['_text']}")
        return out

    def port(self) -> str:
        return f"tcp:127.0.0.1:{self.data_port}"

    def info(self) -> dict[str, str]:
        return self.run("info", "--port", self.port(), *self.tool_options(), timeout=60)

    def update(self, package: Path) -> dict[str, str]:
        return self.run("update", str(package), "--port", self.port(), *self.tool_options())

    def ask_app(self, want: str = "kind=", timeout_s: float = 60) -> str:
        """The GOOD app's status line once it starts with @p want (it
        confirms itself 500 ms after starting, which a loaded CI runner's
        emulator can take many seconds to reach), else the last one seen."""
        deadline = self.deadline(timeout_s)
        last = ""
        while not deadline.passed():
            try:
                with socket.create_connection(("127.0.0.1", self.data_port), timeout=2) as s:
                    s.settimeout(2)
                    s.sendall(b"?")
                    line = b""
                    while not line.endswith(b"\n"):
                        chunk = s.recv(128)
                        if not chunk:
                            break
                        line += chunk
                    last = line.decode().strip() or last
                    if last.startswith(want):
                        return last
            except OSError:
                pass
            time.sleep(0.5)
        return last

    def check(self, name: str, ok: bool, detail: str) -> None:
        print(f"  [{'PASS' if ok else 'FAIL'}] {name}" + ("" if ok else f": {detail}"))
        if not ok:
            self.failures.append(name)


def wait_info(bench: Bench, renode: Renode, reason: str, timeout_s: float) -> dict[str, str]:
    """Reopens the port after resets until INFO reports @p reason."""
    deadline = bench.deadline(timeout_s)
    info: dict[str, str] = {}
    while not deadline.passed():
        try:
            renode.open_port(timeout_s=10)
        except RuntimeError:
            continue
        try:
            info = bench.info()
        except subprocess.TimeoutExpired:
            # The board reset under the query (a hang app's watchdog, on a
            # slow host): the port reopens on the next pass.
            continue
        if info.get("reason") == reason:
            return info
        time.sleep(1)
    return info


def scenarios(bench: Bench, renode: Renode) -> None:
    good100 = bench.pack("good", "1.0.0")
    good110 = bench.pack("good", "1.1.0")
    good120 = bench.pack("good", "1.2.0")
    hang = bench.pack("hang", "2.0.0")
    late = bench.pack("late", "3.0.0")
    stranger = bench.work / "stranger.hex"
    bench.run("keygen", "--out", str(stranger))
    forged = bench.pack("good", "9.9.9", key=stranger)

    print("E1 a fresh board")
    renode.open_port()
    info = bench.info()
    bench.check("E1 update mode, no app", info.get("reason") == "no-app", info["_text"])
    if bench.board.expected_option_bytes is not None:
        bench.check("E1 option bytes: WRP 0-2, BOR 3, RDP 0",
                    info.get("option_bytes") == bench.board.expected_option_bytes, info["_text"])

    print("E2 first install")
    result = bench.update(good100)
    bench.check("E2 update", result.get("result") == "ok", result["_text"])
    renode.open_port()
    line = bench.ask_app("kind=GOOD version=01000000 confirmed=1")
    bench.check("E2 app runs, confirmed",
                line == "kind=GOOD version=01000000 confirmed=1 crashes=0", line)

    print("E3 the 1200-baud touch")
    renode.touch()
    info = wait_info(bench, renode, "requested", 90)
    bench.check("E3 update mode, requested", info.get("reason") == "requested", info["_text"])
    bench.check("E3 app still there", info.get("app_version") == "1.0.0", info["_text"])

    print("E4 upgrade")
    result = bench.update(good110)
    bench.check("E4 update", result.get("result") == "ok", result["_text"])
    renode.open_port()
    line = bench.ask_app("kind=GOOD version=01010000 confirmed=1")
    bench.check("E4 new app runs", line.startswith("kind=GOOD version=01010000 confirmed=1"), line)

    print("E5 a package from an unknown key")
    renode.touch()
    wait_info(bench, renode, "requested", 90)
    result = bench.update(forged)
    bench.check("E5 refused", result.get("result") == "error" and
                "signature" in result.get("error", ""), result["_text"])
    info = bench.info()
    bench.check("E5 old app intact", info.get("app_version") == "1.1.0" and
                info.get("app_status") not in (None, "0"), info["_text"])

    _e6(bench, renode, good120)

    print("E7 an app that hangs")
    renode.touch()
    wait_info(bench, renode, "requested", 90)
    result = bench.update(hang)
    bench.check("E7 update", result.get("result") == "ok", result["_text"])
    info = wait_info(bench, renode, "failed-trials", 240)
    bench.check("E7 update mode after three trials", info.get("reason") == "failed-trials"
                and info.get("trials_used") == "3", info["_text"])

    print("E8 an app that confirms, then crashes")
    result = bench.update(late)
    bench.check("E8 update", result.get("result") == "ok", result["_text"])
    info = wait_info(bench, renode, "crash-loop", 120)
    bench.check("E8 crash loop", info.get("reason") == "crash-loop"
                and info.get("crash_count") == "5", info["_text"])
    bench.check("E8 fault recorded", info.get("last_fault", "0x0") != "0x0", info["_text"])

    print("E9 recovery")
    result = bench.update(good120)
    bench.check("E9 update", result.get("result") == "ok", result["_text"])
    renode.open_port()
    line = bench.ask_app("kind=GOOD version=01020000 confirmed=1 crashes=0")
    bench.check("E9 app runs, crash count cleared",
                line == "kind=GOOD version=01020000 confirmed=1 crashes=0", line)


def _e6(bench: Bench, renode: Renode, package: Path) -> None:
    """E6: a reset in the middle of the upload, then resume without erasing."""
    print("E6 a reset in the middle of the upload")
    erases = renode.count("Erased sector")
    hook_hits = renode.count("reset on program at 0x")
    watch = None
    if (bench.board.reset_watch or bench.board.reset_flash) and bench.board.reset_cause_address:
        # The twin resets itself at a write 2 KB into the body. A reset sent on seeing a progress
        # line can come after the last write: the rest of a small body takes a few milliseconds.
        watch = int(bench.board.load_address, 16) + 0x800
        renode.monitor(f"sysbus WriteDoubleWord {bench.board.reset_cause_address} {bench.board.reset_cause_pin}")
        if bench.board.reset_watch:
            renode.monitor(f'sysbus AddWatchpointHook {watch:#x} {bench.board.reset_watch} Write '
                           '"self.Machine.RequestReset()"')
        else:
            renode.monitor(f"{bench.board.reset_flash} ResetOnProgram {watch:#x}")
    upload = subprocess.Popen(
        [str(bench.fwtool), "update", str(package), "--port", bench.port(), *bench.tool_options()],
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
    )
    if watch is None:
        assert upload.stdout
        for out_line in upload.stdout:
            if "stage=writing" in out_line and "percent=5" not in out_line:
                if bench.board.reset_cause_address:
                    renode.monitor(
                        f"sysbus WriteDoubleWord {bench.board.reset_cause_address} {bench.board.reset_cause_pin}"
                    )
                    renode.monitor("machine Reset")
                else:
                    renode.usb("reset")
                break
    bench.wait(upload, 60)
    if watch is not None:
        if bench.board.reset_watch:
            renode.monitor(f"sysbus RemoveWatchpoint {watch:#x} {bench.board.reset_watch}")
        else:
            renode.monitor(f"{bench.board.reset_flash} ClearResetOnProgram")
    info = wait_info(bench, renode, "unfinished", 90)
    if bench.board.reset_flash and bench.board.reset_cause_address:
        got = renode.count("reset on program at 0x") - hook_hits
        bench.check("E6 flash hook fired", got == 1, f"expected 1 hook reset, got {got}")
    bench.check("E6 update mode, unfinished", info.get("reason") == "unfinished", info["_text"])
    erases_before = renode.count("Erased sector")
    result = bench.update(package)
    bench.check("E6 resumed", result.get("result") == "ok" and result.get("resumed") == "yes",
                result["_text"])
    bench.check("E6 no erase on resume", renode.count("Erased sector") == erases_before,
                f"{erases_before} -> {renode.count('Erased sector')} (first upload: {erases})")
    renode.open_port()
    line = bench.ask_app("kind=GOOD version=01020000 confirmed=1")
    bench.check("E6 app runs", line.startswith("kind=GOOD version=01020000 confirmed=1"), line)


def _naps(bench: Bench, renode: Renode) -> None:
    """Embr's own test app NAPS; a product that reuses the scenarios has no such app."""
    print("E28 an app that turns the chip off, again and again")
    renode.touch()
    wait_info(bench, renode, "requested", 90)
    woke = renode.count(": on at ")
    result = bench.update(bench.pack("naps", "4.0.0"))
    bench.check("E28 update", result.get("result") == "ok", result["_text"])
    info = wait_info(bench, renode, "requested", 400)
    naps = renode.count(": on at ") - woke
    bench.check("E28 it asked for update mode", info.get("reason") == "requested", info["_text"])
    bench.check("E28 more naps than an app has trials, in one trial",
                naps >= 6 and info.get("trials_used") == "1", f"{naps} naps, {info['_text']}")


def _verify_stm32g4_strict_ecc(bench: Bench, renode: Renode) -> None:
    """Verify G4 dual-bank strict 64-bit ECC protection in Renode."""
    print("G4 strict 64-bit ECC verification")
    bench.check(
        "G4 no ECC errors during E1-E9",
        renode.count("ECC ") == 0,
        f"unexpected ECC violations: {renode.count('ECC ')}",
    )

    renode.monitor("pause")
    renode.monitor(
        'python "'
        "from Antmicro.Renode.Peripherals.CPU import RegisterValue; "
        "bus = self.Machine.SystemBus; "
        "cpu = self.Machine['sysbus.cpu']; "
        "orig0 = bus.ReadDoubleWord(0x0800C000); "
        "orig1 = bus.ReadDoubleWord(0x0800C004); "
        "bus.WriteDoubleWord(0x40022008, 0x45670123); "
        "bus.WriteDoubleWord(0x40022008, 0xCDEF89AB); "
        "bus.WriteDoubleWord(0x40022010, 0x0000C3FB); "
        "bus.WriteDoubleWord(0x40022014, 0x00000001); "
        "bus.WriteDoubleWord(0x2001E000, 0x60426001); "
        "bus.WriteDoubleWord(0x2001E004, 0xE7FEE7FE); "
        "cpu.PC = RegisterValue.Create(0x2001E001, 32); "
        "cpu.R[0] = RegisterValue.Create(0x0800C000, 32); "
        "cpu.R[1] = RegisterValue.Create(0xDEAD1234, 32); "
        "cpu.R[2] = RegisterValue.Create(0xBEEF5678, 32); "
        'print(\'G4_ECC_ARMED orig=\' + hex(orig0))"'
    )
    renode.monitor('emulation RunFor "0.001"')
    renode.monitor(
        'python "'
        "bus = self.Machine.SystemBus; "
        "sr = bus.ReadDoubleWord(0x40022010); "
        "cur0 = bus.ReadDoubleWord(0x0800C000); "
        "cur1 = bus.ReadDoubleWord(0x0800C004); "
        'print(\'G4_ECC_PROBE sr=\' + hex(sr) + \' cur0=\' + hex(cur0) + \' cur1=\' + hex(cur1))"'
    )

    # The computer's time: Renode's monitor prints these, not the machine.
    deadline = time.time() + 10.0
    armed_line = ""
    probe_line = ""
    while time.time() < deadline:
        for line in renode.log:
            # With a value: the console echoes the commands, markers and all,
            # before it prints what they return.
            if "G4_ECC_ARMED orig=0x" in line:
                armed_line = line
            if "G4_ECC_PROBE sr=0x" in line:
                probe_line = line
        if armed_line and probe_line:
            break
        time.sleep(0.1)

    m_orig = re.search(r"orig=(0x[0-9a-fA-F]+)", armed_line)
    m_sr = re.search(r"sr=(0x[0-9a-fA-F]+)", probe_line)
    m_cur = re.search(r"cur0=(0x[0-9a-fA-F]+)", probe_line)
    sr_val = int(m_sr.group(1), 16) if m_sr else 0
    preserved = bool(m_orig and m_cur and int(m_orig.group(1), 16) == int(m_cur.group(1), 16))
    # PROGERR (1 << 3 = 0x08) | PGSERR (1 << 7 = 0x80) = 0x88
    bench.check(
        "G4 illegal overwrite raises PROGERR/PGSERR and preserves flash",
        (sr_val & 0x88) == 0x88 and preserved and renode.count("ECC PROGERR/PGSERR") >= 1,
        f"armed={armed_line!r} probe={probe_line!r}",
    )


def run(repo: Path, board: BootBoard, fwtool: Path,
        extra: Optional[Callable[[Bench, Renode], None]] = None,
        ports: tuple[int, int] = (DATA_PORT, CMD_PORT)) -> int:
    """Runs E1-E9 on @p board, then @p extra if given; 0 when all pass. @p ports: the USB sockets
    (suite_ports(): any free ones)."""
    for path in (board.bootloader_elf, fwtool):
        if not path.exists():
            print(f"missing: {path}", file=sys.stderr)
            return 2

    renode = Renode(repo, find_renode(repo), board, *ports)
    with tempfile.TemporaryDirectory() as tmp:
        bench = Bench(fwtool, board, Path(tmp), renode.data_port, renode)
        try:
            scenarios(bench, renode)
            if extra is not None:
                extra(bench, renode)
            else:
                _naps(bench, renode)
                if board.name == "stm32g474ce_weact":
                    _verify_stm32g4_strict_ecc(bench, renode)
        except Exception as exc:  # noqa: BLE001 - report, then show the log
            bench.failures.append(f"exception: {exc}")
            print(f"  [FAIL] {exc}")
        finally:
            print("\nEmulator timing:\n" + (renode.timing() or "  (no answer)"))
            renode.close()

    if bench.failures:
        print("\n--- Renode log tail ---", file=sys.stderr)
        print("".join(renode.log[-60:]), file=sys.stderr)
        print(f"\nFAILED: {', '.join(bench.failures)}")
        return 1
    print("\nAll bootloader e2e scenarios passed.")
    return 0


def main(argv: Optional[list[str]] = None) -> int:
    repo = Path(__file__).resolve().parents[3]
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[1])
    parser.add_argument(
        "--board",
        default=DEFAULT_BOARD,
        choices=[*registered_boards(), "all"],
        help=f"Target board to run E1-E9 against, or 'all' (default: {DEFAULT_BOARD})",
    )
    parser.add_argument(
        "--firmware-dir",
        default=None,
        help="Override firmware build directory (single-board runs only)",
    )
    parser.add_argument(
        "--fwtool",
        default=str(default_fwtool(repo)),
    )
    args = parser.parse_args(argv)

    fwtool = Path(args.fwtool)
    if args.board == "all":
        if args.firmware_dir is not None:
            print("--firmware-dir cannot be combined with --board all", file=sys.stderr)
            return 2
        for board_name in registered_boards():
            print(f"\n=== Boot E2E: {board_name} ===")
            rc = run(repo, resolve_board(repo, board_name), fwtool, ports=suite_ports())
            if rc != 0:
                return rc
        return 0

    fw_override = Path(args.firmware_dir) if args.firmware_dir is not None else None
    board = resolve_board(repo, args.board, firmware_dir=fw_override)
    return run(repo, board, fwtool, ports=suite_ports())


if __name__ == "__main__":
    sys.exit(main())
