#!/usr/bin/env python3
"""Installs an Embr Boot full image over SWD with OpenOCD, and sets the
STM32F4 option bytes the bootloader expects (docs/design/embr_boot_design.md):

  - WRP on sectors 0-2, so nothing but a debugger rewrites the bootloader
  - BOR level 3 (about 2.7 V), so flash isn't written on a sagging supply
  - RDP level 0, so the device can always be recovered over SWD
  - the software watchdog, so the watchdog starts only when the bootloader
    starts it

  python3 -m embr.boot.install_bootloader --image full.hex
  python3 -m embr.boot.install_bootloader --image full.hex --probe stlink
  python3 -m embr.boot.install_bootloader --image full.hex --dry-run
"""

from __future__ import annotations

import argparse
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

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


def main(
    argv: list[str] | None = None,
    *,
    description: str | None = None,
    image_help: str = "the full flash image (.hex)",
    device_label: str = "device",
    proc_prefix: str = "embr",
    temp_prefix: str = "embr-install-",
    target_cfg: str = "target/stm32f4x.cfg",
) -> int:
    parser = argparse.ArgumentParser(description=description or __doc__.splitlines()[0])
    parser.add_argument("--image", required=True, help=image_help)
    parser.add_argument("--probe", choices=sorted(PROBES), default="cmsis-dap")
    parser.add_argument("--openocd", default=None, help="OpenOCD (default: the one on PATH)")
    parser.add_argument("--speed", type=int, default=1000, help="SWD clock in kHz")
    parser.add_argument("--dry-run", action="store_true", help="print what would run, and stop")
    args = parser.parse_args(argv)

    image = Path(args.image)
    if not image.is_file() or image.suffix.lower() != ".hex":
        print(f"install_bootloader: not a .hex file: {image}", file=sys.stderr)
        return 2
    script_text = openocd_script(
        image,
        args.speed,
        proc_prefix=proc_prefix,
        device_label=device_label,
    )
    openocd = args.openocd or shutil.which("openocd") or "openocd"
    with tempfile.TemporaryDirectory(prefix=temp_prefix) as work:
        script = Path(work) / "install.tcl"
        script.write_text(script_text, encoding="utf-8")
        command = openocd_command(openocd, args.probe, script, target_cfg=target_cfg)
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
        print(f"Installing {image.name} with a {args.probe} probe. Don't unplug the {device_label}.")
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
