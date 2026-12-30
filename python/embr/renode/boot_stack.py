#!/usr/bin/env python3
"""How much of its stack the reference bootloader uses, in Renode: the design wants half of the
reserved bytes to be left at the worst (docs/design/embr_boot_design.md, 6.3 item 7).

It fills the end of the RAM with a pattern, resets the chip and lets the bootloader do the most it
ever does: check a signature, take a whole upload and check it again. The image has no stack of its
own: an app would use the same memory.

  python3 python/embr/renode/boot_stack.py [--board NAME]
"""

from __future__ import annotations

import argparse
import re
import sys
import tempfile
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from embr.e2e import find_renode  # noqa: E402
from embr.reference_boards import DEFAULT_BOARD  # noqa: E402
from embr.renode.boot_e2e import (  # noqa: E402
    Bench,
    BootBoard,
    Renode,
    default_fwtool,
    resolve_board,
    suite_ports,
    wait_info,
)

ROOT = Path(__file__).resolve().parents[3]
PAINT = 0xA5
#: Looked at below the stack's top; far more than is reserved, so that an overflow shows.
WINDOW = 24 * 1024
#: The stack's top and the bytes reserved for it: the linker scripts in reference/boot/bootloader.
STACKS = {
    "stm32f411ce_blackpill": (0x2001FFC0, 0x1800),
    "stm32g474ce_weact": (0x2001FFC0, 0x1800),
    "rp2350_pico2_arm": (0x20081FC0, 0x1C00),
    "rp2350_pico2_riscv": (0x20081FC0, 0x1C00),
}
#: What is uploaded, a word that is repeated, and why the bootloader is back after it. An Arm image
#: needs vectors, which these aren't. A RISC-V one has none that could be checked: it runs, an
#: endless loop without a stack, until its trials are used up.
BODIES = {"rp2350_pico2_riscv": (b"\x6f\x00\x00\x00", "failed-trials")}
#: Renode's monitor runs this: it prints how deep the stack has been.
MONITOR = '''
def mc_embr_stack_depth(top, window):
    bus = self.Machine["sysbus"]
    start = int(top) - int(window)
    data = bus.ReadBytes(start, int(window))
    clean = 0
    while clean < int(window) and data[clean] == {paint}:
        clean += 1
    print "embr stack depth %d" % (int(window) - clean)
'''


def ask(renode: Renode, commands: list[str], answer: str) -> str:
    """Has the monitor run @p commands, and waits for the @p answer to the last (a pattern)."""
    before = len(renode.log)
    for command in commands:
        renode.monitor(command)
    for _ in range(300):
        found = re.findall(answer, "".join(renode.log[before:]))
        if found:
            return found[-1]
        time.sleep(0.1)
    raise RuntimeError(f"Renode didn't answer {commands[-1]}")


def measure(repo: Path, board: BootBoard, fwtool: Path) -> int:
    """0 if half of @p board's stack is left. For a product's bootloader, too: @p repo is where
    its Renode script is run from."""
    name = board.name
    top, reserved = STACKS[name]
    with tempfile.TemporaryDirectory(prefix="embr-stack-") as folder:
        work = Path(folder)
        paint, script = work / "paint.bin", work / "stack.py"
        paint.write_bytes(bytes([PAINT]) * WINDOW)
        script.write_text(MONITOR.format(paint=PAINT), encoding="utf-8")
        renode = Renode(repo, find_renode(repo), board, *suite_ports())
        bench = Bench(fwtool, board, work, renode.data_port, renode)
        try:
            renode.open_port()
            ask(renode, [f"include @{script}", "pause", f"sysbus LoadBinary @{paint} {top - WINDOW}",
                         "machine Reset", 'python "print 400 + 21"'], r"\b421\b")
            # The host's side of the USB still has the old run's connection. It goes, and comes back.
            renode.monitor("start")
            for _ in range(100):
                if renode.usb("state").get("configured") != 1:
                    break
                time.sleep(0.05)
            wait_info(bench, renode, "no-app", 60)
            body = work / "body.bin"
            body.write_bytes(BODIES.get(name, (b"\xff\xff\xff\xff", ""))[0] * 10000)
            end = BODIES.get(name, (b"", "corrupt"))[1]
            bench.update(bench.pack("body", "9.0.0", body=body))
            info = wait_info(bench, renode, end, 120)
            if info.get("reason") != end:
                print(f"  FAIL {name}: the upload didn't end as it should: {info.get('_text', '')}")
                return 1
            used = int(ask(renode, [f"embr_stack_depth {top} {WINDOW}"], r"embr stack depth (\d+)"))
        finally:
            renode.close()
    left = 100 * (reserved - used) // reserved
    ok = used * 2 <= reserved
    print(f"  {'ok  ' if ok else 'FAIL'} {name}: {used} of {reserved} bytes, {left} % left")
    return 0 if ok else 1


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--board", default=DEFAULT_BOARD, choices=[*STACKS, "all"])
    parser.add_argument("--fwtool", type=Path, default=default_fwtool(ROOT))
    parser.add_argument("--firmware-dir", type=Path, help="holds bootloader/ (default: the release build's)")
    args = parser.parse_args()
    boards = [*STACKS] if args.board == "all" else [args.board]
    return max(measure(ROOT, resolve_board(ROOT, name, args.firmware_dir), args.fwtool) for name in boards)


if __name__ == "__main__":
    sys.exit(main())
