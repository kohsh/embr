#!/usr/bin/env python3
"""S-01 of docs/design/embr_boot_design.md: many updates in a row on the emulated Black Pill,
alternating between two versions, with the power cut at a random moment in some of them. The host
then does what a person would: it updates again. Every update has to end with the new app running
and confirmed.

A cut loses the RAM, and leaves a sector that was being erased half erased. Words that are cut
while they are written are the host simulator's part (X-* in src/boot/tests/PowerCutTest.cpp).

  python3 python/embr/renode/boot_soak.py [--updates N] [--cuts PERCENT] [--seed N]
"""

from __future__ import annotations

import argparse
import random
import re
import subprocess
import sys
import tempfile
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from embr.e2e import find_renode  # noqa: E402
from embr.renode.boot_e2e import Bench, Renode, resolve_board, suite_ports  # noqa: E402

ROOT = Path(__file__).resolve().parents[3]
BOARD = "stm32f411ce_blackpill"
RAM, RAM_BYTES = 0x20000000, 128 * 1024
#: Where the twin takes the next reset's cause from, and "power came on" (renode/embr_stm32f411.resc).
NEXT_CAUSE, POWER = 0x60000004, 0x0A000000
#: Status reads that an erase takes: so many that a fair share of the cuts comes during one.
ERASE_POLLS = 120000
#: What no update may cause, however it is interrupted.
VIOLATIONS = re.compile(r"flash_ctl: (Write 0x\w+ to locked|Wrong flash key|FLASH_CR written|Mass erase|Erase of write)")


class Soak:
    def __init__(self, bench: Bench, renode: Renode, seed: int) -> None:
        self.bench = bench
        self.renode = renode
        self.random = random.Random(seed)
        self.noise = bench.work / "noise.bin"
        #: How long an update without a cut has taken, in seconds.
        self.usual = 1.5

    def sees_violations(self) -> bool:
        """Whether one shows in the log at all: writes to the locked option bytes."""
        before = len(self.renode.log)
        self.renode.monitor("sysbus.flash_ctl WriteDoubleWord 0x14 0")
        for _ in range(50):
            if VIOLATIONS.search("".join(self.renode.log[before:])):
                del self.renode.log[before:]
                return True
            time.sleep(0.1)
        return False

    def cut(self) -> None:
        """The power goes, and comes back."""
        self.noise.write_bytes(self.random.randbytes(RAM_BYTES))
        for command in ("pause", f"sysbus.flash_ctl LosePower {self.random.randrange(1 << 30)}",
                        f"sysbus LoadBinary @{self.noise} {RAM:#x}",
                        f"sysbus WriteDoubleWord {NEXT_CAUSE:#x} {POWER:#x}", "machine Reset", "start"):
            self.renode.monitor(command)
        time.sleep(0.5)

    def enter(self) -> dict[str, str]:
        """Update mode, from wherever the board is: the app takes the touch, the bootloader ignores it."""
        for _ in range(6):
            try:
                self.renode.open_port(timeout_s=20)
                self.renode.touch(timeout_s=0.5)
                self.renode.open_port(timeout_s=20)
                info = self.bench.info()
            except (RuntimeError, OSError, subprocess.TimeoutExpired):
                continue
            if "reason" in info:
                return info
        raise RuntimeError("the bootloader never answered")

    def update(self, package: Path, version: str, bCut: bool) -> str:
        """What went wrong, or nothing."""
        self.enter()
        if bCut:
            tool = subprocess.Popen(
                [str(self.bench.fwtool), "update", str(package), "--port", self.bench.port(),
                 *self.bench.tool_options()], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            time.sleep(self.random.uniform(0.0, self.usual))
            self.cut()
            try:
                tool.wait(1)
            except subprocess.TimeoutExpired:
                tool.kill()
                tool.wait()
            self.enter()
        started = time.time()
        result = self.bench.update(package)
        if result.get("result") != "ok":
            return result.get("_text", "").strip()[-300:]
        if not bCut:
            self.usual = 0.8 * self.usual + 0.2 * (time.time() - started)
        self.renode.open_port()
        want = f"kind=GOOD version={version} confirmed=1"
        line = self.bench.ask_app(want)
        return "" if line.startswith(want) else f"wanted {want}, got {line or 'nothing'}"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--updates", type=int, default=1000)
    parser.add_argument("--cuts", type=int, default=30, help="percent of the updates")
    parser.add_argument("--seed", type=int, default=1)
    parser.add_argument("--fwtool", type=Path, default=ROOT / "build/host-debug/src/boot/tool/embr_boot_tool")
    parser.add_argument("--firmware-dir", type=Path, help="holds bootloader/ and test_app/")
    args = parser.parse_args()

    board = resolve_board(ROOT, BOARD, args.firmware_dir)
    renode = Renode(ROOT, find_renode(ROOT), board, *suite_ports())
    failure, done, cuts = "", 0, 0
    with tempfile.TemporaryDirectory(prefix="embr-soak-") as folder:
        bench = Bench(args.fwtool, board, Path(folder), renode.data_port, renode)
        soak = Soak(bench, renode, args.seed)
        started = time.time()
        try:
            renode.monitor(f"sysbus.flash_ctl ErasePolls {ERASE_POLLS}")
            packages = [(bench.pack("good", "1.0.0"), "01000000"), (bench.pack("good", "1.1.0"), "01010000")]
            if not soak.sees_violations():
                raise RuntimeError("the flash's twin doesn't report a violation: is its log level too high?")
            for number in range(args.updates):
                # The first one tells how long an update takes here.
                bCut = number > 0 and soak.random.randrange(100) < args.cuts
                failure = soak.update(*packages[number % 2], bCut)
                if failure:
                    break
                done, cuts = done + 1, cuts + bCut
                if done % 25 == 0:
                    print(f"  {done} updates, {cuts} with a cut, {(time.time() - started) / done:.1f} s each", flush=True)
        except RuntimeError as problem:
            failure = str(problem)
        finally:
            renode.close()

    log = "".join(renode.log)
    violations = VIOLATIONS.findall(log)
    torn = log.count("Lost power while it erased")
    print(f"{done} of {args.updates} updates ended with the new app, {cuts} of them after a cut "
          f"({torn} during an erase); {len(violations)} violations of the flash's rules. Seed {args.seed}.")
    if cuts >= 50 and torn == 0:
        failure = failure or "no cut came during an erase: are they too short (ERASE_POLLS)?"
    if failure:
        print(f"update {done + 1}: {failure}\n" + "".join(renode.log[-30:]))
    return 1 if failure or violations or done < args.updates else 0


if __name__ == "__main__":
    sys.exit(main())
