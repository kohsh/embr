#!/usr/bin/env python3
"""What each part of `embr::os` costs: flash and an object's RAM on a Cortex-M4 with FreeRTOS,
built with -Os. The table in src/os/README.md is what --write has put there.

Without --write it checks that no part has grown by more than a tenth since, and that the same
program is as small in C++ as in C (src/os/cost/).

  python3 python/embr/os_cost.py [--write]
"""

from __future__ import annotations

import argparse
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
README = ROOT / "src/os/README.md"
PRESET = "firmware-release"
LIBRARY = ROOT / "build" / PRESET / "src/os/freertos/libembr_os_freertos.a"
BEGIN, END = "<!-- os-cost begin -->", "<!-- os-cost end -->"
CHIP = ["-mcpu=cortex-m4", "-mthumb", "-Os"]
#: For each part its object files and its type. What they share is counted with the first that needs it.
PARTS: dict[str, tuple[list[str], str]] = {
    "Time, status, context": (["kernel.c", "port.c", "status.c"], ""),
    "Tasks and signals": (["task.c"], "embrOsTaskObj_t"),
    "Mutexes": (["mutex.c"], "embrOsMutexObj_t"),
    "Waiting, for all below": (["wait.c", "wait_list.c"], ""),
    "Semaphores": (["semaphore.c"], "embrOsSemaphore_t"),
    "Event flags": (["event.c"], "embrOsEvent_t"),
    "Queues": (["queue.c"], "embrOsQueueObj_t"),
    "Streams and messages": (["stream.c"], "embrOsStream_t"),
    "Pools": (["pool.c"], "embrOsPool_t"),
    "Work queues": (["work.c"], "embrOsWorkQueue_t"),
    "Timers, on a work queue": (["timer.c"], "embrOsTimer_t"),
    "Task list, stack and heap left": (["info.c", "task_list.c"], "embrOsTaskInfo_t"),
}


def output(*cmd: str) -> str:
    return subprocess.run(cmd, cwd=ROOT, check=True, stdout=subprocess.PIPE, text=True).stdout


def definitions() -> list[str]:
    """The sizes of the kernel's objects, as src/os/CMakeLists.txt has them for FreeRTOS."""
    text = (ROOT / "src/os/CMakeLists.txt").read_text(encoding="utf-8").split("_embr_os_kernel freertos")[1]
    sizes = {name: re.search(rf"_embr_os_{name}_size (\d+)", text) for name in ("task", "mutex")}
    return [f"-DEMBR_OS_{name.upper()}_STORAGE_SIZE={found.group(1)}" for name, found in sizes.items() if found]


def flash_of_files() -> dict[str, int]:
    """Code and constants of each object file in the library."""
    rows = re.findall(r"^\s*(\d+)\s+(\d+)\s+\d+\s+\d+\s+\w+\s+(\S+?)\.o(?:bj)? ", output("arm-none-eabi-size", str(LIBRARY)), re.M)
    return {name: int(text) + int(data) for text, data, name in rows}


def ram_of_types(work: Path) -> dict[str, int]:
    types = [name for _, name in PARTS.values() if name]
    source = work / "sizes.c"
    source.write_text("#include <embr/os/os.h>\n" + "".join(f"char {t}_size[sizeof({t})];\n" for t in types))
    compiled = compile_one(source, work)
    found = re.findall(r"^\w+ (\w+) \w (\w+)_size$", output("arm-none-eabi-nm", "-S", str(compiled)), re.M)
    return {name: int(size, 16) for size, name in found}


def compile_one(source: Path, work: Path) -> Path:
    cpp = source.suffix == ".cpp"
    out = work / f"{source.name}.o"
    language = ["-std=c++20", "-fno-exceptions", "-fno-rtti", "-fno-threadsafe-statics"] if cpp else ["-std=c11"]
    output("arm-none-eabi-g++" if cpp else "arm-none-eabi-gcc", *CHIP, *language, *definitions(),
           "-I", str(ROOT / "src/os/include"), "-c", str(source), "-o", str(out))
    return out


def flash_of(compiled: Path) -> int:
    return int(output("arm-none-eabi-size", str(compiled)).splitlines()[1].split()[0])


def table(flash: dict[str, int], ram: dict[str, int]) -> str:
    rows = ["| Part | Flash, bytes | An object, bytes |", "| :-- | --: | --: |"]
    for part, (files, kind) in PARTS.items():
        rows.append(f"| {part} | {sum(flash[name] for name in files)} | {ram[kind] if kind else ''} |".replace("|  |", "| |"))
    return "\n".join(rows)


def grown(before: str, now: str) -> list[str]:
    """The parts that need more than a tenth more than in the table @p before."""
    def read(text: str) -> dict[str, int]:
        return {name: int(size) for name, size in re.findall(r"^\| ([^|]+?) \| (\d+) \|", text, re.M)}
    old = read(before)
    return [f"{name}: {old.get(name, 0)} -> {size} bytes" for name, size in read(now).items() if size > 1.1 * old.get(name, 0)]


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--write", action="store_true", help="update the table in src/os/README.md")
    args = parser.parse_args()

    if not (ROOT / "build" / PRESET / "CMakeCache.txt").exists():
        subprocess.run(["cmake", "--preset", PRESET], cwd=ROOT, check=True, stdout=subprocess.DEVNULL)
    subprocess.run(["cmake", "--build", str(ROOT / "build" / PRESET), "--target", "embr_os_freertos"],
                   cwd=ROOT, check=True, stdout=subprocess.DEVNULL)
    with tempfile.TemporaryDirectory(prefix="embr-os-cost-") as tmp:
        now = table(flash_of_files(), ram_of_types(Path(tmp)))
        c, cpp = (flash_of(compile_one(ROOT / "src/os/cost" / name, Path(tmp))) for name in ("same.c", "same.cpp"))
    print(now)
    print(f"\nThe same program: {c} bytes in C, {cpp} in C++.")

    text = README.read_text(encoding="utf-8")
    head, rest = text.split(BEGIN)
    before, tail = rest.split(END)
    if args.write:
        README.write_text(f"{head}{BEGIN}\n{now}\n{END}{tail}", encoding="utf-8")
        return 0
    problems = grown(before, now) + ([f"C++ needs {cpp - c} bytes more than C"] if cpp > c else [])
    for problem in problems:
        print(f"FAIL {problem}")
    if problems:
        print("If that is meant to be: python3 embr.py --run os-cost --write")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
