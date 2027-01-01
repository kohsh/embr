#!/usr/bin/env python3
"""Where the linker put each part of an image, and what its script can't order.

The promise of docs/agent_archive/2026-12-28_reproducible_firmware_plan.md: the same source and
compiler give the same layout from any build tool on any host. This checks it:

- `dump` writes the layout of each boot image in a build (its loaded sections and its symbols in
  address order, with sizes; not the debug info) to one file;
- `compare` compares two such files, from two build tools or two hosts, and names the first
  symbol that moved;
- `ties` reads each image's linker map and fails on a loaded section name that comes from two or
  more members of one of the toolchain's archives (`libc.a`, `libgcc.a`...) under a rule that
  orders by section name alone. The linker keeps such sections in the order it met them, which
  there is the archive's member order, and that differs between the toolchain's packages for
  each host (Arm's Linux and Windows 13.2.rel1 do). Each one either gets a rule in the linker
  script (`SORT_BY_NAME(<archive>:*)`) or a line in a file of known ones (`--known`), with the
  reason its order is still the same everywhere. A tie between the build's own files follows the
  link line and the build's own archives, which CMake makes the same on every host and with every
  build tool (and `compare` checks).

The ELF reader is this file's own (32-bit little-endian, as every Embr board is), so nothing
from the toolchain is needed.
"""

from __future__ import annotations

import argparse
import json
import re
import struct
import sys
from dataclasses import dataclass
from pathlib import Path, PurePosixPath
from typing import Iterable, Optional

SHF_ALLOC = 0x2
SHT_NOBITS = 8
SHT_SYMTAB = 2
STT_OBJECT, STT_FUNC = 1, 2
SHN_LORESERVE = 0xFF00


@dataclass(frozen=True)
class Item:
    """One line of a layout: a section or a symbol, where it is and how big."""

    kind: str  # "section" or "symbol"
    name: str
    address: int
    size: int

    def line(self) -> str:
        return f"{self.kind} {self.address:08x} {self.size:x} {self.name}"

    @staticmethod
    def parse(line: str) -> "Item":
        kind, address, size, name = line.split(" ", 3)
        return Item(kind, name, int(address, 16), int(size, 16))


def read_layout(data: bytes) -> list[Item]:
    """The loaded sections and the defined functions and objects of the ELF image @p data."""
    if data[:4] != b"\x7fELF" or data[4] != 1 or data[5] != 1:
        raise ValueError("not a 32-bit little-endian ELF file")
    shoff, = struct.unpack_from("<I", data, 32)
    shentsize, shnum, shstrndx = struct.unpack_from("<HHH", data, 46)
    headers = [struct.unpack_from("<10I", data, shoff + i * shentsize) for i in range(shnum)]

    def text(table: int, offset: int) -> str:
        start = headers[table][4] + offset
        return data[start:data.index(b"\0", start)].decode()

    items: list[Item] = []
    for name, kind, flags, address, _, size, *_ in headers:
        if flags & SHF_ALLOC and size:
            items.append(Item("section", text(shstrndx, name), address, size))
    for header in headers:
        if header[1] != SHT_SYMTAB:
            continue
        strings, entry = header[6], header[9]
        for offset in range(header[4], header[4] + header[5], entry):
            name, value, size, info, _, shndx = struct.unpack_from("<IIIBBH", data, offset)
            if info & 0xF not in (STT_OBJECT, STT_FUNC) or not 0 < shndx < SHN_LORESERVE:
                continue
            if not headers[shndx][2] & SHF_ALLOC:
                continue
            items.append(Item("symbol", text(strings, name), value & ~1 if info & 0xF == STT_FUNC else value,
                              size))
    return sorted(items, key=lambda item: (item.address, item.kind, item.name, item.size))


def map_of(elf: Path) -> Path:
    """The map of @p elf: `<file>.elf.map`, where embr_link_map() writes it, or else
    `<file>.map`, where ESP-IDF and embr_espidf_add_app() do."""
    beside = elf.with_name(elf.name + ".map")
    return beside if beside.is_file() else elf.with_suffix(".map")


def images(build: Path) -> list[Path]:
    """The images in @p build that are linked with a map (embr_link_map()), in name order."""
    found = []
    for elf in build.rglob("*.elf"):
        if map_of(elf).is_file() and "CMakeFiles" not in elf.parts:
            found.append(elf)
    return sorted(found, key=lambda elf: (elf.name, str(elf)))


def dump(build: Path) -> dict[str, list[str]]:
    """The layout of each image in @p build, by file name."""
    layouts: dict[str, list[str]] = {}
    for elf in images(build):
        if elf.name in layouts:
            raise ValueError(f"two images named {elf.name} in {build}")
        layouts[elf.name] = [item.line() for item in read_layout(elf.read_bytes())]
    return layouts


def first_difference(a: list[str], b: list[str]) -> str:
    """What differs first between the layouts @p a and @p b of one image, in words."""
    items_a, items_b = [Item.parse(line) for line in a], [Item.parse(line) for line in b]
    places_b: dict[tuple[str, str], list[Item]] = {}
    for item in items_b:
        places_b.setdefault((item.kind, item.name), []).append(item)
    seen: dict[tuple[str, str], int] = {}
    for item in items_a:
        key = (item.kind, item.name)
        index = seen.get(key, 0)
        seen[key] = index + 1
        others = places_b.get(key, [])
        if index >= len(others):
            return f"{item.kind} {item.name} is only in the first"
        other = others[index]
        if (other.address, other.size) != (item.address, item.size):
            return (f"{item.kind} {item.name}: 0x{item.address:08x} ({item.size} bytes) in the first, "
                    f"0x{other.address:08x} ({other.size} bytes) in the second")
    for key, others in places_b.items():
        if len(others) > seen.get(key, 0):
            return f"{key[0]} {key[1]} is only in the second"
    return "the same items, in another order"


def compare(a: dict[str, list[str]], b: dict[str, list[str]]) -> list[str]:
    """Each difference between the layouts @p a and @p b of a build, one line each."""
    problems = []
    for name in sorted(set(a) | set(b)):
        if name not in b:
            problems.append(f"{name}: only in the first")
        elif name not in a:
            problems.append(f"{name}: only in the second")
        elif a[name] != b[name]:
            problems.append(f"{name}: {first_difference(a[name], b[name])}")
    return problems


# The map

#: An input section in the map: its name, then (on the same line or the next) address, size, file.
SECTION = re.compile(r"^ (\.\S+|COMMON)(?:\s+0x([0-9a-f]+)\s+0x([0-9a-f]+)\s+(.+))?$")
PLACE = re.compile(r"^\s+0x([0-9a-f]+)\s+0x([0-9a-f]+)\s+(.+)$")
#: A statement of the script: a file pattern and its sections, maybe in KEEP or a sort.
STATEMENT = re.compile(r"^ (?!\.)(?!\*fill\*)(\S.*\))\s*$")


def file_label(path: str) -> str:
    """@p path as the same on every host and with every build tool: `archive.a(member)`, or an
    object's own name without its folder or its `.o`/`.obj`."""
    path = path.strip().replace("\\", "/")
    match = re.match(r"^(.*)\((.+)\)$", path)
    if match:
        return f"{PurePosixPath(match.group(1)).name}({match.group(2)})"
    name = PurePosixPath(path).name
    return re.sub(r"\.obj$|\.o$", "", name)


#: The toolchain's own archives: their member order is the package's, so it may differ by host.
TOOLCHAIN_ARCHIVE = re.compile(r"^lib(c|g|m|gcc|nosys|rdimon|rdpmon|gloss-linux|stdc\+\+|supc\+\+)(_nano)?\.a\(")


def from_one_toolchain_archive(files: set[str]) -> bool:
    """Whether two or more of @p files (as file_label() names them) are members of one toolchain archive."""
    archives = [label.split("(", 1)[0] for label in files if TOOLCHAIN_ARCHIVE.match(label)]
    return len(archives) != len(set(archives))


def by_section_name_only(statement: str) -> bool:
    """Whether @p statement takes its sections from any file in the order the linker meets the files."""
    body = statement.strip()
    if body.startswith("KEEP"):
        body = body[body.index("(") + 1:].strip()
    if body.startswith("SORT"):  # SORT_BY_NAME(<files>)(<sections>): sorted by file
        return False
    return body.startswith("*(") or body.startswith("*(SORT")


#: An output section of the map: its name at the start of the line.
OUTPUT = re.compile(r"^(\.\S+)")


def ties(map_text: str, loaded: set[str]) -> dict[str, set[str]]:
    """Section names in @p map_text that come from two or more members of one toolchain archive
    under a statement that orders by section name alone, with all the files they come from: in the
    output sections named in @p loaded."""
    found: dict[str, set[str]] = {}
    statement: Optional[str] = None
    output: Optional[str] = None
    pending: Optional[str] = None
    by_statement: dict[tuple[str, str], set[str]] = {}
    started = False
    for line in map_text.splitlines():
        if not started:
            started = line.startswith("Linker script and memory map")
            continue
        if line.startswith("/DISCARD/") or line.startswith("OUTPUT("):
            break
        if pending is not None:
            place = PLACE.match(line)
            name, pending = pending, None
            if place:
                note(by_statement, statement, name, int(place.group(2), 16), place.group(3))
                continue
        section = SECTION.match(line)
        if section:
            if section.group(2) is None:
                pending = section.group(1)
            else:
                note(by_statement, statement, section.group(1), int(section.group(3), 16), section.group(4))
            continue
        match = STATEMENT.match(line)
        if match:
            statement = match.group(1) if output in loaded else None
        elif line and not line.startswith(" "):
            heading = OUTPUT.match(line)  # an output section begins
            output, statement = (heading.group(1) if heading else None), None
    for (rule, name), files in by_statement.items():
        if from_one_toolchain_archive(files) and by_section_name_only(rule):
            found.setdefault(name, set()).update(files)
    return found


def note(by_statement: dict[tuple[str, str], set[str]], statement: Optional[str], name: str, size: int,
         path: str) -> None:
    if statement is not None and size:
        by_statement.setdefault((statement, name), set()).add(file_label(path))


def known_ties(paths: Iterable[Path]) -> set[str]:
    """The section names in the files @p paths, one a line, each with the reason its order is the
    same everywhere."""
    names = set()
    for line in (line for path in paths for line in path.read_text(encoding="utf-8").splitlines()):
        fields = line.split("#", 1)[0].split()
        if fields:
            names.add(fields[0])
    return names


def check_ties(build: Path, known: set[str]) -> list[str]:
    """Each image in @p build with a tie that isn't in @p known, one line each."""
    problems = []
    for elf in images(build):
        loaded = {item.name for item in read_layout(elf.read_bytes()) if item.kind == "section"}
        found = ties(map_of(elf).read_text(encoding="utf-8", errors="replace"), loaded)
        for name, files in sorted(found.items()):
            if name not in known:
                problems.append(f"{elf.name}: {name} from {', '.join(sorted(files))}")
    return problems


def main(argv: Optional[Iterable[str]] = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    commands = parser.add_subparsers(dest="command", required=True)
    dumping = commands.add_parser("dump", help="the layout of each boot image in a build, to a file")
    dumping.add_argument("build", type=Path)
    dumping.add_argument("--out", type=Path, required=True)
    comparing = commands.add_parser("compare", help="two layouts of the same build")
    comparing.add_argument("first", type=Path)
    comparing.add_argument("second", type=Path)
    tying = commands.add_parser("ties", help="what each image's linker script can't order")
    tying.add_argument("build", type=Path)
    tying.add_argument("--known", type=Path, action="append", default=[],
                       help="section names whose order is the same everywhere, with why (more than once: all of them)")
    args = parser.parse_args(list(argv) if argv is not None else None)

    if args.command == "dump":
        layouts = dump(args.build)
        if not layouts:
            print(f"layout: no image with a map in {args.build}", file=sys.stderr)
            return 1
        args.out.write_text(json.dumps(layouts, indent=0, sort_keys=True) + "\n", encoding="utf-8")
        print(f"layout: {len(layouts)} images from {args.build} in {args.out}")
        return 0
    if args.command == "compare":
        problems = compare(json.loads(args.first.read_text(encoding="utf-8")),
                           json.loads(args.second.read_text(encoding="utf-8")))
        for problem in problems:
            print(f"layout: {problem}")
        if not problems:
            print(f"layout: {args.first.name} and {args.second.name} are the same")
        return 1 if problems else 0
    count = len(images(args.build))
    problems = check_ties(args.build, known_ties(args.known))
    for problem in problems:
        print(f"layout: {problem}: the linker keeps the order it met them in; give them a rule")
    if count == 0:
        print(f"layout: no image with a map in {args.build}", file=sys.stderr)
        return 1
    if not problems:
        print(f"layout: every loaded section of {count} images has one order")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
