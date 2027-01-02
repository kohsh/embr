#!/usr/bin/env python3
"""Unit tests for embr.boot.full_image, install_bootloader and validate_images."""

from __future__ import annotations

import contextlib
import io
import os
import random
import shutil
import struct
import subprocess
import sys
import tempfile
import time
import unittest
from unittest import mock
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "python"))
from embr.boot import full_image, install_bootloader, validate_images  # noqa: E402
from embr.renode import boot_e2e, examples, openocd_probe  # noqa: E402


def read_intel_hex(text: str) -> dict[int, int]:
    """Address -> byte, checking every record's checksum."""
    memory: dict[int, int] = {}
    upper = 0
    for line in text.splitlines():
        raw = bytes.fromhex(line[1:])
        assert line[0] == ":" and sum(raw) & 0xFF == 0, line
        count, address, kind, data = raw[0], int.from_bytes(raw[1:3], "big"), raw[3], raw[4:-1]
        assert len(data) == count, line
        if kind == 0x04:
            upper = int.from_bytes(data, "big") << 16
        elif kind == 0x00:
            for i, byte in enumerate(data):
                memory[upper + address + i] = byte
        elif kind == 0x01:
            break
    return memory


def read_uf2(blob: bytes) -> tuple[list[int], dict[int, int]]:
    """Parse UF2 blocks back into (family_ids, address -> byte memory map)."""
    assert len(blob) % 512 == 0
    num_blocks = len(blob) // 512
    families: list[int] = []
    memory: dict[int, int] = {}
    for i in range(num_blocks):
        m0, m1, flags, addr, psize, bno, nblk, fam = struct.unpack_from("<8I", blob, i * 512)
        mend = struct.unpack_from("<I", blob, i * 512 + 508)[0]
        assert (m0, m1, mend) == (0x0A324655, 0x9E5D5157, 0x0AB16F30)
        assert flags == 0x00002000
        assert psize == 256
        assert (bno, nblk) == (i, num_blocks)
        families.append(fam)
        payload = blob[i * 512 + 32 : i * 512 + 32 + psize]
        for off, byte in enumerate(payload):
            memory[addr + off] = byte
    return families, memory


def crc32_mpeg2_words(data: bytes) -> int:
    """Reference CRC-32/MPEG-2 over little-endian 32-bit words."""
    crc = 0xFFFFFFFF
    for off in range(0, len(data), 4):
        word = int.from_bytes(data[off : off + 4], "little")
        crc ^= word
        for _ in range(32):
            if crc & 0x80000000:
                crc = ((crc << 1) ^ 0x04C11DB7) & 0xFFFFFFFF
            else:
                crc = (crc << 1) & 0xFFFFFFFF
    return crc


def parse_image_header_verdict(
    raw: bytes,
    board_id: int,
    load_address: int,
    max_body_size: int,
    protocol_minor: int,
    require_magic: bool,
) -> int:
    """Separate Python parser returning the embrBootImageHeaderVerdict_t integer."""
    assert len(raw) == 256
    if require_magic and struct.unpack_from("<I", raw, 0)[0] != 0x57464D45:
        return 1  # BAD_MAGIC
    if struct.unpack_from("<I", raw, 252)[0] != crc32_mpeg2_words(raw[4:252]):
        return 4  # BAD_CRC
    if struct.unpack_from("<H", raw, 4)[0] != 1:
        return 2  # BAD_VERSION
    if struct.unpack_from("<H", raw, 6)[0] != 256:
        return 3  # BAD_SIZE
    if struct.unpack_from("<I", raw, 8)[0] != board_id:
        return 5  # WRONG_BOARD
    if struct.unpack_from("<I", raw, 12)[0] != load_address:
        return 6  # BAD_LOAD_ADDRESS
    body_size = struct.unpack_from("<I", raw, 16)[0]
    if body_size == 0:
        return 7  # BODY_EMPTY
    if body_size > max_body_size:
        return 8  # BODY_TOO_LARGE
    if body_size % 4 != 0:
        return 9  # BODY_UNALIGNED
    if struct.unpack_from("<H", raw, 64)[0] > protocol_minor:
        return 10  # NEEDS_NEWER_BOOTLOADER
    sig_scheme = struct.unpack_from("<H", raw, 128)[0]
    if sig_scheme not in (0, 1):
        return 11  # UNKNOWN_SIGNATURE_SCHEME
    return 0  # OK


class FullImageTest(unittest.TestCase):
    LAYOUT = full_image.FlashLayout(slot_address=0x08010000, slot_size=0x70000)

    def test_slot_holds_header_then_erased_state_words_then_body(self) -> None:
        bootloader = bytes(range(256)) * 10
        header = bytes([0xA5]) * 256
        body = bytes([0x5A, 0x01]) * 300
        runs = full_image.segments(bootloader, header + body, self.LAYOUT)
        memory = read_intel_hex(full_image.to_intel_hex(runs))
        slot = self.LAYOUT.slot_address
        self.assertEqual(bytes(memory[0x08000000 + i] for i in range(len(bootloader))), bootloader)
        self.assertEqual(bytes(memory[slot + i] for i in range(256)), header)
        # The state words aren't written: they stay erased.
        self.assertFalse(any(slot + i in memory for i in range(0x100, 0x200)))
        self.assertEqual(bytes(memory[slot + 0x200 + i] for i in range(len(body))), body)
        self.assertEqual(len(memory), len(bootloader) + 256 + len(body))

    def test_refuses_what_does_not_fit(self) -> None:
        with self.assertRaises(ValueError):
            full_image.segments(bytes(0xC001), bytes(300), self.LAYOUT)
        with self.assertRaises(ValueError):
            full_image.segments(bytes(16), bytes(256), self.LAYOUT)
        with self.assertRaises(ValueError):
            full_image.segments(bytes(16), bytes(256 + 0x70000), self.LAYOUT)

    def test_parses_cmake_flash_map_and_cli_writes_hex(self) -> None:
        with tempfile.TemporaryDirectory() as work:
            root = Path(work)
            cmake_map = root / "flash_map.cmake"
            cmake_map.write_text(
                "set(BOARD_FLASH_SLOT_ADDRESS 0x08010000)\n"
                "set(BOARD_FLASH_SLOT_SIZE 0x00070000)\n",
                encoding="utf-8",
            )
            parsed = full_image.parse_cmake_hex_vars(cmake_map, "BOARD_FLASH_")
            self.assertEqual(parsed["BOARD_FLASH_SLOT_ADDRESS"], 0x08010000)
            self.assertEqual(parsed["BOARD_FLASH_SLOT_SIZE"], 0x70000)

            bl = root / "bl.bin"
            pkg = root / "app.embr"
            out = root / "full.hex"
            bl.write_bytes(bytes([0x11]) * 32)
            pkg.write_bytes(bytes([0x22]) * 256 + bytes([0x33]) * 32)
            with contextlib.redirect_stdout(io.StringIO()):
                rc = full_image.main([
                    "--bootloader", str(bl),
                    "--package", str(pkg),
                    "--out", str(out),
                    "--slot-address", "0x08010000",
                    "--slot-size", "0x70000",
                ])
            self.assertEqual(rc, 0)
            memory = read_intel_hex(out.read_text(encoding="utf-8"))
            self.assertEqual(len(memory), 32 + 256 + 32)

    def test_rp2350_uf2_blocks_and_family_ids(self) -> None:
        layout = full_image.FlashLayout(
            slot_address=0x10011000,
            slot_size=0x3EF000,
            flash_base=0x10000000,
            bootloader_size=0x10000,
        )
        bootloader = bytes([0xAA]) * 512
        header = bytes([0xBB]) * 256
        body = bytes([0xCC]) * 300
        with tempfile.TemporaryDirectory() as work:
            root = Path(work)
            bl = root / "bl.bin"
            pkg = root / "app.embr"
            out_arm = root / "full_arm.uf2"
            out_rv = root / "full_rv.uf2"
            bl.write_bytes(bootloader)
            pkg.write_bytes(header + body)
            with contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(
                    full_image.main([
                        "--bootloader", str(bl),
                        "--package", str(pkg),
                        "--out", str(out_arm),
                        "--slot-address", "0x10011000",
                        "--slot-size", "0x3EF000",
                        "--flash-base", "0x10000000",
                        "--bootloader-size", "0x10000",
                        "--uf2",
                        "--family-id", "rp2350-arm",
                    ]),
                    0,
                )
                self.assertEqual(
                    full_image.main([
                        "--bootloader", str(bl),
                        "--package", str(pkg),
                        "--out", str(out_rv),
                        "--slot-address", "0x10011000",
                        "--slot-size", "0x3EF000",
                        "--flash-base", "0x10000000",
                        "--bootloader-size", "0x10000",
                        "--uf2",
                        "--family-id", "0xE48BFF5A",
                    ]),
                    0,
                )

            arm_uf2 = out_arm.read_bytes()
            rv_uf2 = out_rv.read_bytes()
            # 2 blocks for bootloader (512B) + 1 block for header (256B) + 2 blocks for body (300B) = 5
            self.assertEqual(len(arm_uf2), 5 * 512)
            self.assertEqual(len(rv_uf2), 5 * 512)
            expected_addrs = [0x10000000, 0x10000100, 0x10011000, 0x10011200, 0x10011300]
            for i, want_addr in enumerate(expected_addrs):
                m0, m1, flags, addr, psize, bno, nblk, fam = struct.unpack_from("<8I", arm_uf2, i * 512)
                mend = struct.unpack_from("<I", arm_uf2, i * 512 + 508)[0]
                self.assertEqual((m0, m1, mend), (0x0A324655, 0x9E5D5157, 0x0AB16F30))
                self.assertEqual(flags, 0x00002000)
                self.assertEqual(addr, want_addr)
                self.assertEqual(psize, 256)
                self.assertEqual((bno, nblk), (i, 5))
                self.assertEqual(fam, 0xE48BFF59)
                _, _, _, _, _, _, _, rv_fam = struct.unpack_from("<8I", rv_uf2, i * 512)
                self.assertEqual(rv_fam, 0xE48BFF5A)
            _ = layout


class FullImageBinTest(unittest.TestCase):
    """ESP32: the package overlaid on the merged flash image, as a raw .bin."""

    LAYOUT = full_image.FlashLayout(slot_address=0x8FE00, slot_size=0x200200, flash_base=0)

    def test_overlays_package_and_erases_the_rest_of_the_slot(self) -> None:
        base = bytes([0x11]) * 0x8FE00 + bytes([0x22]) * 0x1000
        header = bytes([0xA5]) * 256
        body = bytes([0x5A, 0x01]) * 300
        image = full_image.overlay_bin(base, header + body, self.LAYOUT)
        self.assertEqual(image[:0x8FE00], base[:0x8FE00])
        self.assertEqual(image[0x8FE00:0x8FF00], header)
        self.assertEqual(image[0x8FF00:0x90000], b"\xff" * 0x100)
        self.assertEqual(image[0x90000:0x90000 + len(body)], body)
        # The base's old bytes in the slot are erased past the body.
        self.assertEqual(image[0x90000 + len(body):len(base)], b"\xff" * (len(base) - 0x90000 - len(body)))

    def test_grows_a_short_base_and_refuses_what_does_not_fit(self) -> None:
        image = full_image.overlay_bin(bytes(16), bytes(256) + b"\x01\x02", self.LAYOUT)
        self.assertEqual(len(image), 0x90002)
        self.assertEqual(image[16:0x8FE00], b"\xff" * (0x8FE00 - 16))
        with self.assertRaises(ValueError):
            full_image.overlay_bin(bytes(16), bytes(256), self.LAYOUT)
        with self.assertRaises(ValueError):
            full_image.overlay_bin(bytes(16), bytes(256 + 0x200001), self.LAYOUT)

    def test_cli_writes_bin(self) -> None:
        with tempfile.TemporaryDirectory() as work:
            base = Path(work) / "base-full.bin"
            base.write_bytes(bytes([0x33]) * 0x1000)
            package = Path(work) / "app.embr"
            package.write_bytes(bytes([0xA5]) * 256 + b"BODY")
            out = Path(work) / "full.bin"
            with contextlib.redirect_stdout(io.StringIO()):
                rc = full_image.main([
                    "--bootloader", str(base), "--package", str(package), "--out", str(out),
                    "--flash-base", "0", "--slot-address", "0x8FE00", "--slot-size", "0x200200",
                ])
            self.assertEqual(rc, 0)
            data = out.read_bytes()
            self.assertEqual(data[:0x1000], base.read_bytes())
            self.assertEqual(data[0x90000:], b"BODY")


class InstallBootloaderTest(unittest.TestCase):
    def test_script_unprotects_writes_then_protects_and_checks(self) -> None:
        image = Path("/tmp/full.hex")
        script = install_bootloader.openocd_script(image, 1000)
        order = [
            script.index(s)
            for s in (
                "0x0FFFAAEC",
                "stm32f2x mass_erase 0",
                f"program {{{image.resolve().as_posix()}}} verify",
                "0x0FF8AAE0",
                "embr_check_options 0x0FF8AAE0 installed",
                "reset run",
            )
        ]
        self.assertEqual(order, sorted(order))
        # It refuses a read-protected chip before writing anything.
        self.assertLess(script.index("read protection"), script.index("0x08192A3B"))

    def test_installed_option_bytes_match_bootloader_contract(self) -> None:
        optcr = install_bootloader.OPTCR_INSTALLED
        self.assertEqual((optcr >> 16) & 0xFFF, 0xFF8)  # WRP on sectors 0-2
        self.assertEqual((optcr >> 8) & 0xFF, 0xAA)     # RDP level 0
        self.assertEqual((optcr >> 2) & 0x3, 0)         # BOR level 3
        self.assertTrue(optcr & (1 << 5))               # software watchdog
        self.assertEqual((install_bootloader.OPTCR_UNPROTECTED >> 16) & 0xFFF, 0xFFF)

    def test_dry_run_prints_command_and_refuses_other_files(self) -> None:
        with tempfile.TemporaryDirectory() as work:
            image = Path(work) / "full.hex"
            image.write_text(":00000001FF\n", encoding="utf-8")
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                self.assertEqual(
                    install_bootloader.main(["--image", str(image), "--probe", "stlink", "--dry-run"]),
                    0,
                )
            self.assertIn("interface/stlink.cfg", out.getvalue())
            self.assertIn("transport select hla_swd", out.getvalue())
            with contextlib.redirect_stderr(io.StringIO()):
                self.assertEqual(install_bootloader.main(["--image", str(Path(work) / "x.bin")]), 2)

    def test_stm32g4_script_and_dry_run(self) -> None:
        image = Path("/tmp/full_g4.hex")
        script = install_bootloader.openocd_g4_script(image, 1000)
        order = [
            script.index(s)
            for s in (
                "0x0000007F",
                # The old option bytes stay in force until they are loaded.
                "stm32l4x option_load 0",
                "stm32l4x mass_erase 0",
                f"program {{{image.resolve().as_posix()}}} verify",
                "0x00170000",
                "embr_check_options 0x004103AA 0x00170000 installed",
                "reset run",
            )
        ]
        self.assertEqual(order, sorted(order))
        self.assertEqual(script.count("stm32l4x option_load 0"), 2)
        self.assertGreater(script.rindex("stm32l4x option_load 0"), script.index("0x00170000"))
        self.assertLess(script.index("read protection"), script.index("0x45670123"))

        optr = install_bootloader.G4_OPTR_INSTALLED
        wrp = install_bootloader.G4_WRP1AR_INSTALLED
        self.assertEqual(optr & 0xFF, 0xAA)             # RDP level 0
        self.assertEqual((optr >> 8) & 0x7, 3)          # BOR level 3
        self.assertTrue(optr & (1 << 16))               # software watchdog
        self.assertTrue(optr & (1 << 22))               # DBANK
        self.assertEqual(wrp & 0x7F, 0)                 # WRP1A_STRT = 0
        self.assertEqual((wrp >> 16) & 0x7F, 23)        # WRP1A_END = 23 (pages 0..23)

        with tempfile.TemporaryDirectory() as work:
            hex_path = Path(work) / "full_g4.hex"
            hex_path.write_text(":00000001FF\n", encoding="utf-8")
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                self.assertEqual(
                    install_bootloader.main(
                        ["--image", str(hex_path), "--mcu", "stm32g4", "--dry-run"]
                    ),
                    0,
                )
            self.assertIn("target/stm32g4x.cfg", out.getvalue())
            self.assertIn("0x4002202C", out.getvalue())

    def test_rp2350_picotool_and_openocd_dry_run(self) -> None:
        with tempfile.TemporaryDirectory() as work:
            uf2_path = Path(work) / "full_rp2350.uf2"
            uf2_path.write_bytes(bytes(512))
            hex_path = Path(work) / "full_rp2350.hex"
            hex_path.write_text(":00000001FF\n", encoding="utf-8")

            out_uf2 = io.StringIO()
            # Whatever picotool this machine has (a build puts one on the PATH): the command is the same.
            with contextlib.redirect_stdout(out_uf2), mock.patch.object(install_bootloader.shutil, "which",
                                                                         return_value=None):
                self.assertEqual(
                    install_bootloader.main(
                        ["--image", str(uf2_path), "--mcu", "rp2350", "--dry-run"]
                    ),
                    0,
                )
            self.assertIn("picotool load -u -v -x", out_uf2.getvalue())

            out_hex = io.StringIO()
            with contextlib.redirect_stdout(out_hex):
                self.assertEqual(
                    install_bootloader.main(
                        ["--image", str(hex_path), "--mcu", "rp2350", "--dry-run"]
                    ),
                    0,
                )
            self.assertIn("target/rp2350.cfg", out_hex.getvalue())

    def test_esp32_esptool_dry_run_and_refuses_other_files(self) -> None:
        with tempfile.TemporaryDirectory() as work:
            image = Path(work) / "full.bin"
            image.write_bytes(bytes(16))
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                rc = install_bootloader.main([
                    "--image", str(image), "--mcu", "esp32p4", "--port", "/dev/ttyACM0",
                    "--esptool", "esptool.py", "--dry-run",
                ])
            self.assertEqual(rc, 0)
            self.assertIn(
                f"esptool.py --chip esp32p4 --port /dev/ttyACM0 write_flash --flash_size keep 0x0 {image}",
                out.getvalue(),
            )
            hex_path = Path(work) / "full.hex"
            hex_path.write_text(":00000001FF\n", encoding="utf-8")
            with contextlib.redirect_stderr(io.StringIO()):
                self.assertEqual(
                    install_bootloader.main(["--image", str(hex_path), "--mcu", "esp32s3", "--dry-run"]), 2
                )



class ValidateImagesTest(unittest.TestCase):
    PICOTOOL = (
        "File boot.uf2 family ID 'rp2350-riscv':\n\nProgram Information\n"
        " name:                embr_reference_bootloader\n"
        " binary start:        0x10000000\n"
        " target chip:         RP2350\n"
        " image type:          RISC-V\n"
    )
    S3 = validate_images.ESP_BOARDS["esp32s3_feather"]

    def test_picotool_report_needs_the_chip_isa_and_flash_base(self) -> None:
        validate_images.check_picotool_info(self.PICOTOOL, "RISC-V")
        with self.assertRaises(validate_images.ValidationError):
            validate_images.check_picotool_info(self.PICOTOOL, "ARM Secure")
        with self.assertRaises(validate_images.ValidationError):
            validate_images.check_picotool_info(self.PICOTOOL.replace("0x10000000", "0x20000000"), "RISC-V")

    def test_esptool_report_needs_the_chip_id_and_a_valid_hash(self) -> None:
        good = "Chip ID: 9 (ESP32-S3)\nValidation hash: " + "ab" * 32 + " (valid)\n"
        validate_images.check_esptool_image_info(good, self.S3)
        for bad in (good.replace("Chip ID: 9", "Chip ID: 18"), good.replace("(valid)", "(invalid)")):
            with self.assertRaises(validate_images.ValidationError):
                validate_images.check_esptool_image_info(bad, self.S3)

    def test_partitions_fit_the_flash_and_apps_are_64k_aligned(self) -> None:
        rows = validate_images.parse_partition_csv(
            "# ESP-IDF Partition Table\n# Name, Type, SubType, Offset, Size, Flags\n"
            "nvs,data,nvs,0x11000,24K,\nfactory,app,factory,0x20000,444K,\nota_0,app,ota_0,0x90000,2M,\n"
        )
        self.assertEqual([r["name"] for r in rows], ["nvs", "factory", "ota_0"])
        validate_images.check_partitions(rows, self.S3)
        with self.assertRaises(validate_images.ValidationError):
            validate_images.check_partitions(rows + [{"name": "x", "type": "app", "subtype": "ota_1",
                                                      "offset": "0x298000", "size": "64K"}], self.S3)
        with self.assertRaises(validate_images.ValidationError):
            validate_images.check_partitions(rows + [{"name": "big", "type": "data", "subtype": "fat",
                                                      "offset": "0x300000", "size": "2M"}], self.S3)

    def test_full_image_has_the_flash_size_bootloader_and_table(self) -> None:
        image = bytearray(b"\xff" * self.S3.flash_size)
        image[0] = 0xE9
        image[0x10000:0x10002] = b"\xaa\x50"
        validate_images.check_full_bin(bytes(image), self.S3)
        with self.assertRaises(validate_images.ValidationError):
            validate_images.check_full_bin(bytes(image[:-1]), self.S3)
        with self.assertRaises(validate_images.ValidationError):
            validate_images.check_full_bin(bytes(image), validate_images.ESP_BOARDS["esp32p4_pico"])


class ImageToolsPropertyTest(unittest.TestCase):
    def test_intel_hex_and_uf2_round_trip_property(self) -> None:
        rng = random.Random(2026)
        for _ in range(100):
            runs: list[tuple[int, bytes]] = []
            cursor = 0x0800FF00 if rng.random() < 0.5 else 0x1000FF00
            for _ in range(rng.randint(1, 5)):
                # Align to 256 so both Intel HEX (16B) and UF2 (256B) accept it.
                cursor += rng.randint(1, 16) * 256
                length = rng.randint(1, 900)
                data = rng.randbytes(length)
                runs.append((cursor, data))
                cursor += ((length + 255) // 256) * 256

            hex_mem = read_intel_hex(full_image.to_intel_hex(runs))
            expected_hex: dict[int, int] = {}
            for start, data in runs:
                for off, byte in enumerate(data):
                    expected_hex[start + off] = byte
            self.assertEqual(hex_mem, expected_hex)

            fam = rng.choice((full_image.UF2_FAMILY_RP2350_ARM_S, full_image.UF2_FAMILY_RP2350_RISCV))
            families, uf2_mem = read_uf2(full_image.to_uf2(runs, family_id=fam))
            self.assertTrue(all(f == fam for f in families))
            expected_uf2: dict[int, int] = {}
            for start, data in runs:
                padded_len = ((len(data) + 255) // 256) * 256
                padded = data + b"\xff" * (padded_len - len(data))
                for off, byte in enumerate(padded):
                    expected_uf2[start + off] = byte
            self.assertEqual(uf2_mem, expected_uf2)

    def test_overlay_bin_and_partition_properties(self) -> None:
        rng = random.Random(2027)
        for _ in range(50):
            slot_addr = rng.randint(1, 8) * 0x10000
            slot_size = rng.randint(2, 8) * 0x10000
            layout = full_image.FlashLayout(slot_address=slot_addr, slot_size=slot_size, flash_base=0)
            base_len = rng.randint(0, slot_addr + slot_size + 512)
            base = rng.randbytes(base_len)
            header = rng.randbytes(256)
            body = rng.randbytes(rng.randint(1, 4096))
            img = full_image.overlay_bin(base, header + body, layout)
            prefix_end = min(len(base), slot_addr)
            self.assertEqual(img[:prefix_end], base[:prefix_end])
            if len(base) < slot_addr:
                self.assertEqual(img[len(base):slot_addr], b"\xff" * (slot_addr - len(base)))
            self.assertEqual(img[slot_addr : slot_addr + 256], header)
            self.assertEqual(img[slot_addr + 256 : slot_addr + 0x200], b"\xff" * 0x100)
            self.assertEqual(img[slot_addr + 0x200 : slot_addr + 0x200 + len(body)], body)
            tail_end = min(len(img), slot_addr + slot_size)
            self.assertEqual(
                img[slot_addr + 0x200 + len(body) : tail_end],
                b"\xff" * (tail_end - (slot_addr + 0x200 + len(body))),
            )

            esp = validate_images.ESP_BOARDS["esp32s3_feather"]
            app_off = rng.randint(1, 15) * 0x10000
            app_sz = rng.randint(1, 8) * 0x10000
            rows = [{"name": "app0", "type": "app", "subtype": "ota_0", "offset": hex(app_off), "size": hex(app_sz)}]
            if app_off + app_sz <= esp.flash_size:
                validate_images.check_partitions(rows, esp)
            else:
                with self.assertRaises(validate_images.ValidationError):
                    validate_images.check_partitions(rows, esp)

    def _find_header_checker(self, tmp_dir: Path) -> Path:
        env_path = os.environ.get("EMBR_BOOT_HEADER_CHECK")
        if env_path and Path(env_path).is_file():
            return Path(env_path)
        repo_root = Path(__file__).resolve().parents[3]
        for pattern in (
            "build/*/src/boot/tests/embr_boot_header_check",
            "build/*/src/boot/tests/*/embr_boot_header_check.exe",
            "build/*/src/boot/tests/embr_boot_header_check.exe",
        ):
            matches = sorted(repo_root.glob(pattern))
            if matches:
                return matches[0]
        cc = shutil.which("clang++") or shutil.which("g++") or shutil.which("c++")
        if cc is None:
            self.fail("embr_boot_header_check binary not found and no C++ compiler available")
        out_bin = tmp_dir / "header_check"
        c_bin = shutil.which("clang") or shutil.which("gcc") or shutil.which("cc")
        assert c_bin is not None
        obj1 = tmp_dir / "crc32.o"
        obj2 = tmp_dir / "image_header.o"
        inc = str(repo_root / "src/boot/image/include")
        subprocess.run(
            [c_bin, "-std=c11", "-c", str(repo_root / "src/boot/image/crc32.c"), "-I", inc, "-o", str(obj1)],
            check=True,
        )
        subprocess.run(
            [c_bin, "-std=c11", "-c", str(repo_root / "src/boot/image/image_header.c"), "-I", inc, "-o", str(obj2)],
            check=True,
        )
        subprocess.run(
            [cc, "-std=c++20", str(repo_root / "src/boot/tests/HeaderCheckTool.cpp"),
             str(obj1), str(obj2), "-I", inc, "-o", str(out_bin)],
            check=True,
        )
        return out_bin

    def test_python_and_cpp_image_header_verdicts_agree(self) -> None:
        rng = random.Random(1337)
        cases: list[tuple[bytes, int, int, int, int, bool]] = []
        for idx in range(300):
            board_id = 0x0F411E01
            load_addr = 0x08010200
            max_body = 0x70000
            proto_minor = rng.randint(0, 5)
            require_magic = bool(idx % 3 != 0)

            raw = bytearray(rng.randbytes(256))
            if idx % 5 != 0:
                struct.pack_into("<I", raw, 0, 0x57464D45 if idx % 7 != 0 else rng.getrandbits(32))
                struct.pack_into("<H", raw, 4, 1 if idx % 11 != 0 else rng.choice((0, 2)))
                struct.pack_into("<H", raw, 6, 256 if idx % 13 != 0 else rng.choice((128, 255)))
                struct.pack_into("<I", raw, 8, board_id if idx % 17 != 0 else board_id ^ 1)
                struct.pack_into("<I", raw, 12, load_addr if idx % 19 != 0 else load_addr + 4)
                if idx % 23 == 0:
                    body_size = 0
                elif idx % 29 == 0:
                    body_size = max_body + 4
                elif idx % 31 == 0:
                    body_size = 1025
                else:
                    body_size = rng.randint(1, 256) * 4
                struct.pack_into("<I", raw, 16, body_size)
                struct.pack_into(
                    "<H", raw, 64,
                    proto_minor if idx % 37 != 0 else proto_minor + 1,
                )
                struct.pack_into("<H", raw, 128, rng.choice((0, 1)) if idx % 41 != 0 else 2)
                if idx % 4 != 0:
                    struct.pack_into("<I", raw, 252, crc32_mpeg2_words(bytes(raw[4:252])))
            cases.append((bytes(raw), board_id, load_addr, max_body, proto_minor, require_magic))

        stdin_text = "\n".join(
            f"{raw.hex()} {board_id:08x} {load_addr:08x} {max_body} {proto_minor} {1 if req else 0}"
            for raw, board_id, load_addr, max_body, proto_minor, req in cases
        ) + "\n"

        with tempfile.TemporaryDirectory() as work:
            checker = self._find_header_checker(Path(work))
            proc = subprocess.run(
                [str(checker)],
                input=stdin_text,
                capture_output=True,
                text=True,
                check=True,
            )
        cpp_verdicts = [int(line) for line in proc.stdout.splitlines() if line.strip()]
        self.assertEqual(len(cpp_verdicts), len(cases))

        seen_verdicts: set[int] = set()
        for idx, (case, cpp_v) in enumerate(zip(cases, cpp_verdicts)):
            py_v = parse_image_header_verdict(*case)
            self.assertEqual(py_v, cpp_v, f"mismatch at case {idx}")
            seen_verdicts.add(py_v)
        self.assertEqual(seen_verdicts, set(range(12)))


class OpenocdProbeTest(unittest.TestCase):
    """The stand-in for a debug probe reads its answers from Renode's console."""

    def test_a_log_message_in_the_middle_of_an_answer(self) -> None:
        prompt = "\x1b[33m(embr_stm32f411) \x1b[0m"
        message = "[11:54:34.4726] [INFO] flash_ctl: Erased sector 99\n"
        answers = (
            f"0x0{message}0010001\n",
            f"0x00010001{message}\n",
            f"{message}0x00010001\n",
            f"0x0001\x1b[33m[11:54:34.4726] [WARNING] usb: no such thing\n0001\n",
        )

        class Renode:
            def __init__(self, answer: str) -> None:
                self.log: list[str] = []
                self.answer = answer

            def monitor(self, command: str) -> None:
                said = command.split('"')[1] + "\n" if command.startswith("echo") else self.answer
                self.log += f"{prompt}{command}\n\n{said}\n".splitlines(keepends=True)

        for answer in answers:
            with self.subTest(answer):
                probe = openocd_probe.Probe(Renode(answer), "stm32f4", ("0", "0"))  # type: ignore[arg-type]
                try:
                    self.assertEqual(probe.read(0x40023C0C), 0x00010001)
                finally:
                    probe.close()


class TwinLimitsTest(unittest.TestCase):
    """What the examples' runner asks a twin once the program has passed."""

    def test_the_answers_are_found_among_log_messages(self) -> None:
        twin = examples.Twin("board", "uart0", ("gpio", 25, False), limits=(("sysbus.a Hooks", 0), ("sysbus.b Entries", 64)))
        prompt = "\x1b[33m(board) \x1b[0m"
        message = "[11:54:34.4726] [INFO] flash_ctl: Erased sector 99\n"
        hooks, entries = f"{prompt}sysbus.a Hooks\n\n", f"{prompt}sysbus.b Entries\n\n"
        for log, right in (
            (f"{hooks}0x00000000\n\n{entries}0x00000040\n\n", True),
            (f"{hooks}0x000{message}00000\n\n{entries}{message}0x0000003{message}0\n", True),
            (f"{hooks}0x000{message}00002\n\n{entries}0x00000030\n\n", False),
            (f"{hooks}0x00000000\n\n{entries}0x0000{message}0041\n\n", False),
            (f"{hooks}0x00000000\n\n", False),
            (message, False),
        ):
            with self.subTest(log):
                problem = examples.over_limit(examples.Result("", log), twin)
                self.assertEqual(problem is None, right, problem)


class EmulatedLimitsTest(unittest.TestCase):
    """Embr Boot's suites: limits in the twin's time, and the touch's event."""

    @staticmethod
    def twin(states: list[dict[str, int]]) -> boot_e2e.Renode:
        """A Renode without a process: "time" moves 1 s each question; "state" gives @p states,
        the last one again and again."""
        renode = boot_e2e.Renode.__new__(boot_e2e.Renode)
        clock = iter(range(10**6))
        queue = list(states)

        def usb(command: str) -> dict[str, int]:
            if command == "time":
                return {"time_us": next(clock) * 1_000_000}
            if command == "state":
                return queue.pop(0) if len(queue) > 1 else queue[0]
            return {}

        renode.usb = usb  # type: ignore[method-assign]
        return renode

    def test_the_touch_waits_while_the_old_configuration_is_on_the_bus(self) -> None:
        old = {"configured": 1, "configurations": 3}
        renode = self.twin([old])
        start = time.monotonic()
        renode.touch(timeout_s=0.6)
        self.assertGreaterEqual(time.monotonic() - start, 0.6, "it returned on the app's configuration")

    def test_the_touch_ends_at_the_next_configuration_or_off_the_bus(self) -> None:
        for after in ({"configured": 1, "configurations": 4}, {"configured": 0, "configurations": 3}):
            with self.subTest(after):
                renode = self.twin([{"configured": 1, "configurations": 3}, after])
                start = time.monotonic()
                renode.touch(timeout_s=5)
                self.assertLess(time.monotonic() - start, 1)

    def test_the_tool_does_not_outlive_a_clock_that_fails(self) -> None:
        renode = boot_e2e.Renode.__new__(boot_e2e.Renode)

        def usb(command: str) -> dict[str, int]:
            raise OSError("the USB model's command port closed")

        renode.usb = usb  # type: ignore[method-assign]
        bench = boot_e2e.Bench(Path("tool"), mock.Mock(), Path("."), renode=renode)
        proc = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(60)"],
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        try:
            with self.assertRaises(OSError):
                bench.wait(proc, 30)
            self.assertIsNotNone(proc.poll(), "the tool still runs")
        finally:
            proc.kill()
            proc.communicate()

    def test_a_limit_needs_both_clocks(self) -> None:
        ahead = iter(range(0, 10**9, 1000))
        start = time.monotonic()
        deadline = boot_e2e.EmulatedDeadline(lambda: float(next(ahead)), 0.3)
        while not deadline.passed():
            time.sleep(0.01)
        self.assertGreaterEqual(time.monotonic() - start, 0.3, "a clock ahead cut it short")
        still = boot_e2e.EmulatedDeadline(lambda: 0.0, 0.1, still_s=0.3)
        with self.assertRaises(boot_e2e.EmulatorStalled):
            while not still.passed():
                time.sleep(0.01)

    def test_every_reference_board_has_a_deterministic_e6_reset(self) -> None:
        for name, profile in boot_e2e.BOARD_PROFILES.items():
            with self.subTest(board=name):
                board = boot_e2e.resolve_board(Path("."), name)
                self.assertIsNotNone(board.reset_cause_address)
                self.assertTrue(
                    bool(board.reset_watch) ^ bool(board.reset_flash),
                    f"{name} must set exactly one of reset_watch or reset_flash",
                )
                if name.startswith("rp2350"):
                    self.assertEqual(board.reset_flash, "sysbus.flash_ctl")
                elif name.startswith("esp32"):
                    self.assertEqual(board.reset_flash, "sysbus.spiflash")
                else:
                    self.assertEqual(board.reset_watch, "DoubleWord")
                    self.assertIsNone(board.reset_flash)
                self.assertEqual(board.reset_flash, profile.reset_flash)


if __name__ == "__main__":
    unittest.main()
