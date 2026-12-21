"""Unit tests for `embr.e2e`'s wait budgets."""

from __future__ import annotations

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


if __name__ == "__main__":
    unittest.main()
