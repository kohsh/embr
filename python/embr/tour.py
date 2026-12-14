"""Narrated tours of firmware in the emulator: a script of knob presses,
captions and snapshots at set times, played by the panel window
(embr::sim_panel's --press, --caption and --snapshot options).

A product's tour subclasses Tour for its own actions, writes the scenario,
and hands it to run():

    t = MyTour(Path("build/tour"))
    t.say("An empty board.")
    t.press("info", 6000)
    t.snap("no_app")
    run(t, [sys.executable, "sim/run_emulator.py", ...], cwd=repo)
"""

from __future__ import annotations

import os
import subprocess
from dataclasses import dataclass, field
from pathlib import Path


@dataclass
class Tour:
    """Builds the panel's script: presses, captions and snapshots at times (ms)."""

    snapshot_dir: Path
    t: int = 4000
    args: list[str] = field(default_factory=list)
    steps: list[tuple[int, str]] = field(default_factory=list)
    shot: int = 0

    def at(self, flag: str, value: str, t: int | None = None) -> None:
        """Passes `flag value@time` to the panel (now, unless @p t)."""
        self.args += [f"--panel-arg={flag}", f"--panel-arg={value}@{self.t if t is None else t}"]

    def press(self, action: str, wait: int = 0) -> None:
        """Presses one of the panel's controls, then waits @p wait ms."""
        self.at("--press", action)
        self.t += 20 + wait

    def wait(self, ms: int) -> None:
        self.t += ms

    def say(self, text: str, read_ms: int = 1500) -> None:
        """A caption, shown from now on; also listed by listing()."""
        self.at("--caption", text)
        self.steps.append((self.t, text))
        self.t += read_ms  # time to read it before anything moves

    def snap(self, name: str) -> None:
        """Saves the window as <snapshot_dir>/<nn>_<name>.bmp."""
        self.shot += 1
        self.at("--snapshot", str(self.snapshot_dir / f"{self.shot:02d}_{name}.bmp"))

    def cycle(self, action: str, current: int, target: int, count: int) -> int:
        """Presses @p action until a chooser of @p count items moves from
        @p current to @p target; returns @p target."""
        for _ in range((target - current) % count):
            self.press(action)
        return target

    def listing(self) -> list[str]:
        """The captions with their times, and the end."""
        lines = [f"{at // 60000}:{at // 1000 % 60:02d}  {text}" for at, text in self.steps]
        lines.append(f"{self.t // 60000}:{self.t // 1000 % 60:02d}  (end)")
        return lines


def run(tour: Tour, emulator: list[str], cwd: Path, headless: bool = False) -> int:
    """Clears old snapshots and runs @p emulator (a launcher taking
    --panel-arg) with the tour's script. Headless: SDL's dummy driver, and
    the panel quits at the end."""
    tour.snapshot_dir.mkdir(parents=True, exist_ok=True)
    for old in tour.snapshot_dir.glob("*.bmp"):
        old.unlink()
    env = dict(os.environ)
    command = [*emulator, *tour.args]
    if headless:
        env["SDL_VIDEODRIVER"] = "dummy"
        command += ["--panel-arg=--quit-after", f"--panel-arg={tour.t + 2000}"]
    print(f"[tour] {len(tour.steps)} steps, about {tour.t // 60000} min {tour.t // 1000 % 60} s; "
          f"snapshots in {tour.snapshot_dir}")
    return subprocess.run(command, cwd=cwd, env=env).returncode
