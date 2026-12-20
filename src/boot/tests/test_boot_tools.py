#!/usr/bin/env python3
"""Unit tests for embr.boot.full_image, install_bootloader and validate_images."""

from __future__ import annotations

import contextlib
import io
import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "python"))
from embr.boot import full_image, install_bootloader, validate_images  # noqa: E402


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
                "stm32l4x mass_erase 0",
                f"program {{{image.resolve().as_posix()}}} verify",
                "0x00170000",
                "embr_check_options 0x004103AA 0x00170000 installed",
                "reset run",
            )
        ]
        self.assertEqual(order, sorted(order))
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
            with contextlib.redirect_stdout(out_uf2):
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


if __name__ == "__main__":
    unittest.main()
