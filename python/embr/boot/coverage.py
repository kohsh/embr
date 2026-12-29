#!/usr/bin/env python3
"""Whether Embr Boot's host tests take every branch of what runs in the bootloader: the core, the
image format, the protocol and the contract (docs/design/embr_boot_design.md, 6.3 item 4).

The branches that no test can take are listed here with the reason. It fails for one that isn't
listed, and for one that is listed although a test takes it.

  python3 python/embr/boot/coverage.py
"""

from __future__ import annotations

import json
import os
import shutil
import subprocess
import sys
from pathlib import Path
from typing import Optional

ROOT = Path(__file__).resolve().parents[3]
BUILD = ROOT / "build" / "boot-coverage"
SOURCES = ("src/boot/core", "src/boot/image", "src/boot/protocol", "src/boot/contract")
FLAGS = "-fprofile-instr-generate -fcoverage-mapping"
TRUE, FALSE = "never true", "never false"

#: (file, the condition's beginning, outcome): why no test can take it.
EXCLUDED: dict[tuple[str, str, str], str] = {
    ("src/boot/core/bl_boot.c", "bodySize < 4U", TRUE):
        "the header's check refuses a body that is empty or no whole words",
    ("src/boot/core/bl_boot.c", "(crc != 0U)", FALSE):
        "one header in four thousand million has that CRC",
    ("src/boot/core/bl_session.c", "granule > sizeof(((embrBootSession_t *)0)->granuleBuf)", TRUE):
        "no layout has pages of more than 256 bytes; it guards the buffer",
    ("src/boot/core/bl_slot.c", "granule > 256U", TRUE):
        "the same",
    ("src/boot/core/bl_session.c", "embrBootFrameEncode(", FALSE):
        "every answer fits into the buffer for it",
    ("src/boot/core/bl_session.c", "(extraLen < sizeof payload)", FALSE):
        "no answer has more than 11 extra bytes; it guards the buffer",
    ("src/boot/core/bl_session.c", "(pSession->progressDone > pSession->progressTotal)", TRUE):
        "nothing counts further than its total; it guards the percentage",
    ("src/boot/core/bl_session.c", "default", TRUE):
        "the erase has no other steps",
    ("src/boot/core/bl_session.c", "verdict != EMBR_BOOT_OK", TRUE):
        "the header in flash is the one that BEGIN has checked, compared just before",
    ("src/boot/core/bl_session.c", "policy < 0", TRUE):
        "the same, for its signature",
    ("src/boot/protocol/bl_frame.c", "(payloadLen > EMBR_BOOT_MAX_PAYLOAD)", TRUE):
        "a longer frame has overflowed the decoder's buffer and is dropped before",
}


def run(cmd: list[str], env: Optional[dict[str, str]] = None, quiet: bool = True) -> str:
    """Its output; ends the program if it fails."""
    done = subprocess.run(cmd, cwd=ROOT, env={**os.environ, **(env or {})}, text=True,
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT if quiet else None)
    if done.returncode != 0:
        print(done.stdout[-6000:])
        sys.exit(f"failed: {' '.join(cmd[:4])} ...")
    return done.stdout


def llvm() -> tuple[str, str, str, str]:
    """clang, clang++, llvm-profdata and llvm-cov, all of one LLVM."""
    places = [os.environ.get("LLVM_BIN", ""), "/opt/homebrew/opt/llvm/bin", "/usr/local/opt/llvm/bin"]
    clang = shutil.which("clang", path=os.pathsep.join(p for p in places if p)) or shutil.which("clang")
    if clang is None:
        sys.exit("clang isn't installed")
    beside = Path(clang).resolve().parent
    found = [str(beside / name) for name in ("clang", "clang++", "llvm-profdata", "llvm-cov")]
    missing = [tool for tool in found if not Path(tool).exists()]
    if missing:
        sys.exit(f"not beside {clang}: {', '.join(Path(m).name for m in missing)}")
    return found[0], found[1], found[2], found[3]


def untaken(report: dict) -> tuple[set[tuple[str, str, str]], int]:
    """The outcomes that no test had, as in EXCLUDED, and how many there are in all."""
    missed: set[tuple[str, str, str]] = set()
    total = 0
    # An inline function of a header is there once for each file that uses it: a branch is taken
    # if a test takes it in any of them.
    for file in report["data"][0]["files"]:
        name = Path(file["filename"]).resolve().relative_to(ROOT).as_posix()
        lines = Path(file["filename"]).read_text(encoding="utf-8").splitlines()
        counts: dict[tuple[int, int, int, int], list[int]] = {}
        for *place, taken, not_taken in (branch[:6] for branch in file["branches"]):
            seen = counts.setdefault((place[0], place[1], place[2], place[3]), [0, 0])
            seen[0] += taken
            seen[1] += not_taken
        for (line, column, end_line, end_column), (taken, not_taken) in counts.items():
            last = end_column - 1 if end_line == line else None
            code = lines[line - 1][column - 1:last].strip()
            total += 2
            if taken == 0:
                missed.add((name, code, TRUE))
            if not_taken == 0:
                missed.add((name, code, FALSE))
    return missed, total


def main() -> int:
    clang, clangxx, profdata, cov = llvm()
    run(["cmake", "--preset", "host-debug", "-B", str(BUILD), f"-DCMAKE_C_COMPILER={clang}",
         f"-DCMAKE_CXX_COMPILER={clangxx}", f"-DCMAKE_C_FLAGS={FLAGS}", f"-DCMAKE_CXX_FLAGS={FLAGS}",
         "-DCMAKE_EXE_LINKER_FLAGS=-fprofile-instr-generate"])
    run(["cmake", "--build", str(BUILD), "--target", "embr_boot_tests", "--parallel", str(os.cpu_count() or 2)])
    tests = next(p for p in BUILD.rglob("embr_boot_tests") if p.is_file())
    raw, merged = BUILD / "boot.profraw", BUILD / "boot.profdata"
    # Fewer random sequences than in the tests proper: they take no other branches.
    run([str(tests)], env={"LLVM_PROFILE_FILE": str(raw), "EMBR_BOOT_CUT_SEQUENCES": "300"})
    run([profdata, "merge", "-o", str(merged), str(raw)])
    report = json.loads(run([cov, "export", str(tests), f"-instr-profile={merged}", *SOURCES], quiet=False))

    missed, total = untaken(report)
    new, stale = sorted(missed - EXCLUDED.keys()), sorted(EXCLUDED.keys() - missed)
    for name, code, outcome in new:
        print(f"  {name}: {code}  [{outcome}]")
    for name, code, outcome in stale:
        print(f"  {name}: {code}  [{outcome}] is excluded, but a test takes it, or it is gone")
    print(f"{total - len(missed)} of {total} branches taken, {len(EXCLUDED)} excluded with a reason.")
    if new or stale:
        print("Write a test for it, or say in python/embr/boot/coverage.py why there can't be one.")
    return 1 if new or stale else 0


if __name__ == "__main__":
    sys.exit(main())
