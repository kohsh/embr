#!/usr/bin/env python3
"""Installs an Embr Boot full image over SWD with OpenOCD, and sets the
STM32F4 option bytes the bootloader expects (docs/design/embr_boot_design.md):

  - WRP on sectors 0-2, so nothing but a debugger rewrites the bootloader
  - BOR level 3 (about 2.7 V), so flash isn't written on a sagging supply
  - RDP level 0, so the device can always be recovered over SWD
  - the software watchdog, so the watchdog starts only when the bootloader
    starts it

  python3 -m embr.boot.install_bootloader --image full.hex
  python3 -m embr.boot.install_bootloader --image full.hex --mcu stm32g4
  python3 -m embr.boot.install_bootloader --image full.hex --probe stlink
  python3 -m embr.boot.install_bootloader --image full.hex --dry-run

On ESP32 (--mcu esp32p4 / esp32s3) the image is the raw full .bin
(embr.boot.full_image), written from offset 0 with esptool through the mask
ROM's download mode (hold BOOT, tap RESET); the ROM can't be overwritten, so
the device always stays recoverable:

  python3 -m embr.boot.install_bootloader --image full.bin --mcu esp32p4 --port /dev/ttyACM0
"""

from __future__ import annotations

import argparse
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

#: Supported target MCUs.
MCUS = ("stm32f4", "stm32g4", "rp2350", "esp32p4", "esp32s3")
#: The MCUs esptool installs (the ROM's download mode, no debug probe).
ESP_MCUS = ("esp32p4", "esp32s3")

#: OpenOCD interface script and SWD transport for each probe. OpenOCD drives
#: an ST-Link through its high-level adapter, whose SWD is `hla_swd`.
PROBES = {
    "cmsis-dap": ("interface/cmsis-dap.cfg", "swd"),
    "stlink": ("interface/stlink.cfg", "hla_swd"),
}

# STM32F4 flash interface (RM0383 §3.8).
FLASH_OPTKEYR = 0x40023C08
FLASH_SR = 0x40023C0C
FLASH_OPTCR = 0x40023C14
OPT_KEYS = (0x08192A3B, 0x4C5D6E7F)
SR_BSY = 1 << 16
OPTCR_LOCK = 1 << 0
OPTCR_START = 1 << 1
#: The OPTCR fields OPTSTRT commits: nWRP, RDP, USER, BOR_LEV.
OPTCR_FIELDS = 0x0FFFFFEC
#: RDP level 0 (anything else would block this install, or lock the chip).
RDP_LEVEL_0 = 0xAA

#: No write protection; RDP 0; software watchdog, no reset on stop or standby;
#: BOR off. What the install starts from, so it can erase the bootloader's
#: sectors.
OPTCR_UNPROTECTED = 0x0FFFAAEC
#: WRP on sectors 0-2 (nWRP bits 0-2 clear); RDP 0; software watchdog, no
#: reset on stop or standby; BOR level 3 (BOR_LEV 00). The bootloader's
#: `INFO` reports these as option_bytes=0xaa0007.
OPTCR_INSTALLED = 0x0FF8AAE0

# STM32G4 flash interface (RM0440 §3.7).
G4_FLASH_KEYR = 0x40022008
G4_FLASH_OPTKEYR = 0x4002200C
G4_FLASH_SR = 0x40022010
G4_FLASH_CR = 0x40022014
G4_FLASH_OPTR = 0x40022020
G4_FLASH_WRP1AR = 0x4002202C
G4_FLASH_KEYS = (0x45670123, 0xCDEF89AB)
G4_CR_OPTSTRT = 1 << 17
G4_CR_OPTLOCK = 1 << 30
G4_CR_LOCK = 1 << 31
#: Checkable OPTR fields: RDP (0xAA), BOR_LEV (bits 10:8), IWDG_SW (bit 16), DBANK (bit 22).
G4_OPTR_CHECK_MASK = 0x004107FF
#: Factory defaults: RDP 0, BOR_LEV 0, IWDG_SW=1, DBANK=1.
G4_OPTR_UNPROTECTED = 0xFFEFF8AA
#: Installed: RDP 0, BOR_LEV 3 (bits 10:8 = 0b011, ~2.5 V), IWDG_SW=1, DBANK=1.
G4_OPTR_INSTALLED = 0xFFEFFBAA
#: WRP1AR disabled (STRT=0x7F > END=0x00).
G4_WRP1AR_UNPROTECTED = 0x0000007F
#: WRP1AR protecting pages 0..23 (48 KB bootloader: STRT=0, END=23).
G4_WRP1AR_INSTALLED = (23 << 16) | 0
G4_WRP1AR_MASK = 0x007F007F
#: Unlike the F4, the G4 goes on with its old option bytes until a power-on reset or this. It also
#: resets the chip, so halt it again.
G4_LOAD_OPTIONS = ("stm32l4x option_load 0", "reset halt")


def program_options(value: int, *, wait_proc: str = "embr_wait_flash") -> list[str]:
    """OpenOCD commands that commit @p value's option fields, wait, and lock."""
    return [
        f"mww 0x{FLASH_OPTKEYR:08X} 0x{OPT_KEYS[0]:08X}",
        f"mww 0x{FLASH_OPTKEYR:08X} 0x{OPT_KEYS[1]:08X}",
        f"mww 0x{FLASH_OPTCR:08X} 0x{value:08X}",
        f"mww 0x{FLASH_OPTCR:08X} 0x{value | OPTCR_START:08X}",
        wait_proc,
        f"mww 0x{FLASH_OPTCR:08X} 0x{value | OPTCR_LOCK:08X}",
    ]


def program_g4_options(
    optr: int,
    wrp1ar: int,
    *,
    wait_proc: str = "embr_wait_flash",
) -> list[str]:
    """OpenOCD commands that commit STM32G4 OPTR and WRP1AR, wait, lock, and make them take effect."""
    return [
        f"mww 0x{G4_FLASH_KEYR:08X} 0x{G4_FLASH_KEYS[0]:08X}",
        f"mww 0x{G4_FLASH_KEYR:08X} 0x{G4_FLASH_KEYS[1]:08X}",
        f"mww 0x{G4_FLASH_OPTKEYR:08X} 0x{OPT_KEYS[0]:08X}",
        f"mww 0x{G4_FLASH_OPTKEYR:08X} 0x{OPT_KEYS[1]:08X}",
        f"mww 0x{G4_FLASH_OPTR:08X} 0x{optr:08X}",
        f"mww 0x{G4_FLASH_WRP1AR:08X} 0x{wrp1ar:08X}",
        f"mww 0x{G4_FLASH_CR:08X} 0x{G4_CR_OPTSTRT:08X}",
        wait_proc,
        f"mww 0x{G4_FLASH_CR:08X} 0x{G4_CR_OPTLOCK | G4_CR_LOCK:08X}",
        *G4_LOAD_OPTIONS,
    ]


def openocd_g4_script(
    image: Path,
    speed_khz: int,
    *,
    optr_unprotected: int = G4_OPTR_UNPROTECTED,
    optr_installed: int = G4_OPTR_INSTALLED,
    wrp1ar_unprotected: int = G4_WRP1AR_UNPROTECTED,
    wrp1ar_installed: int = G4_WRP1AR_INSTALLED,
    proc_prefix: str = "embr",
    device_label: str = "device",
) -> str:
    """The Tcl the install runs on STM32G4 once OpenOCD has the probe and target."""
    path = image.resolve().as_posix()
    wait_proc = f"{proc_prefix}_wait_flash"
    check_proc = f"{proc_prefix}_check_options"
    lines = [
        f"adapter speed {speed_khz}",
        f"proc {wait_proc} {{}} {{",
        "    for {set i 0} {$i < 500} {incr i} {",
        f"        if {{([mrw 0x{G4_FLASH_SR:08X}] & 0x{SR_BSY:X}) == 0}} {{ return }}",
        "        sleep 10",
        "    }",
        '    echo "The flash stayed busy"; shutdown error',
        "}",
        f"proc {check_proc} {{want_optr want_wrp what}} {{",
        f"    set got_optr [expr {{[mrw 0x{G4_FLASH_OPTR:08X}] & 0x{G4_OPTR_CHECK_MASK:08X}}}]",
        f"    set got_wrp [expr {{[mrw 0x{G4_FLASH_WRP1AR:08X}] & 0x{G4_WRP1AR_MASK:08X}}}]",
        "    if {$got_optr != $want_optr || $got_wrp != $want_wrp} {",
        '        echo [format "Option bytes %s: OPTR=0x%08X (want 0x%08X) WRP1AR=0x%08X (want 0x%08X)" $what $got_optr $want_optr $got_wrp $want_wrp]',
        "        shutdown error",
        "    }",
        "}",
        "init",
        "reset halt",
        f"if {{([mrw 0x{G4_FLASH_OPTR:08X}] & 0xFF) != 0x{RDP_LEVEL_0:02X}}} {{",
        '    echo "This chip has read protection (RDP not level 0): not installing"',
        "    shutdown error",
        "}",
        'echo "Removing write protection"',
        *program_g4_options(optr_unprotected, wrp1ar_unprotected, wait_proc=wait_proc),
        f"{check_proc} 0x{optr_unprotected & G4_OPTR_CHECK_MASK:08X} 0x{wrp1ar_unprotected & G4_WRP1AR_MASK:08X} unprotected",
        "flash probe 0",
        'echo "Erasing and writing the full image"',
        "stm32l4x mass_erase 0",
        f"program {{{path}}} verify",
        'echo "Setting the option bytes: WRP 0-23, BOR 3, RDP 0, DBANK, software watchdog"',
        "reset halt",
        *program_g4_options(optr_installed, wrp1ar_installed, wait_proc=wait_proc),
        f"{check_proc} 0x{optr_installed & G4_OPTR_CHECK_MASK:08X} 0x{wrp1ar_installed & G4_WRP1AR_MASK:08X} installed",
        f'echo "Installed. Starting the {device_label}."',
        "reset run",
        "shutdown",
    ]
    return "\n".join(lines) + "\n"


def openocd_script(
    image: Path,
    speed_khz: int,
    *,
    optcr_unprotected: int = OPTCR_UNPROTECTED,
    optcr_installed: int = OPTCR_INSTALLED,
    proc_prefix: str = "embr",
    device_label: str = "device",
) -> str:
    """The Tcl the install runs once OpenOCD has the probe and the target."""
    path = image.resolve().as_posix()
    wait_proc = f"{proc_prefix}_wait_flash"
    check_proc = f"{proc_prefix}_check_options"
    lines = [
        f"adapter speed {speed_khz}",
        f"proc {wait_proc} {{}} {{",
        "    for {set i 0} {$i < 500} {incr i} {",
        f"        if {{([mrw 0x{FLASH_SR:08X}] & 0x{SR_BSY:X}) == 0}} {{ return }}",
        "        sleep 10",
        "    }",
        '    echo "The flash stayed busy"; shutdown error',
        "}",
        f"proc {check_proc} {{want what}} {{",
        f"    set got [expr {{[mrw 0x{FLASH_OPTCR:08X}] & 0x{OPTCR_FIELDS:08X}}}]",
        "    if {$got != $want} {",
        '        echo [format "Option bytes %s: OPTCR fields 0x%08X, expected 0x%08X" $what $got $want]',
        "        shutdown error",
        "    }",
        "}",
        "init",
        "reset halt",
        # Never touch a chip with read protection: changing RDP from level 1
        # erases it, and level 2 is permanent.
        f"if {{(([mrw 0x{FLASH_OPTCR:08X}] >> 8) & 0xFF) != 0x{RDP_LEVEL_0:02X}}} {{",
        '    echo "This chip has read protection (RDP not level 0): not installing"',
        "    shutdown error",
        "}",
        'echo "Removing write protection"',
        *program_options(optcr_unprotected, wait_proc=wait_proc),
        f"{check_proc} 0x{optcr_unprotected & OPTCR_FIELDS:08X} unprotected",
        "flash probe 0",
        'echo "Erasing and writing the full image"',
        "stm32f2x mass_erase 0",
        f"program {{{path}}} verify",
        'echo "Setting the option bytes: WRP 0-2, BOR 3, RDP 0, software watchdog"',
        "reset halt",
        *program_options(optcr_installed, wait_proc=wait_proc),
        f"{check_proc} 0x{optcr_installed & OPTCR_FIELDS:08X} installed",
        f'echo "Installed. Starting the {device_label}."',
        "reset run",
        "shutdown",
    ]
    return "\n".join(lines) + "\n"


def openocd_command(
    openocd: str,
    probe: str,
    script: Path,
    *,
    target_cfg: str = "target/stm32f4x.cfg",
) -> list[str]:
    interface, transport = PROBES[probe]
    return [
        openocd,
        "-f",
        interface,
        "-c",
        f"transport select {transport}",
        "-f",
        target_cfg,
        "-f",
        str(script),
    ]


def target_cfg_for_mcu(mcu: str, default_cfg: str = "target/stm32f4x.cfg") -> str:
    """Return the OpenOCD target config path for @p mcu."""
    if mcu == "stm32g4":
        return "target/stm32g4x.cfg"
    if mcu == "rp2350":
        return "target/rp2350.cfg"
    return default_cfg


def openocd_rp2350_script(
    image: Path,
    speed_khz: int,
    *,
    device_label: str = "device",
) -> str:
    """OpenOCD Tcl script for flashing an RP2350 full image over SWD."""
    path = image.resolve().as_posix()
    lines = [
        f"adapter speed {speed_khz}",
        "init",
        "reset halt",
        'echo "Programming RP2350 QSPI flash"',
        f"program {{{path}}} verify",
        f'echo "Installed. Starting the {device_label}."',
        "reset run",
        "shutdown",
    ]
    return "\n".join(lines) + "\n"


def picotool_command(picotool: str, image: Path) -> list[str]:
    """Return the `picotool` command line for loading @p image over BOOTSEL USB."""
    return [picotool, "load", "-u", "-v", "-x", str(image)]


def esptool_command(esptool: list[str], mcu: str, port: str | None, image: Path) -> list[str]:
    """Return the esptool command line writing raw @p image from offset 0."""
    command = [*esptool, "--chip", mcu]
    if port:
        command += ["--port", port]
    return command + ["write_flash", "--flash_size", "keep", "0x0", str(image)]


def _find_esptool(explicit: str | None) -> list[str] | None:
    """esptool: @p explicit, esptool.py / esptool on PATH, or the module."""
    if explicit:
        return [explicit]
    for name in ("esptool.py", "esptool"):
        found = shutil.which(name)
        if found:
            return [found]
    try:
        import esptool  # noqa: F401  (only probing that it's installed)
    except ImportError:
        return None
    return [sys.executable, "-m", "esptool"]


def main(
    argv: list[str] | None = None,
    *,
    description: str | None = None,
    image_help: str = "the full flash image (.hex, .uf2/.elf on RP2350, .bin on ESP32)",
    device_label: str = "device",
    proc_prefix: str = "embr",
    temp_prefix: str = "embr-install-",
    target_cfg: str = "target/stm32f4x.cfg",
    default_mcu: str = "stm32f4",
) -> int:
    parser = argparse.ArgumentParser(description=description or __doc__.splitlines()[0])
    parser.add_argument("--image", required=True, help=image_help)
    parser.add_argument("--mcu", choices=MCUS, default=default_mcu, help="Target MCU family")
    parser.add_argument("--probe", choices=sorted(PROBES), default="cmsis-dap")
    parser.add_argument("--openocd", default=None, help="OpenOCD (default: the one on PATH)")
    parser.add_argument("--picotool", default=None, help="picotool for RP2350 .uf2/.elf (default: PATH)")
    parser.add_argument("--speed", type=int, default=1000, help="SWD clock in kHz")
    parser.add_argument("--esptool", default=None, help="esptool for ESP32 (default: PATH, or python -m esptool)")
    parser.add_argument("--port", default=None, help="ESP32 serial port (default: esptool's auto-detection)")
    parser.add_argument("--dry-run", action="store_true", help="print what would run, and stop")
    args = parser.parse_args(argv)

    image = Path(args.image)
    suffix = image.suffix.lower()
    if args.mcu in ESP_MCUS:
        if not image.is_file() or suffix != ".bin":
            print(f"install_bootloader: not a .bin file: {image}", file=sys.stderr)
            return 2
        esptool = _find_esptool(args.esptool)
        cmd = esptool_command(esptool or ["esptool.py"], args.mcu, args.port, image)
        if args.dry_run:
            print(" ".join(cmd))
            return 0
        if esptool is None:
            print(
                "install_bootloader: esptool not found (pip install esptool, or the one in "
                "ESP-IDF's environment; or --esptool PATH)",
                file=sys.stderr,
            )
            return 2
        print(f"Installing {image.name} with esptool (download mode). Don't unplug the {device_label}.", flush=True)
        if subprocess.run(cmd).returncode != 0:
            print(
                "install_bootloader: esptool failed; nothing is lost: put the "
                f"{device_label} in download mode and run it again.",
                file=sys.stderr,
            )
            return 1
        print(f"Done: the {device_label} runs the bootloader, which starts the app. Updates now go over USB.")
        return 0
    if args.mcu == "rp2350":
        if not image.is_file() or suffix not in (".uf2", ".elf", ".hex"):
            print(f"install_bootloader: not a .uf2/.elf/.hex file: {image}", file=sys.stderr)
            return 2
        if suffix in (".uf2", ".elf"):
            pt = args.picotool or shutil.which("picotool") or "picotool"
            cmd = picotool_command(pt, image)
            if args.dry_run:
                print(" ".join(cmd))
                return 0
            if not (args.picotool or shutil.which("picotool")):
                print(
                    "install_bootloader: picotool not found (macOS: brew install picotool; "
                    "or --picotool PATH)",
                    file=sys.stderr,
                )
                return 2
            print(f"Installing {image.name} with picotool (BOOTSEL). Don't unplug the {device_label}.", flush=True)
            result = subprocess.run(cmd)
            if result.returncode != 0:
                print("install_bootloader: picotool failed.", file=sys.stderr)
                return 1
            print(f"Done: the {device_label} runs the bootloader, which starts the app.")
            return 0
        script_text = openocd_rp2350_script(image, args.speed, device_label=device_label)
    else:
        if not image.is_file() or suffix != ".hex":
            print(f"install_bootloader: not a .hex file: {image}", file=sys.stderr)
            return 2
        if args.mcu == "stm32g4":
            script_text = openocd_g4_script(
                image,
                args.speed,
                proc_prefix=proc_prefix,
                device_label=device_label,
            )
        else:
            script_text = openocd_script(
                image,
                args.speed,
                proc_prefix=proc_prefix,
                device_label=device_label,
            )
    resolved_cfg = target_cfg_for_mcu(args.mcu, target_cfg)
    openocd = args.openocd or shutil.which("openocd") or "openocd"
    with tempfile.TemporaryDirectory(prefix=temp_prefix) as work:
        script = Path(work) / "install.tcl"
        script.write_text(script_text, encoding="utf-8")
        command = openocd_command(openocd, args.probe, script, target_cfg=resolved_cfg)
        if args.dry_run:
            print(" ".join(command))
            print(script_text, end="")
            return 0
        if not (args.openocd or shutil.which("openocd")):
            print(
                "install_bootloader: OpenOCD not found (macOS: brew install open-ocd; "
                "Linux: sudo apt install openocd; or --openocd PATH)",
                file=sys.stderr,
            )
            return 2
        print(f"Installing {image.name} with a {args.probe} probe. Don't unplug the {device_label}.", flush=True)
        result = subprocess.run(command)
    if result.returncode != 0:
        print(
            "install_bootloader: OpenOCD failed; nothing is lost: run it again "
            f"(the {device_label} stays recoverable over SWD).",
            file=sys.stderr,
        )
        return 1
    print(f"Done: the {device_label} runs the bootloader, which starts the app. Updates now go over USB.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
