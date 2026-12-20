"""Generate Renode register-behaviour scripts from ESP-IDF SoC register headers.

The ESP32-P4 twin backs most peripherals with storage-only ``EmbrEspRegs``
blocks. ESP-IDF polls many "done/ready" status bits and expects some update
bits to self-clear. This tool reads the ``*_reg.h`` headers of an installed
ESP-IDF and emits monitor commands for those blocks:

* ``ForceBits`` for 1-bit ``*DONE``/``*_RDY``/``*_READY``/``*_STABLE``/
  ``*_EMPTY``/``*_CAL_END`` status fields;
* ``MirrorBit`` for ``*_FREEZE_DONE`` fields that follow ``*_FREEZE_EN``;
* ``ClearOnWrite`` for 1-bit ``*_UPDATE``/``*_UPD``/``*_LOAD`` fields.

Only register names, offsets and field positions are taken from the headers.

Usage::

    python3 -m embr.renode.esp_regs generate --idf <IDF_PATH> --out renode/boards/esp32p4_regs.resc
    python3 -m embr.renode.esp_regs lookup --idf <IDF_PATH> 0x500C2068
"""

from __future__ import annotations

import argparse
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path
from typing import Dict, List, Tuple

# Storage-backed register blocks of renode/boards/esp32p4_pico.repl:
# (peripheral name, base, size). Keep in step with the repl.
ESP32P4_BLOCKS: List[Tuple[str, int, int]] = [
    ("hpcputcp", 0x3FF00000, 0x20000),
    ("peri0", 0x50040000, 0x4A000),
    ("peri0e", 0x5008B000, 0x1000),
    ("spiflash", 0x5008C000, 0x2000),
    ("peri0b", 0x5008E000, 0x3000),
    ("peri0c", 0x50091100, 0x30F00),
    ("timg0", 0x500C2000, 0x1000),
    ("timg1", 0x500C3000, 0x1000),
    ("peri0d", 0x500C4000, 0x5000),
    ("peri1", 0x500CB000, 0x5000),
    ("peri1e", 0x500D1000, 0x2000),
    ("peri1f", 0x500D4000, 0x2000),
    ("peri1c", 0x500D7000, 0x9000),
    ("peri1d", 0x500E2100, 0x2F00),
    ("hpsys", 0x500E5000, 0x1000),
    ("hpclkrst", 0x500E6000, 0x1000),
    ("peri1b", 0x500E7000, 0x21000),
    ("lpaon", 0x50110000, 0x20000),
]

ESP32P4_SOC_SUBDIR = "components/soc/esp32p4/register/hw_ver3/soc"

Field = Tuple[int, int]  # (shift, width)
Register = Dict[str, object]

_STATUS = re.compile(r"(DONE|_RDY|_READY|_STABLE|_EMPTY|_CAL_END)(_INT_RAW)?$")
_INT_SKIP = re.compile(r"(_INT_CLR|_INT_ENA|_INT_ST)")
_SELF_CLEAR = re.compile(r"(_UPDATE|_UPD|_LOAD)$")


def soc_bases(soc_dir: Path) -> Dict[str, int]:
    """Evaluate every ``DR_REG_*_BASE`` macro of ``reg_base.h`` with the host C compiler.
    """
    hdr = soc_dir / "reg_base.h"
    names = re.findall(r"#define (DR_REG_\w+_BASE)\b", hdr.read_text())
    body = "".join(f'printf("{n} 0x%08x\\n", (unsigned)({n}));\n' for n in names)
    src = f'#include <stdio.h>\n#include "{hdr}"\nint main(void) {{\n{body}return 0;\n}}\n'
    with tempfile.TemporaryDirectory() as tmp:
        c_file = Path(tmp) / "bases.c"
        exe = Path(tmp) / "bases"
        c_file.write_text(src)
        subprocess.run(["cc", "-w", "-o", str(exe), str(c_file)], check=True)
        out = subprocess.run([str(exe)], capture_output=True, text=True, check=True).stdout
    return {line.split()[0]: int(line.split()[1], 16) for line in out.splitlines()}


def _indexed_bases(b: Dict[str, int]) -> Dict[str, List[int]]:
    def pick(*names: str) -> List[int]:
        return [b[n] for n in names if n in b]

    return {
        "TIMG": pick("DR_REG_TIMG0_BASE", "DR_REG_TIMG1_BASE"),
        "UART": [b["DR_REG_UART0_BASE"] + i * 0x1000 for i in range(5)] if "DR_REG_UART0_BASE" in b else [],
        "SPI": pick("DR_REG_SPI2_BASE", "DR_REG_SPI3_BASE"),
        "I2C": pick("DR_REG_I2C0_BASE", "DR_REG_I2C1_BASE"),
        "I2S": pick("DR_REG_I2S0_BASE", "DR_REG_I2S1_BASE", "DR_REG_I2S2_BASE"),
        "MCPWM": pick("DR_REG_MCPWM0_BASE", "DR_REG_MCPWM1_BASE"),
        "TWAI": pick("DR_REG_TWAI0_BASE", "DR_REG_TWAI1_BASE", "DR_REG_TWAI2_BASE"),
    }


def soc_registers(soc_dir: Path) -> Dict[int, Register]:
    """Map absolute register address to ``{"name", "file", "fields"}``.

    Handles both ``(DR_REG_X_BASE + off)`` and indexed ``(REG_X_BASE(i) + off)``
    register macros; an indexed register is expanded for every instance.
    """
    b = soc_bases(soc_dir)
    indexed = _indexed_bases(b)
    reg_re = re.compile(r"#define (\w+_REG)\s+\((\w+)\s*\+\s*(0x[0-9a-fA-F]+)\)")
    idx_re = re.compile(r"#define (\w+_REG)\(i\)\s+\(REG_(\w+)_BASE\(i\)\s*\+\s*(0x[0-9a-fA-F]+)\)")
    mask_re = re.compile(r"#define (\w+)_V\s+(0x[0-9a-fA-F]+)")
    shift_re = re.compile(r"#define (\w+)_S\s+(\d+)")
    regs: Dict[int, Register] = {}
    for path in sorted(soc_dir.glob("*_reg.h")):
        current: List[int] = []
        widths: Dict[str, int] = {}
        for line in path.read_text(errors="replace").splitlines():
            m = idx_re.match(line)
            if m and indexed.get(m.group(2)):
                current = [base + int(m.group(3), 16) for base in indexed[m.group(2)]]
                for addr in current:
                    regs.setdefault(addr, {"name": m.group(1), "file": path.name, "fields": {}})
                continue
            m = reg_re.match(line)
            if m and m.group(2) in b:
                current = [b[m.group(2)] + int(m.group(3), 16)]
                regs.setdefault(current[0], {"name": m.group(1), "file": path.name, "fields": {}})
                continue
            if not current:
                continue
            m = mask_re.match(line)
            if m:
                widths[m.group(1)] = bin(int(m.group(2), 16)).count("1")
                continue
            m = shift_re.match(line)
            if m and m.group(1) in widths:
                for addr in current:
                    regs[addr]["fields"][m.group(1)] = (int(m.group(2)), widths[m.group(1)])  # type: ignore[index]
    return regs


def behaviour_lines(regs: Dict[int, Register], blocks: List[Tuple[str, int, int]]) -> List[str]:
    """Return the monitor commands for every register inside ``blocks``.
    """
    lines: List[str] = []
    for addr, reg in sorted(regs.items()):
        name = str(reg["name"])
        block = next(((n, base) for n, base, size in blocks if base <= addr < base + size), None)
        if block is None:
            continue
        bname, base = block
        fields: Dict[str, Field] = reg["fields"]  # type: ignore[assignment]
        off = addr - base
        if _INT_SKIP.search(name):
            continue
        self_clear = 0
        for fname, (shift, width) in fields.items():
            if width == 1 and _SELF_CLEAR.search(fname):
                self_clear |= 1 << shift
        if self_clear:
            lines.append(f"{bname} ClearOnWrite 0x{off:X} 0x{self_clear:X}   # {name}")
        force = 0
        mirrors: List[Tuple[int, int]] = []
        for fname, (shift, width) in fields.items():
            if width != 1 or not _STATUS.search(fname) or _INT_SKIP.search(fname):
                continue
            enable = re.sub(r"_DONE$", "_EN", fname)
            if "FREEZE" in fname and enable in fields:
                mirrors.append((fields[enable][0], shift))
            else:
                force |= 1 << shift
        if force:
            lines.append(f"{bname} ForceBits 0x{off:X} 0x{force:X}   # {name}")
        for src, dst in mirrors:
            lines.append(f"{bname} MirrorBit 0x{off:X} {src} {dst}   # {name}")
    return lines


def _soc_dir(idf: str) -> Path:
    path = Path(idf).resolve() / ESP32P4_SOC_SUBDIR
    if not path.is_dir():
        raise SystemExit(f"error: {path} not found (needs ESP-IDF >= v5.4.5 hw_ver3 headers)")
    return path


def main(argv: List[str] | None = None) -> int:
    """Command-line entry point.
    """
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    sub = parser.add_subparsers(dest="cmd", required=True)
    gen = sub.add_parser("generate", help="write the ESP32-P4 register behaviour script")
    gen.add_argument("--idf", default=os.environ.get("IDF_PATH", ""), help="ESP-IDF root")
    gen.add_argument("--out", required=True, help="output .resc path")
    look = sub.add_parser("lookup", help="print register names and fields for addresses")
    look.add_argument("--idf", default=os.environ.get("IDF_PATH", ""), help="ESP-IDF root")
    look.add_argument("addr", nargs="+")
    args = parser.parse_args(argv)
    regs = soc_registers(_soc_dir(args.idf))
    if args.cmd == "generate":
        lines = behaviour_lines(regs, ESP32P4_BLOCKS)
        header = [
            "#",
            "# esp32p4_regs.resc - GENERATED by `python3 -m embr.renode.esp_regs generate`",
            "# from ESP-IDF hw_ver3 register headers. Do not edit by hand.",
            "#",
        ]
        Path(args.out).write_text("\n".join(header + lines) + "\n")
        print(f"{len(regs)} registers, {len(lines)} behaviour lines -> {args.out}")
        return 0
    for text in args.addr:
        addr = int(text, 16)
        reg = regs.get(addr)
        if reg is None:
            near = max((a for a in regs if a <= addr), default=None)
            label = f"{regs[near]['name']} @0x{near:08x}" if near is not None else "-"
            print(f"0x{addr:08x} ? (nearest below: {label})")
            continue
        fields: Dict[str, Field] = reg["fields"]  # type: ignore[assignment]
        desc = ", ".join(f"{n}[{s}:{s + w - 1}]" for n, (s, w) in sorted(fields.items(), key=lambda x: x[1][0]))
        print(f"0x{addr:08x} {reg['name']} {reg['file']} | {desc}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
