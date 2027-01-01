#!/usr/bin/env python3
"""Tests of layout.py."""
from __future__ import annotations

import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from embr.layout import (  # noqa: E402
    Item, check_ties, compare, dump, file_label, first_difference, images, known_ties, read_layout, ties)


def make_elf(sections: list[tuple[str, int, int, bool]], symbols: list[tuple[str, int, int, int, int]]) -> bytes:
    """A 32-bit little-endian ELF file: @p sections as (name, address, size, loaded), @p symbols as
    (name, value, size, type, section index from 1)."""
    names = b"\0.shstrtab\0.symtab\0.strtab\0"
    offsets = {}
    for name, *_ in sections:
        offsets[name] = len(names)
        names += name.encode() + b"\0"
    strings = b"\0"
    symbol_names = []
    for name, *_ in symbols:
        symbol_names.append(len(strings))
        strings += name.encode() + b"\0"
    table = b"\0" * 16
    for (name, value, size, kind, index), offset in zip(symbols, symbol_names):
        table += struct.pack("<IIIBBH", offset, value, size, 0x10 | kind, 0, index)
    body = names + strings + table
    names_at, strings_at, table_at = 52, 52 + len(names), 52 + len(names) + len(strings)
    shoff = 52 + len(body)
    headers = [struct.pack("<10I", *([0] * 10))]
    for name, address, size, loaded in sections:
        headers.append(struct.pack("<10I", offsets[name], 8, 0x2 if loaded else 0, address, 0, size, 0, 0, 4, 0))
    shstrndx = len(headers)
    headers.append(struct.pack("<10I", 1, 3, 0, 0, names_at, len(names), 0, 0, 1, 0))
    headers.append(struct.pack("<10I", 11, 2, 0, 0, table_at, len(table), shstrndx + 2, 0, 4, 16))
    headers.append(struct.pack("<10I", 19, 3, 0, 0, strings_at, len(strings), 0, 0, 1, 0))
    header = b"\x7fELF\x01\x01\x01" + b"\0" * 9 + struct.pack(
        "<HHIIIIIHHHHHH", 2, 40, 1, 0, 0, shoff, 0, 52, 0, 0, 40, len(headers), shstrndx)
    return header + body + b"".join(headers)


MAP = """\
Linker script and memory map

.text           0x08000000      0x200
 SORT_BY_NAME(*libc.a:*)(.text)
 .text          0x08000000       0x10 /opt/arm/lib/libc.a(libc_a-memcpy.o)
 .text          0x08000010       0x10 /opt/arm/lib/libc.a(libc_a-strlen.o)
 *(.text)
 .text          0x08000020        0x0 CMakeFiles/app.dir/main.c.obj
 .text          0x08000020       0x14 CMakeFiles/app.dir/startup.s.obj
 .text          0x08000034       0x10 /opt/arm/lib/libgcc.a(_dvmd_tls.o)
 .text          0x08000044        0x0 /opt/arm/lib/libgcc.a(_empty.o)
 *(SORT_BY_NAME(.rodata*))
 .rodata.blanks.1
                0x08000044        0x4 C:\\arm\\lib\\libc.a(libc_a-svfprintf.o)
 .rodata.blanks.1
                0x08000048        0x4 C:\\arm\\lib\\libc.a(libc_a-vfiprintf.o)
 .rodata.kPort  0x0800004c        0x4 src/hal/libembr_hal.a(uart.c.obj)
 .rodata.kPort  0x08000050        0x4 src/boot/libembr_boot_app.a(app_port.c.obj)
 *(SORT_BY_NAME(.text*))
 .text.a        0x08000044        0x4 CMakeFiles/app.dir/a.c.obj
 .text.a        0x08000048        0x4 CMakeFiles/app.dir/b.c.o
 .text.a_rather_long_name_that_wraps
                0x0800004c        0x4 CMakeFiles/app.dir/a.c.obj
 .text.a_rather_long_name_that_wraps
                0x08000050        0x4 C:\\b\\CMakeFiles\\app.dir\\b.c.obj
 KEEP (*(.init))
 .init          0x08000054        0x4 /opt/arm/lib/crti.o
 .init          0x08000058        0x4 /opt/arm/lib/crtn.o
 *crt0.o(.text)

.ARM.attributes
                0x00000000       0x2e
 *(.ARM.attributes)
 .ARM.attributes
                0x00000000       0x2e /opt/arm/lib/crti.o
 .ARM.attributes
                0x0000002e       0x2e CMakeFiles/app.dir/main.c.obj
OUTPUT(app.elf elf32-littlearm)
"""


class LayoutTest(unittest.TestCase):
    def test_reads_loaded_sections_and_defined_symbols_in_address_order(self) -> None:
        elf = make_elf([(".text", 0x08000000, 0x100, True), (".comment", 0, 0x20, False)],
                       [("b", 0x08000011, 0x8, 2, 1), ("a", 0x08000000, 0x10, 1, 1), ("note", 0, 4, 1, 2)])
        self.assertEqual(read_layout(elf), [
            Item("section", ".text", 0x08000000, 0x100),
            Item("symbol", "a", 0x08000000, 0x10),
            Item("symbol", "b", 0x08000010, 0x8),  # a function's Thumb bit is not its address
        ])

    def test_a_line_reads_back_as_the_item(self) -> None:
        item = Item("symbol", "a name", 0x20000010, 0x18)
        self.assertEqual(Item.parse(item.line()), item)

    def test_names_the_first_symbol_that_moved(self) -> None:
        a = [Item("symbol", "memcpy", 0x100, 0x10).line(), Item("symbol", "strlen", 0x110, 0x8).line()]
        b = [Item("symbol", "strlen", 0x100, 0x8).line(), Item("symbol", "memcpy", 0x108, 0x10).line()]
        self.assertEqual(first_difference(a, b),
                         "symbol memcpy: 0x00000100 (16 bytes) in the first, 0x00000108 (16 bytes) in the second")
        self.assertEqual(compare({"x.elf": a}, {"x.elf": a}), [])
        self.assertEqual(compare({"x.elf": a}, {"x.elf": b}), [f"x.elf: {first_difference(a, b)}"])
        self.assertEqual(compare({"x.elf": a}, {}), ["x.elf: only in the first"])

    def test_tells_two_symbols_of_one_name_apart(self) -> None:
        a = [Item("symbol", "s_state", 0x10, 4).line(), Item("symbol", "s_state", 0x20, 4).line()]
        b = [Item("symbol", "s_state", 0x10, 4).line()]
        self.assertEqual(first_difference(a, b), "symbol s_state is only in the first")
        self.assertEqual(first_difference(b, a), "symbol s_state is only in the second")

    def test_a_file_is_named_the_same_by_every_host_and_build_tool(self) -> None:
        self.assertEqual(file_label("/opt/arm/lib/libc.a(libc_a-memcpy.o)"), "libc.a(libc_a-memcpy.o)")
        self.assertEqual(file_label("C:\\b\\CMakeFiles\\app.dir\\b.c.obj"), "b.c")
        self.assertEqual(file_label("CMakeFiles/app.dir/b.c.o"), "b.c")

    def test_finds_two_members_of_one_toolchain_archive_that_the_sort_cannot_order(self) -> None:
        self.assertEqual(ties(MAP, {".text"}), {
            ".rodata.blanks.1": {"libc.a(libc_a-svfprintf.o)", "libc.a(libc_a-vfiprintf.o)"},
        })

    def test_leaves_out_the_link_line_what_is_sorted_by_file_and_what_is_not_loaded(self) -> None:
        found = ties(MAP, {".text"})
        for name in (".text", ".text.a", ".init", ".rodata.kPort", ".ARM.attributes"):
            self.assertNotIn(name, found)  # the build's own files, crti and crtn: the link line
        self.assertEqual(ties(MAP, set()), {})
        self.assertEqual(ties(MAP.replace("SORT_BY_NAME(*libc.a:*)(.text)", "*(.text)"), {".text"})[".text"],
                         {"libc.a(libc_a-memcpy.o)", "libc.a(libc_a-strlen.o)", "startup.s",
                          "libgcc.a(_dvmd_tls.o)"})  # all that this rule takes: the libc members tie

    def test_checks_each_image_of_a_build_against_the_known_ones(self) -> None:
        with tempfile.TemporaryDirectory() as folder:
            build = Path(folder)
            (build / "app.elf").write_bytes(make_elf([(".text", 0x08000000, 0x200, True)], []))
            (build / "app.elf.map").write_text(MAP, encoding="utf-8")
            (build / "plain.elf").write_bytes(make_elf([(".text", 0, 4, True)], []))
            self.assertEqual(check_ties(build, {".rodata.blanks.1"}), [])
            self.assertEqual(check_ties(build, set()), [
                "app.elf: .rodata.blanks.1 from libc.a(libc_a-svfprintf.o), libc.a(libc_a-vfiprintf.o)"])
            self.assertEqual(list(dump(build)), ["app.elf"])  # only the images linked with a map

    def test_finds_the_map_by_either_name(self) -> None:
        with tempfile.TemporaryDirectory() as folder:
            build = Path(folder)
            for name in ("ours.elf", "espidf.elf", "neither.elf"):
                (build / name).write_bytes(make_elf([(".text", 0, 4, True)], []))
            (build / "ours.elf.map").write_text("", encoding="utf-8")  # embr_link_map()
            (build / "espidf.map").write_text("", encoding="utf-8")  # ESP-IDF, embr_espidf_add_app()
            self.assertEqual([elf.name for elf in images(build)], ["espidf.elf", "ours.elf"])

    def test_reads_the_known_ones_from_several_files(self) -> None:
        with tempfile.TemporaryDirectory() as folder:
            first, second = Path(folder) / "a.txt", Path(folder) / "b.txt"
            first.write_text("# a comment\n.init   why\n\n", encoding="utf-8")
            second.write_text(".rodata  why  # and a note\n", encoding="utf-8")
            self.assertEqual(known_ties([first, second]), {".init", ".rodata"})


if __name__ == "__main__":
    unittest.main()
