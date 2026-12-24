"""Unit tests for `embr.e2e`'s wait budgets and panel client."""

from __future__ import annotations

import socket
import struct
import sys
import unittest
from pathlib import Path
from unittest import mock

PYTHON_ROOT = Path(__file__).resolve().parents[1]
if str(PYTHON_ROOT) not in sys.path:
    sys.path.insert(0, str(PYTHON_ROOT))

from embr import e2e  # noqa: E402


class FakeHost:
    """The host's clock, advanced by hand, and a machine whose emulated time
    runs at @p speed of it (0: stopped)."""

    def __init__(self, speed: float) -> None:
        self.t = 0.0
        self.speed = speed

    def monotonic(self) -> float:
        return self.t

    def sleep(self, s: float) -> None:
        self.t += s

    def now(self) -> float:
        return self.t * self.speed


class BudgetTest(unittest.TestCase):
    """A wait with a clock: emulated time, however slow the host; a stopped machine fails."""

    def wait(self, speed: float, timeout_s: float) -> float:
        host = FakeHost(speed)
        with mock.patch.object(e2e.time, "monotonic", host.monotonic), mock.patch.object(e2e.time, "sleep", host.sleep):
            self.assertFalse(e2e.wait_until(lambda: False, timeout_s, poll_s=0.5, clock=host))  # type: ignore[arg-type]
        return host.t

    def test_slow_host_gets_the_whole_emulated_budget(self) -> None:
        # 15 s of emulated time at 0.03x real time takes 500 s of the host's.
        self.assertGreaterEqual(self.wait(0.03, 15.0), 15.0 / 0.03)

    def test_stopped_machine_gives_up_after_the_stall_time(self) -> None:
        spent = self.wait(0.0, 15.0)
        self.assertGreaterEqual(spent, e2e.STALL_S)
        self.assertLess(spent, e2e.STALL_S + 5.0)

    def test_without_clock_the_budget_is_the_hosts(self) -> None:
        host = FakeHost(1.0)
        with mock.patch.object(e2e.time, "monotonic", host.monotonic), mock.patch.object(e2e.time, "sleep", host.sleep):
            self.assertFalse(e2e.wait_until(lambda: False, 3.0, poll_s=0.5))
        self.assertLess(host.t, 4.0)


class PanelClientTest(unittest.TestCase):
    """The panel client against a stand-in for EmbrPanelBridge.cs."""

    W, H = 4, 2

    def setUp(self) -> None:
        listener = socket.create_server(("127.0.0.1", 0))
        self.addCleanup(listener.close)
        # A connect timeout far below the gap between the frames, so the test
        # needn't wait out the real one.
        connect = socket.create_connection
        with mock.patch.object(
            e2e.socket, "create_connection", lambda addr, timeout: connect(addr, timeout=min(timeout, 0.1))
        ):
            self.panel = e2e.PanelClient("127.0.0.1", listener.getsockname()[1], self.W, self.H)
        self.addCleanup(self.panel.close)
        self.bridge, _ = listener.accept()
        self.addCleanup(self.bridge.close)

    def send_frame(self, led: bool, fill: int, width: int = W) -> None:
        self.bridge.sendall(struct.pack("<2sBBHH", b"VF", led, 100, width, self.H) + bytes([fill]) * (width * self.H * 2))

    def test_a_gap_between_frames_does_not_stop_the_client(self) -> None:
        self.send_frame(False, 0)
        self.assertTrue(self.panel.wait_for(lambda n, led, bl, fb: n == 1, 2.0))
        e2e.time.sleep(0.4)  # longer than the connect timeout
        self.assertIsNone(self.panel.rx_ended)
        self.send_frame(True, 7)
        self.assertTrue(self.panel.wait_for(lambda n, led, bl, fb: led and fb[0] == 7, 2.0))

    def test_describe_says_why_frames_stopped(self) -> None:
        self.bridge.close()
        self.assertTrue(e2e.wait_until(lambda: self.panel.rx_ended is not None, 2.0))
        self.assertIn("no longer receiving: ConnectionError", self.panel.describe())

    def test_another_panel_size_is_reported(self) -> None:
        self.send_frame(False, 0, width=self.W * 2)
        self.assertTrue(e2e.wait_until(lambda: self.panel.size_mismatch == (self.W * 2, self.H), 2.0))


if __name__ == "__main__":
    unittest.main()
