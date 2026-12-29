"""The workbench's tools: finding the Arm toolchain, Renode, LLVM, Doxygen,
Graphviz, OpenOCD and Emscripten; installing portable copies of Renode,
OpenOCD and Emscripten into the repository; building CMake presets; and the
network and serial helpers recipes share.

A product builds a WorkbenchConfig (usually passed to WorkbenchApp, or installed
directly with set_config() / configure()) for its repository and pinned versions.
Standard library only (Python 3.10+).
"""

from __future__ import annotations

import glob
import hashlib
import os
import platform
import re
import shutil
import socket
import subprocess
import sys
import tarfile
import tempfile
import threading
import time
import urllib.request
import zipfile
from dataclasses import dataclass
from pathlib import Path
from typing import Optional

from embr.workbench.config import (
    DEFAULT_EMSDK_VERSION,
    DEFAULT_ESPIDF_VERSION,
    DEFAULT_OPENOCD_VERSION,
    DEFAULT_RENODE_VERSION,
    DEFAULT_RISCV_GCC_VERSION,
    WorkbenchConfig,
)
from embr.workbench.tui import c_bold, c_cyan, c_dim, c_green, c_red, c_yellow

IS_MACOS = sys.platform == "darwin"
IS_LINUX = sys.platform.startswith("linux")
IS_WINDOWS = os.name == "nt"
ARCH = platform.machine().lower()

# Set by set_config() / configure(): the product's repository and the versions it pins.
_CONFIG = WorkbenchConfig(repo_root=Path.cwd())
REPO_ROOT = _CONFIG.repo_root
RENODE_VERSION = DEFAULT_RENODE_VERSION
OPENOCD_VERSION = DEFAULT_OPENOCD_VERSION
EMSDK_VERSION = DEFAULT_EMSDK_VERSION
RISCV_GCC_VERSION = DEFAULT_RISCV_GCC_VERSION
ESPIDF_VERSION = DEFAULT_ESPIDF_VERSION
RENODE_PORTABLE_DIR = _CONFIG.renode_portable_dir
OPENOCD_PORTABLE_DIR = _CONFIG.openocd_portable_dir
EMSDK_PORTABLE_DIR = _CONFIG.emsdk_portable_dir
TOOLS_DIR = _CONFIG.tools_dir
RISCV_GCC_PORTABLE_DIR = _CONFIG.riscv_gcc_portable_dir
PICOTOOL_PORTABLE_DIR = _CONFIG.picotool_portable_dir
ESPIDF_PORTABLE_DIR = _CONFIG.espidf_portable_dir


def set_config(config: WorkbenchConfig) -> None:
    """Bind the active `WorkbenchConfig` used by tool discovery and installers."""
    global _CONFIG, REPO_ROOT, RENODE_VERSION, OPENOCD_VERSION, EMSDK_VERSION
    global RISCV_GCC_VERSION, ESPIDF_VERSION
    global RENODE_PORTABLE_DIR, OPENOCD_PORTABLE_DIR, EMSDK_PORTABLE_DIR
    global TOOLS_DIR, RISCV_GCC_PORTABLE_DIR, PICOTOOL_PORTABLE_DIR, ESPIDF_PORTABLE_DIR
    _CONFIG = config
    REPO_ROOT = config.repo_root
    RENODE_VERSION = config.renode_version
    OPENOCD_VERSION = config.openocd_version
    EMSDK_VERSION = config.emsdk_version
    RISCV_GCC_VERSION = config.riscv_gcc_version
    ESPIDF_VERSION = config.espidf_version
    RENODE_PORTABLE_DIR = config.renode_portable_dir
    OPENOCD_PORTABLE_DIR = config.openocd_portable_dir
    EMSDK_PORTABLE_DIR = config.emsdk_portable_dir
    TOOLS_DIR = config.tools_dir
    RISCV_GCC_PORTABLE_DIR = config.riscv_gcc_portable_dir
    PICOTOOL_PORTABLE_DIR = config.picotool_portable_dir
    ESPIDF_PORTABLE_DIR = config.espidf_portable_dir


def current_config() -> WorkbenchConfig:
    """Return the active `WorkbenchConfig`."""
    return _CONFIG


def configure(
    repo_root: Path,
    renode_version: str = RENODE_VERSION,
    openocd_version: str = OPENOCD_VERSION,
    emsdk_version: str = EMSDK_VERSION,
) -> None:
    """Point the tools at a repository: its build/ tree and its portable installs."""
    set_config(
        WorkbenchConfig(
            repo_root=Path(repo_root),
            renode_version=renode_version,
            openocd_version=openocd_version,
            emsdk_version=emsdk_version,
        )
    )


def find_windows_sdk_lib() -> Optional[Path]:
    """Return the Windows SDK's x64 kernel32.lib (required by MSVC links), or None."""
    kits = Path(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)")) / "Windows Kits" / "10" / "Lib"
    libs = sorted(kits.glob("*/um/x64/kernel32.lib")) if kits.is_dir() else []
    return libs[-1] if libs else None


@dataclass
class PrereqStatus:
    key: str
    name: str
    category: str  # "core", "firmware", "emulation", "optional"
    found: bool
    path: str = ""
    version: str = ""
    note: str = ""


def cmd_version(cmd: list[str], env: Optional[dict[str, str]] = None) -> str:
    try:
        res = subprocess.run(
            cmd,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            timeout=5,
            env=env,
        )
        for line in res.stdout.splitlines():
            line = line.strip()
            if line and ":INFO:" not in line:  # emcc's first run talks about its cache
                return line[:72]
    except Exception:
        pass
    return ""


def find_brew_prefix() -> Optional[str]:
    if not IS_MACOS:
        return None
    for candidate in ("/opt/homebrew", "/usr/local"):
        if (Path(candidate) / "bin" / "brew").exists():
            return candidate
    brew = shutil.which("brew")
    if brew:
        try:
            return subprocess.check_output([brew, "--prefix"], text=True, timeout=5).strip()
        except Exception:
            pass
    return None


def find_arm_toolchain() -> tuple[Optional[str], Optional[str]]:
    gcc = shutil.which("arm-none-eabi-gcc")
    if gcc:
        p = Path(gcc).resolve()
        root = str(p.parent.parent) if p.parent.name == "bin" else None
        return str(p), root

    search_globs: list[str] = []
    if IS_MACOS:
        search_globs += [
            "/Applications/ArmGNUToolchain/*/arm-none-eabi/bin/arm-none-eabi-gcc",
            "/opt/homebrew/bin/arm-none-eabi-gcc",
            "/usr/local/bin/arm-none-eabi-gcc",
        ]
    elif IS_WINDOWS:
        search_globs += [
            r"C:\Program Files (x86)\Arm GNU Toolchain *\*\bin\arm-none-eabi-gcc.exe",
            r"C:\Program Files\Arm GNU Toolchain *\*\bin\arm-none-eabi-gcc.exe",
            r"C:\Program Files (x86)\Arm GNU Toolchain *\bin\arm-none-eabi-gcc.exe",
            r"C:\Program Files\Arm GNU Toolchain *\bin\arm-none-eabi-gcc.exe",
            r"C:\Program Files (x86)\GNU Arm Embedded Toolchain\*\bin\arm-none-eabi-gcc.exe",
        ]
    else:
        search_globs += [
            "/usr/bin/arm-none-eabi-gcc",
            "/opt/arm-gnu-toolchain*/bin/arm-none-eabi-gcc",
        ]

    for pattern in search_globs:
        matches = sorted(glob.glob(pattern), reverse=True)
        if matches:
            p = Path(matches[0])
            root = str(p.parent.parent) if p.parent.name == "bin" else None
            return str(p), root

    # Also check toolchains already fetched by CMake FetchContent under build/.
    exe_name = "arm-none-eabi-gcc.exe" if IS_WINDOWS else "arm-none-eabi-gcc"
    for fetched in sorted(
        glob.glob(str(REPO_ROOT / "build" / "firmware-*" / "_deps" / "arm_gnu_toolchain-src" / "bin" / exe_name)),
        reverse=True,
    ):
        p = Path(fetched)
        return str(p), str(p.parent.parent)
    return None, None


def find_riscv_toolchain(search_path: Optional[str] = None) -> tuple[Optional[str], Optional[str]]:
    """Locate riscv32-unknown-elf-gcc or riscv-none-elf-gcc (repo-local .tools/, PATH, or FetchContent)."""
    exe_names = (
        ("riscv32-unknown-elf-gcc.exe", "riscv-none-elf-gcc.exe")
        if IS_WINDOWS
        else ("riscv32-unknown-elf-gcc", "riscv-none-elf-gcc")
    )
    explicit = os.environ.get("EMBR_RISCV_TOOLCHAIN_PATH")
    if explicit:
        for exe in exe_names:
            cand = Path(explicit) / "bin" / exe
            if cand.is_file():
                return str(cand), str(Path(explicit))

    for exe in exe_names:
        local_cand = RISCV_GCC_PORTABLE_DIR / "bin" / exe
        if local_cand.is_file():
            return str(local_cand), str(RISCV_GCC_PORTABLE_DIR)

    for exe in ("riscv32-unknown-elf-gcc", "riscv-none-elf-gcc"):
        gcc = shutil.which(exe, path=search_path)
        if gcc:
            p = Path(gcc).resolve()
            root = str(p.parent.parent) if p.parent.name == "bin" else None
            return str(p), root

    search_globs: list[str] = []
    if IS_MACOS:
        search_globs += [
            "/opt/homebrew/bin/riscv*-elf-gcc",
            "/usr/local/bin/riscv*-elf-gcc",
            "/Applications/xpack-riscv-none-elf-gcc*/bin/riscv-none-elf-gcc",
        ]
    elif IS_WINDOWS:
        search_globs += [
            r"C:\xpack-riscv-none-elf-gcc*\bin\riscv-none-elf-gcc.exe",
            r"C:\Program Files\xpack-riscv-none-elf-gcc*\bin\riscv-none-elf-gcc.exe",
        ]
    else:
        search_globs += [
            "/opt/xpack-riscv-none-elf-gcc*/bin/riscv-none-elf-gcc",
            "/opt/riscv*/bin/riscv*-elf-gcc",
        ]
    for pattern in search_globs:
        matches = sorted(glob.glob(pattern), reverse=True)
        if matches:
            p = Path(matches[0])
            root = str(p.parent.parent) if p.parent.name == "bin" else None
            return str(p), root

    for exe in exe_names:
        for fetched in sorted(
            glob.glob(str(REPO_ROOT / "build" / "firmware-*" / "_deps" / "xpack_riscv_gcc-src" / "bin" / exe)),
            reverse=True,
        ):
            p = Path(fetched)
            return str(p), str(p.parent.parent)
    return None, None


def find_picotool(search_path: Optional[str] = None) -> Optional[str]:
    """Locate picotool in repo-local .tools/picotool/, PATH, Homebrew, or FetchContent build/."""
    exe = "picotool.exe" if IS_WINDOWS else "picotool"
    for cand in (
        PICOTOOL_PORTABLE_DIR / exe,
        PICOTOOL_PORTABLE_DIR / "bin" / exe,
    ):
        if cand.is_file():
            return str(cand)
    p = shutil.which("picotool", path=search_path)
    if p:
        return p
    if IS_MACOS:
        for cand in (Path(f"/opt/homebrew/bin/{exe}"), Path(f"/usr/local/bin/{exe}")):
            if cand.is_file():
                return str(cand)
    for fetched in sorted(
        glob.glob(str(REPO_ROOT / "build" / "firmware-*" / "_deps" / "picotool-build" / exe)),
        reverse=True,
    ):
        if Path(fetched).is_file():
            return fetched
    return None


def find_espidf() -> tuple[Optional[Path], Optional[Path]]:
    """Locate repo-local .espidf/esp-idf or $IDF_PATH, returning (idf_path, tools_path)."""
    idf_candidates: list[Path] = [ESPIDF_PORTABLE_DIR / "esp-idf"]
    env_idf = os.environ.get("IDF_PATH")
    if env_idf:
        idf_candidates.append(Path(env_idf))

    resolved_idf: Optional[Path] = None
    for cand in idf_candidates:
        if (cand / "tools" / "idf.py").is_file() or (cand / "export.sh").is_file():
            resolved_idf = cand
            break

    tools_candidates: list[Path] = [ESPIDF_PORTABLE_DIR / "tools"]
    env_tools = os.environ.get("IDF_TOOLS_PATH")
    if env_tools:
        tools_candidates.append(Path(env_tools))
    resolved_tools: Optional[Path] = None
    for tcand in tools_candidates:
        if tcand.is_dir():
            resolved_tools = tcand
            break

    return resolved_idf, resolved_tools


def find_qemu_esp(search_path: Optional[str] = None) -> Optional[str]:
    """Locate Espressif qemu-system-xtensa in .espidf/tools/, .tools/, or PATH."""
    exe = "qemu-system-xtensa.exe" if IS_WINDOWS else "qemu-system-xtensa"
    _, tools_dir = find_espidf()
    search_roots: list[Path] = [ESPIDF_PORTABLE_DIR / "tools"]
    if tools_dir and tools_dir not in search_roots:
        search_roots.append(tools_dir)
    for root in search_roots:
        for pattern in (
            str(root / "tools" / "qemu-xtensa" / "*" / "qemu" / "bin" / exe),
            str(root / "tools" / "qemu-xtensa" / "*" / "bin" / exe),
        ):
            matches = sorted(glob.glob(pattern), reverse=True)
            if matches:
                return matches[0]
    for cand in (
        TOOLS_DIR / "qemu-esp" / "bin" / exe,
        TOOLS_DIR / "qemu-esp" / exe,
    ):
        if cand.is_file():
            return str(cand)
    return shutil.which("qemu-system-xtensa", path=search_path)


def find_renode() -> Optional[str]:
    candidates: list[Optional[str]] = [
        shutil.which("renode"),
        str(RENODE_PORTABLE_DIR / ("Renode.exe" if IS_WINDOWS else "renode")),
        str(RENODE_PORTABLE_DIR / "bin" / "Renode.exe") if IS_WINDOWS else None,
    ]
    if IS_MACOS:
        candidates += [
            "/opt/homebrew/bin/renode",
            "/usr/local/bin/renode",
            "/Applications/Renode.app/Contents/MacOS/renode",
        ]
    elif IS_WINDOWS:
        candidates += [r"C:\Program Files\Renode\bin\Renode.exe"]
    for c in candidates:
        if c and Path(c).is_file():
            return c
    return None


def find_llvm_tool(tool_name: str, search_path: Optional[str] = None) -> Optional[str]:
    """Locate a modern LLVM tool (clang-format / clang-tidy), preferring Homebrew LLVM on macOS.

    EMBR_CLANG_FORMAT / EMBR_CLANG_TIDY (the tool's name in capitals, dashes
    as underscores) name the exact binary to use instead, such as CI's
    pinned version from a Python virtual environment."""
    override = os.environ.get("EMBR_" + tool_name.upper().replace("-", "_"))
    if override:
        return override if Path(override).is_file() else None
    exe = f"{tool_name}.exe" if IS_WINDOWS else tool_name
    portable = TOOLS_DIR / "llvm" / "bin" / exe
    if portable.is_file():
        return str(portable)
    if IS_MACOS:
        for cand in (
            f"/opt/homebrew/opt/llvm/bin/{exe}",
            f"/usr/local/opt/llvm/bin/{exe}",
            f"/opt/homebrew/bin/{exe}",
            f"/usr/local/bin/{exe}",
        ):
            if Path(cand).is_file():
                return cand
    p = shutil.which(tool_name, path=search_path)
    if p:
        return p
    if IS_WINDOWS:
        local = os.environ.get("LOCALAPPDATA", "")
        prog_data = os.environ.get("ProgramData", "")
        candidates = [
            rf"C:\Program Files\LLVM\bin\{exe}",
            rf"C:\Program Files (x86)\LLVM\bin\{exe}",
        ]
        if local:
            candidates.append(str(Path(local) / "Programs/LLVM/bin" / exe))
        if prog_data:
            candidates.append(str(Path(prog_data) / "chocolatey/bin" / exe))
        for cand in candidates:
            if Path(cand).is_file():
                return cand
    return None


def version_tuple(text: str) -> tuple[int, ...]:
    """The first version number in @p text, as numbers; empty without one."""
    match = re.search(r"(\d+)\.(\d+)(?:\.(\d+))?", text)
    return tuple(int(part) for part in match.groups() if part is not None) if match else ()


def llvm_tool_problem(tool_name: str, path: Optional[str]) -> str:
    """What is wrong with the clang tool at @p path, or an empty string.

    A newer major version is fine; an older one can't read the style files."""
    needed = _CONFIG.clang_format_version if tool_name == "clang-format" else _CONFIG.clang_tidy_version
    if not path:
        return f"missing {tool_name}"
    version = version_tuple(cmd_version([path, "--version"]) if tool_name == "clang-format" else _tidy_version(path))
    if version and version[0] < version_tuple(needed)[0]:
        return f"{tool_name} {version[0]} is too old (need {version_tuple(needed)[0]})"
    return ""


def _tidy_version(path: str) -> str:
    """clang-tidy prints `LLVM (http...)` first and its version on the next line."""
    try:
        return subprocess.run([path, "--version"], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                              timeout=5).stdout.replace("http://llvm.org/", "")
    except (OSError, subprocess.SubprocessError):
        return ""


def doxygen_problem(path: Optional[str]) -> str:
    """What is wrong with the Doxygen at @p path, or an empty string."""
    if not path:
        return "missing doxygen"
    version = version_tuple(cmd_version([path, "--version"]))
    needed = version_tuple(_CONFIG.doxygen_version)
    if version and version[:2] < needed[:2]:
        return f"doxygen {'.'.join(map(str, version))} is too old (need {_CONFIG.doxygen_version})"
    return ""


def find_node(search_path: Optional[str] = None) -> Optional[str]:
    """Node on PATH, or the one emsdk brings if that is missing or older than `node_min_major`."""
    on_path = shutil.which("node", path=search_path)
    if on_path and node_is_recent(on_path):
        return on_path
    exe = "bin/node.exe" if IS_WINDOWS else "bin/node"
    roots = [Path(e) for e in [os.environ.get("EMSDK")] if e] + [EMSDK_PORTABLE_DIR]
    for root in roots:
        for cand in sorted((root / "node").glob(f"*/{exe}"), reverse=True):
            if node_is_recent(str(cand)):
                return str(cand)
    return on_path


def node_is_recent(path: str) -> bool:
    version = version_tuple(cmd_version([path, "--version"]))
    return bool(version) and version[0] >= _CONFIG.node_min_major


def find_doxygen(search_path: Optional[str] = None) -> Optional[str]:
    portable = TOOLS_DIR / "doxygen" / "bin" / ("doxygen.exe" if IS_WINDOWS else "doxygen")
    if portable.is_file():
        return str(portable)
    p = shutil.which("doxygen", path=search_path)
    if p:
        return p
    if IS_MACOS:
        for cand in ("/opt/homebrew/bin/doxygen", "/usr/local/bin/doxygen"):
            if Path(cand).is_file():
                return cand
    elif IS_WINDOWS:
        local = os.environ.get("LOCALAPPDATA", "")
        prog_data = os.environ.get("ProgramData", "")
        candidates = [
            r"C:\Program Files\doxygen\bin\doxygen.exe",
            r"C:\Program Files (x86)\doxygen\bin\doxygen.exe",
        ]
        if local:
            candidates.append(str(Path(local) / "Programs/doxygen/bin/doxygen.exe"))
        if prog_data:
            candidates.append(str(Path(prog_data) / "chocolatey/bin/doxygen.exe"))
        for cand in candidates:
            if Path(cand).is_file():
                return cand
    return None


def find_graphviz_dot(search_path: Optional[str] = None) -> Optional[str]:
    p = shutil.which("dot", path=search_path)
    if p:
        return p
    if IS_MACOS:
        for cand in ("/opt/homebrew/bin/dot", "/usr/local/bin/dot"):
            if Path(cand).is_file():
                return cand
    elif IS_WINDOWS:
        local = os.environ.get("LOCALAPPDATA", "")
        prog_data = os.environ.get("ProgramData", "")
        candidates = [
            r"C:\Program Files\Graphviz\bin\dot.exe",
            r"C:\Program Files (x86)\Graphviz\bin\dot.exe",
        ]
        if local:
            candidates.append(str(Path(local) / "Programs/Graphviz/bin/dot.exe"))
        if prog_data:
            candidates.append(str(Path(prog_data) / "chocolatey/bin/dot.exe"))
        for cand in candidates:
            if Path(cand).is_file():
                return cand
        for pattern in (
            r"C:\Program Files\Graphviz*\bin\dot.exe",
            r"C:\Program Files (x86)\Graphviz*\bin\dot.exe",
        ):
            matches = sorted(glob.glob(pattern), reverse=True)
            if matches:
                return matches[0]
    return None


def get_windows_registry_path() -> list[str]:
    """Read Machine + User PATH entries from the Windows Registry (picks up freshly installed tools)."""
    if not IS_WINDOWS:
        return []
    import winreg
    dirs: list[str] = []
    seen: set[str] = set()
    reg_locations = (
        (winreg.HKEY_LOCAL_MACHINE, r"SYSTEM\CurrentControlSet\Control\Session Manager\Environment"),
        (winreg.HKEY_CURRENT_USER, r"Environment"),
    )
    for hive, subkey in reg_locations:
        try:
            with winreg.OpenKey(hive, subkey) as key:
                val, _ = winreg.QueryValueEx(key, "Path")
                for raw in str(val).split(os.pathsep):
                    expanded = os.path.expandvars(raw.strip())
                    if expanded and expanded.lower() not in seen and Path(expanded).is_dir():
                        seen.add(expanded.lower())
                        dirs.append(expanded)
        except OSError:
            pass
    return dirs


def find_ninja(search_path: Optional[str] = None) -> Optional[str]:
    """Locate Ninja on PATH, Homebrew, Visual Studio, or repo-local .espidf/tools/."""
    exe = "ninja.exe" if IS_WINDOWS else "ninja"
    p = shutil.which("ninja", path=search_path)
    if p:
        return p
    if IS_MACOS:
        for cand in (f"/opt/homebrew/bin/{exe}", f"/usr/local/bin/{exe}"):
            if Path(cand).is_file():
                return cand
    elif IS_WINDOWS:
        vs_patterns = (
            r"C:\Program Files\Microsoft Visual Studio\*\*\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe",
            r"C:\Program Files (x86)\Microsoft Visual Studio\*\*\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe",
        )
        for pattern in vs_patterns:
            matches = sorted(glob.glob(pattern), reverse=True)
            if matches:
                return matches[0]
    _, tools_dir = find_espidf()
    for root in [d for d in (ESPIDF_PORTABLE_DIR / "tools", tools_dir) if d]:
        for pattern in (
            str(root / "tools" / "ninja" / "*" / exe),
            str(root / "tools" / "ninja" / "*" / "bin" / exe),
        ):
            matches = sorted(glob.glob(pattern), reverse=True)
            if matches:
                return matches[0]
    return None


def find_flash_tools(search_path: Optional[str] = None) -> dict[str, str]:
    """Discover installed SWD / DFU flashing backends (OpenOCD, probe-rs, pyocd, dfu-util)."""
    env_path = search_path if search_path is not None else os.environ.get("PATH", "")
    if IS_MACOS:
        prefix = find_brew_prefix()
        if prefix:
            env_path = f"{prefix}/bin{os.pathsep}{env_path}"
    elif IS_WINDOWS:
        extra: list[str] = [
            str(OPENOCD_PORTABLE_DIR / "bin"),
            r"C:\Program Files\OpenOCD\bin",
            r"C:\Program Files (x86)\OpenOCD\bin",
        ]
        local = os.environ.get("LOCALAPPDATA")
        if local:
            extra.append(str(Path(local) / "Microsoft/WinGet/Links"))
        env_path = os.pathsep.join([*[d for d in extra if Path(d).is_dir()], env_path])
    found: dict[str, str] = {}
    for tool in ("openocd", "probe-rs", "pyocd", "dfu-util"):
        p = shutil.which(tool, path=env_path)
        if p:
            found[tool] = p
    return found


def find_arm_objcopy() -> Optional[str]:
    objcopy = shutil.which("arm-none-eabi-objcopy")
    if objcopy:
        return objcopy
    ninja_p = find_ninja()
    if ninja_p:
        extra_paths.append(str(Path(ninja_p).parent))
    arm_gcc, _ = find_arm_toolchain()
    if arm_gcc:
        cand = Path(arm_gcc).parent / ("arm-none-eabi-objcopy.exe" if IS_WINDOWS else "arm-none-eabi-objcopy")
        if cand.is_file():
            return str(cand)
    return None


def find_cxx_compiler() -> tuple[Optional[str], str]:
    for cand in ("clang++", "g++", "c++", "cl"):
        p = shutil.which(cand)
        if p:
            ver = cmd_version([p, "--version"]) if cand != "cl" else "MSVC cl.exe"
            return p, ver
    if IS_WINDOWS:
        vswhere = Path(r"C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe")
        if vswhere.exists():
            try:
                out = subprocess.check_output(
                    [str(vswhere), "-latest", "-property", "displayName"], text=True, timeout=5
                ).strip()
                if out:
                    return str(vswhere), out
            except Exception:
                pass
    return None, ""


def find_emscripten(search_path: Optional[str] = None) -> Optional[str]:
    """Locate emcc: on PATH (Homebrew, distro packages), in an emsdk install ($EMSDK),
    or in the repo-local emsdk that install_emsdk_portable() puts in .emsdk/."""
    emcc = shutil.which("emcc", path=search_path)
    if emcc:
        return emcc
    roots = [Path(e) for e in [os.environ.get("EMSDK")] if e] + [EMSDK_PORTABLE_DIR]
    # Windows emsdk ships emcc.exe (Emscripten 4+) or emcc.bat (older releases).
    names = ("emcc.exe", "emcc.bat") if IS_WINDOWS else ("emcc",)
    for root in roots:
        for name in names:
            cand = root / "upstream" / "emscripten" / name
            if cand.is_file():
                return str(cand)
    return None


def detect_linux_pkg_manager() -> Optional[str]:
    if not IS_LINUX:
        return None
    for mgr in ("apt-get", "dnf", "pacman"):
        if shutil.which(mgr):
            return mgr
    return None


def build_child_env() -> dict[str, str]:
    env = os.environ.copy()
    extra_paths: list[str] = []
    first_paths: list[str] = []
    if RENODE_PORTABLE_DIR.exists():
        extra_paths.append(str(RENODE_PORTABLE_DIR))
        if (RENODE_PORTABLE_DIR / "bin").exists():
            extra_paths.append(str(RENODE_PORTABLE_DIR / "bin"))
    if IS_MACOS:
        prefix = find_brew_prefix()
        if prefix:
            extra_paths.append(str(Path(prefix) / "bin"))
    if IS_WINDOWS:
        openocd_bin = OPENOCD_PORTABLE_DIR / "bin"
        if openocd_bin.is_dir():
            extra_paths.append(str(openocd_bin))
        local = os.environ.get("LOCALAPPDATA")
        if local:
            wg_links = Path(local) / "Microsoft/WinGet/Links"
            if wg_links.is_dir():
                extra_paths.append(str(wg_links))
        for reg_dir in get_windows_registry_path():
            extra_paths.append(reg_dir)
    ninja_p = find_ninja()
    if ninja_p:
        extra_paths.append(str(Path(ninja_p).parent))
    arm_gcc, _ = find_arm_toolchain()
    if arm_gcc:
        extra_paths.append(str(Path(arm_gcc).parent))
    riscv_gcc, _ = find_riscv_toolchain()
    if riscv_gcc:
        extra_paths.append(str(Path(riscv_gcc).parent))
    picotool_p = find_picotool()
    if picotool_p:
        extra_paths.append(str(Path(picotool_p).parent))
    qemu_esp_p = find_qemu_esp()
    if qemu_esp_p:
        extra_paths.append(str(Path(qemu_esp_p).parent))
    idf_path, idf_tools = find_espidf()
    if idf_path and not env.get("IDF_PATH"):
        env["IDF_PATH"] = str(idf_path)
    if idf_tools and not env.get("IDF_TOOLS_PATH"):
        env["IDF_TOOLS_PATH"] = str(idf_tools)
    node_p = find_node()
    if node_p and node_p != shutil.which("node"):
        first_paths.append(str(Path(node_p).parent))
    dox_p = find_doxygen()
    if dox_p and dox_p != shutil.which("doxygen"):
        first_paths.append(str(Path(dox_p).parent))
    if dox_p:
        extra_paths.append(str(Path(dox_p).parent))
    dot_p = find_graphviz_dot()
    if dot_p:
        extra_paths.append(str(Path(dot_p).parent))
    for llvm_tool in ("clang-tidy", "clang-format"):
        lt_p = find_llvm_tool(llvm_tool)
        if lt_p:
            extra_paths.append(str(Path(lt_p).parent))
    if extra_paths:
        sep = os.pathsep
        existing = env.get("PATH", "")
        existing_lower = {p.lower() for p in existing.split(sep) if p}
        deduped: list[str] = []
        for p in extra_paths:
            if p and p.lower() not in existing_lower:
                existing_lower.add(p.lower())
                deduped.append(p)
        if deduped:
            env["PATH"] = sep.join(deduped) + (sep + existing if existing else "")
    if first_paths:  # These replace an older one that is on PATH
        env["PATH"] = os.pathsep.join([*first_paths, env.get("PATH", "")])
    return env


def parallel_args() -> list[str]:
    """`cmake --build`'s jobs, one per core. A bare `--parallel` is `make -j`
    with no limit, which can run a small machine out of processes."""
    return ["--parallel", str(os.cpu_count() or 4)]


def run_cmd_live(cmd: list[str], cwd: Optional[Path] = None, env: Optional[dict[str, str]] = None) -> int:
    print(c_dim(f"  $ {' '.join(cmd)}"))
    return subprocess.run(cmd, cwd=cwd or REPO_ROOT, env=env).returncode


def download_file(url: str, dst: Path, label: str) -> None:
    print(f"  Downloading {c_bold(label)}...")
    print(f"  {c_dim(url)}")

    def reporthook(blocks: int, block_size: int, total_size: int) -> None:
        if total_size > 0:
            done = min(blocks * block_size, total_size)
            pct = int(done * 100 / total_size)
            sys.stdout.write(f"\r  Progress: {pct:3d}% ({done / (1024*1024):.1f} / {total_size / (1024*1024):.1f} MB)")
            sys.stdout.flush()

    urllib.request.urlretrieve(url, dst, reporthook=reporthook)
    print()


def install_renode_portable() -> bool:
    if IS_LINUX:
        asset = (
            f"renode-{RENODE_VERSION}.linux-arm64-portable.tar.gz"
            if ARCH in ("aarch64", "arm64")
            else f"renode-{RENODE_VERSION}.linux-portable.tar.gz"
        )
        url = f"https://github.com/renode/renode/releases/download/v{RENODE_VERSION}/{asset}"
        with tempfile.TemporaryDirectory() as tmp:
            archive = Path(tmp) / asset
            download_file(url, archive, asset)
            if RENODE_PORTABLE_DIR.exists():
                shutil.rmtree(RENODE_PORTABLE_DIR)
            RENODE_PORTABLE_DIR.mkdir(parents=True, exist_ok=True)
            print(f"  Extracting into {RENODE_PORTABLE_DIR}...")
            with tarfile.open(archive, "r:gz") as tf:
                for m in tf.getmembers():
                    parts = Path(m.name).parts
                    if len(parts) <= 1:
                        continue
                    m.name = str(Path(*parts[1:]))
                    tf.extract(m, RENODE_PORTABLE_DIR)
        renode_bin = RENODE_PORTABLE_DIR / "renode"
        if renode_bin.exists():
            renode_bin.chmod(renode_bin.stat().st_mode | 0o111)
            print(c_green(f"  Installed portable Renode to {renode_bin}"))
            return True
        return False

    if IS_WINDOWS:
        asset = f"renode-{RENODE_VERSION}.windows-portable.zip"
        url = f"https://github.com/renode/renode/releases/download/v{RENODE_VERSION}/{asset}"
        with tempfile.TemporaryDirectory() as tmp:
            archive = Path(tmp) / asset
            download_file(url, archive, asset)
            if RENODE_PORTABLE_DIR.exists():
                shutil.rmtree(RENODE_PORTABLE_DIR)
            RENODE_PORTABLE_DIR.mkdir(parents=True, exist_ok=True)
            print(f"  Extracting into {RENODE_PORTABLE_DIR}...")
            with zipfile.ZipFile(archive, "r") as zf:
                zf.extractall(RENODE_PORTABLE_DIR)
            children = list(RENODE_PORTABLE_DIR.iterdir())
            if len(children) == 1 and children[0].is_dir():
                nested = children[0]
                for item in nested.iterdir():
                    shutil.move(str(item), str(RENODE_PORTABLE_DIR / item.name))
                nested.rmdir()
        print(c_green(f"  Installed portable Renode to {RENODE_PORTABLE_DIR}"))
        return True

    if IS_MACOS:
        if ARCH in ("arm64", "aarch64"):
            asset = f"renode-{RENODE_VERSION}.osx-arm64-portable.dmg"
            url = f"https://github.com/renode/renode/releases/download/v{RENODE_VERSION}/{asset}"
            with tempfile.TemporaryDirectory() as tmp:
                dmg = Path(tmp) / asset
                mount_pt = Path(tmp) / "mnt"
                mount_pt.mkdir()
                download_file(url, dmg, asset)
                print("  Mounting DMG and copying Renode.app to /Applications...")
                subprocess.run(["hdiutil", "attach", str(dmg), "-mountpoint", str(mount_pt), "-nobrowse", "-quiet"], check=True)
                try:
                    src_app = mount_pt / "Renode.app"
                    dst_app = Path("/Applications/Renode.app")
                    if src_app.exists():
                        if dst_app.exists():
                            shutil.rmtree(dst_app)
                        shutil.copytree(src_app, dst_app, symlinks=True)
                        print(c_green("  Installed /Applications/Renode.app"))
                        return True
                finally:
                    subprocess.run(["hdiutil", "detach", str(mount_pt), "-quiet"], check=False)
        brew = shutil.which("brew")
        if brew:
            subprocess.run([brew, "install", "--cask", "renode"], check=False)
            return find_renode() is not None
    return False


def install_openocd_portable_windows() -> bool:
    """Download and extract xPack OpenOCD into .openocd-portable/ on Windows."""
    if not IS_WINDOWS:
        return False
    asset = f"xpack-openocd-{OPENOCD_VERSION}-win32-x64.zip"
    url = f"https://github.com/xpack-dev-tools/openocd-xpack/releases/download/v{OPENOCD_VERSION}/{asset}"
    with tempfile.TemporaryDirectory() as tmp:
        archive = Path(tmp) / asset
        try:
            download_file(url, archive, asset)
        except Exception as exc:
            print(c_red(f"  Failed to download {asset}: {exc}"))
            return False
        if OPENOCD_PORTABLE_DIR.exists():
            shutil.rmtree(OPENOCD_PORTABLE_DIR)
        OPENOCD_PORTABLE_DIR.mkdir(parents=True, exist_ok=True)
        print(f"  Extracting into {OPENOCD_PORTABLE_DIR}...")
        with zipfile.ZipFile(archive, "r") as zf:
            zf.extractall(OPENOCD_PORTABLE_DIR)
        children = list(OPENOCD_PORTABLE_DIR.iterdir())
        if len(children) == 1 and children[0].is_dir():
            nested = children[0]
            for item in nested.iterdir():
                shutil.move(str(item), str(OPENOCD_PORTABLE_DIR / item.name))
            nested.rmdir()
    exe = OPENOCD_PORTABLE_DIR / "bin/openocd.exe"
    if exe.is_file():
        print(c_green(f"  Installed portable OpenOCD {OPENOCD_VERSION} to {exe}"))
        return True
    print(c_red(f"  Extracted {asset}, but bin/openocd.exe was not found under {OPENOCD_PORTABLE_DIR}"))
    return False


def install_llvm_portable() -> bool:
    """Install CI's clang-format and clang-tidy into .tools/llvm/, a Python environment of its own.

    Distributions ship older ones, which can't read the style files."""
    folder = TOOLS_DIR / "llvm"
    if folder.exists():
        shutil.rmtree(folder)
    folder.parent.mkdir(parents=True, exist_ok=True)
    python = folder / ("Scripts/python.exe" if IS_WINDOWS else "bin/python")
    if (
        run_cmd_live([sys.executable, "-m", "venv", str(folder)]) != 0
        or run_cmd_live([str(python), "-m", "pip", "install", "--quiet", "--disable-pip-version-check",
                         f"clang-format=={_CONFIG.clang_format_version}",
                         f"clang-tidy=={_CONFIG.clang_tidy_version}"]) != 0
    ):
        shutil.rmtree(folder, ignore_errors=True)
        print(c_red("  clang-format and clang-tidy: the installation failed (it needs Python's venv module)."))
        return False
    print(c_green(f"  Installed clang-format {_CONFIG.clang_format_version} and clang-tidy "
                  f"{_CONFIG.clang_tidy_version} to {folder}"))
    return True


def install_doxygen_portable() -> bool:
    """Install CI's Doxygen into .tools/doxygen/ (Linux). Its project offers a program for x86-64 only."""
    version = _CONFIG.doxygen_version
    if ARCH not in ("x86_64", "amd64"):
        print(c_yellow(f"  Doxygen {version} has no ready-made program for {ARCH}: build it from "
                       "https://www.doxygen.nl/download.html, or leave the docs to CI."))
        return False
    asset = f"doxygen-{version}.linux.bin.tar.gz"
    url = f"https://github.com/doxygen/doxygen/releases/download/Release_{version.replace('.', '_')}/{asset}"
    folder = TOOLS_DIR / "doxygen"
    with tempfile.TemporaryDirectory() as tmp:
        archive = Path(tmp) / asset
        download_file(url, archive, asset)
        if folder.exists():
            shutil.rmtree(folder)
        folder.mkdir(parents=True)
        _extract_strip_top_dir_tar(archive, folder)
    print(c_green(f"  Installed Doxygen {version} to {folder}"))
    return (folder / "bin/doxygen").is_file()


def install_emsdk_portable() -> bool:
    """Install Emscripten (EMSDK_VERSION) with emsdk into .emsdk/, as CI does.

    The product's CMake and find_emscripten() both look there,
    so no EMSDK variable or `emsdk_env` is needed afterwards.
    """
    git = shutil.which("git")
    if not git:
        print(c_red("  Emscripten: git is needed to fetch emsdk; install Git and run again."))
        return False
    if (EMSDK_PORTABLE_DIR / ".git").is_dir():
        run_cmd_live([git, "pull", "--ff-only"], cwd=EMSDK_PORTABLE_DIR)
    else:
        if EMSDK_PORTABLE_DIR.exists():
            shutil.rmtree(EMSDK_PORTABLE_DIR)
        rc = run_cmd_live([git, "clone", "--depth", "1",
                           "https://github.com/emscripten-core/emsdk.git", str(EMSDK_PORTABLE_DIR)])
        if rc != 0:
            print(c_red("  Emscripten: cloning emsdk failed."))
            return False
    if IS_WINDOWS:
        emsdk = [os.environ.get("COMSPEC", "cmd.exe"), "/c", str(EMSDK_PORTABLE_DIR / "emsdk.bat")]
    else:
        emsdk = [str(EMSDK_PORTABLE_DIR / "emsdk")]
    for step in ("install", "activate"):
        rc = run_cmd_live([*emsdk, step, EMSDK_VERSION], cwd=EMSDK_PORTABLE_DIR)
        if rc != 0:
            print(c_red(f"  Emscripten: `emsdk {step} {EMSDK_VERSION}` failed (exit {rc})."))
            return False
    emcc = find_emscripten()
    if emcc:
        print(c_green(f"  Installed Emscripten {EMSDK_VERSION} to {EMSDK_PORTABLE_DIR}"))
        return True
    print(c_red(f"  emsdk finished, but emcc was not found under {EMSDK_PORTABLE_DIR}"))
    return False


def _extract_strip_top_dir_tar(archive: Path, dst: Path) -> None:
    with tarfile.open(archive, "r:*") as tf:
        for m in tf.getmembers():
            parts = Path(m.name).parts
            if len(parts) <= 1:
                continue
            m.name = str(Path(*parts[1:]))
            tf.extract(m, dst)


def riscv_gcc_sha256(asset: str) -> str:
    """The SHA-256 of an xPack RISC-V GCC archive, as cmake/EmbrRiscvToolchain.cmake names it
    (one copy of each checksum, for CMake's download and this one)."""
    text = (Path(__file__).resolve().parents[3] / "cmake" / "EmbrRiscvToolchain.cmake").read_text(encoding="utf-8")
    release = re.search(r'set\(EMBR_RISCV_TOOLCHAIN_RELEASE "([^"]+)"', text)
    if not release:
        raise RuntimeError("EMBR_RISCV_TOOLCHAIN_RELEASE not found in cmake/EmbrRiscvToolchain.cmake")
    pairs = re.finditer(r'set\(_xpack_archive "([^"]+)"\)\s*set\(_xpack_sha256 "([0-9a-f]{64})"\)', text)
    for match in pairs:
        if match.group(1).replace("${_xpack_ver}", release.group(1)) == asset:
            return match.group(2)
    raise RuntimeError(f"no SHA-256 for {asset} in cmake/EmbrRiscvToolchain.cmake")


def install_riscv_gcc_portable() -> bool:
    """Download and extract xPack RISC-V Embedded GCC into .tools/riscv-gcc/."""
    if IS_LINUX:
        plat = "linux-arm64" if ARCH in ("aarch64", "arm64") else "linux-x64"
        ext = "tar.gz"
    elif IS_MACOS:
        plat = "darwin-arm64" if ARCH in ("arm64", "aarch64") else "darwin-x64"
        ext = "tar.gz"
    elif IS_WINDOWS:
        plat = "win32-x64"
        ext = "zip"
    else:
        print(c_red(f"  Unsupported platform for xPack RISC-V GCC: {sys.platform}/{ARCH}"))
        return False

    asset = f"xpack-riscv-none-elf-gcc-{RISCV_GCC_VERSION}-{plat}.{ext}"
    url = f"https://github.com/xpack-dev-tools/riscv-none-elf-gcc-xpack/releases/download/v{RISCV_GCC_VERSION}/{asset}"
    with tempfile.TemporaryDirectory() as tmp:
        archive = Path(tmp) / asset
        try:
            expected = riscv_gcc_sha256(asset)
            download_file(url, archive, asset)
        except Exception as exc:
            print(c_red(f"  Failed to download {asset}: {exc}"))
            return False
        actual = hashlib.sha256(archive.read_bytes()).hexdigest()
        if actual != expected:
            print(c_red(f"  {asset} has SHA-256 {actual}, not {expected}: not installed."))
            return False
        if RISCV_GCC_PORTABLE_DIR.exists():
            shutil.rmtree(RISCV_GCC_PORTABLE_DIR)
        RISCV_GCC_PORTABLE_DIR.mkdir(parents=True, exist_ok=True)
        print(f"  Extracting into {RISCV_GCC_PORTABLE_DIR}...")
        if ext == "zip":
            with zipfile.ZipFile(archive, "r") as zf:
                zf.extractall(RISCV_GCC_PORTABLE_DIR)
            children = list(RISCV_GCC_PORTABLE_DIR.iterdir())
            if len(children) == 1 and children[0].is_dir():
                nested = children[0]
                for item in nested.iterdir():
                    shutil.move(str(item), str(RISCV_GCC_PORTABLE_DIR / item.name))
                nested.rmdir()
        else:
            _extract_strip_top_dir_tar(archive, RISCV_GCC_PORTABLE_DIR)

    gcc_p, _ = find_riscv_toolchain()
    if gcc_p:
        print(c_green(f"  Installed RISC-V GCC ({RISCV_GCC_VERSION}) to {gcc_p}"))
        return True
    print(c_red(f"  Extracted {asset}, but riscv GCC binary was not found under {RISCV_GCC_PORTABLE_DIR}"))
    return False


def pico_sdk_version() -> str:
    """The pico-sdk tag the firmware builds fetch (cmake/EmbrPicoSdk.cmake's EMBR_PICO_SDK_TAG)."""
    text = (Path(__file__).resolve().parents[3] / "cmake" / "EmbrPicoSdk.cmake").read_text(encoding="utf-8")
    match = re.search(r'set\(EMBR_PICO_SDK_TAG "([^"]+)"', text)
    if not match:
        raise RuntimeError("EMBR_PICO_SDK_TAG not found in cmake/EmbrPicoSdk.cmake")
    return match.group(1)


def install_picotool_portable() -> bool:
    """Install picotool (Homebrew on macOS when available, else build into .tools/picotool/)."""
    if IS_MACOS:
        brew = shutil.which("brew")
        if brew and run_cmd_live([brew, "install", "picotool"]) == 0:
            if find_picotool():
                return True

    git = shutil.which("git")
    cmake = shutil.which("cmake")
    if not git or not cmake:
        print(c_red("  picotool: git and cmake are required to build into .tools/picotool/."))
        return False

    # picotool's build needs a pico-sdk; picotool's releases track the SDK's,
    # so both come at the SDK version the firmware builds use.
    version = pico_sdk_version()
    with tempfile.TemporaryDirectory() as tmp:
        src_dir = Path(tmp) / "picotool"
        sdk_dir = Path(tmp) / "pico-sdk"
        bld_dir = Path(tmp) / "build"
        for repo, dest in (("picotool", src_dir), ("pico-sdk", sdk_dir)):
            url = f"https://github.com/raspberrypi/{repo}.git"
            if run_cmd_live([git, "clone", "--depth", "1", "--branch", version, url, str(dest)]) != 0:
                return False
        if PICOTOOL_PORTABLE_DIR.exists():
            shutil.rmtree(PICOTOOL_PORTABLE_DIR)
        PICOTOOL_PORTABLE_DIR.mkdir(parents=True, exist_ok=True)
        if (
            run_cmd_live(
                [
                    cmake,
                    "-S",
                    str(src_dir),
                    "-B",
                    str(bld_dir),
                    f"-DPICO_SDK_PATH={sdk_dir}",
                    f"-DCMAKE_INSTALL_PREFIX={PICOTOOL_PORTABLE_DIR}",
                    "-DPICOTOOL_NO_LIBUSB=1",
                ]
            )
            != 0
        ):
            return False
        if run_cmd_live([cmake, "--build", str(bld_dir), *parallel_args()]) != 0:
            return False
        if run_cmd_live([cmake, "--install", str(bld_dir)]) != 0:
            return False
    pt = find_picotool()
    if pt:
        print(c_green(f"  Installed picotool to {pt}"))
        return True
    print(c_red(f"  picotool build finished, but binary was not found under {PICOTOOL_PORTABLE_DIR}"))
    return False


def install_espidf_portable() -> bool:
    """Clone ESP-IDF into .espidf/esp-idf and install esp32p4/esp32s3 tools into .espidf/tools/."""
    git = shutil.which("git")
    if not git:
        print(c_red("  ESP-IDF: git is required; install Git and run again."))
        return False

    ESPIDF_PORTABLE_DIR.mkdir(parents=True, exist_ok=True)
    idf_dir = ESPIDF_PORTABLE_DIR / "esp-idf"
    tools_dir = ESPIDF_PORTABLE_DIR / "tools"
    if not (idf_dir / ".git").is_dir():
        if idf_dir.exists():
            shutil.rmtree(idf_dir)
        rc = run_cmd_live(
            [
                git,
                "clone",
                "--depth",
                "1",
                "--branch",
                ESPIDF_VERSION,
                "--recursive",
                "--shallow-submodules",
                "https://github.com/espressif/esp-idf.git",
                str(idf_dir),
            ]
        )
        if rc != 0:
            print(c_red("  ESP-IDF: cloning esp-idf failed."))
            return False

    env = os.environ.copy()
    env["IDF_PATH"] = str(idf_dir)
    env["IDF_TOOLS_PATH"] = str(tools_dir)
    # idf_tools.py refuses an MSYS environment (Git Bash sets MSYSTEM); the
    # Python and tools it installs are native Windows ones either way.
    env.pop("MSYSTEM", None)
    # What install.sh / install.bat run, called directly: install.bat refuses
    # an MSYS shell yet exits 0, and a direct call needs no shell at all.
    idf_tools = [sys.executable, str(idf_dir / "tools" / "idf_tools.py")]
    for args in (["install", "--targets=esp32p4,esp32s3"], ["install-python-env"]):
        rc = run_cmd_live(idf_tools + args, cwd=idf_dir, env=env)
        if rc != 0:
            print(c_red(f"  ESP-IDF: idf_tools.py {args[0]} failed (exit {rc})."))
            return False
    print(c_green(f"  Installed ESP-IDF {ESPIDF_VERSION} to {idf_dir}"))
    return True


def export_espidf_github_env() -> bool:
    """Writes the portable ESP-IDF's environment for a GitHub Actions job's later
    steps: IDF_PATH, IDF_TOOLS_PATH and idf_tools.py's variables to
    $GITHUB_ENV, and its own PATH entries to $GITHUB_PATH."""
    idf_dir = ESPIDF_PORTABLE_DIR / "esp-idf"
    tools_dir = ESPIDF_PORTABLE_DIR / "tools"
    env = os.environ.copy()
    env["IDF_PATH"] = str(idf_dir)
    env["IDF_TOOLS_PATH"] = str(tools_dir)
    # idf_tools.py refuses an MSYS environment; Git Bash puts MSYSTEM back into
    # a native program's environment, so it is dropped here.
    env.pop("MSYSTEM", None)
    run = subprocess.run(
        [sys.executable, str(idf_dir / "tools" / "idf_tools.py"), "export", "--format", "key-value"],
        capture_output=True,
        text=True,
        env=env,
        check=False,
    )
    if run.returncode != 0:
        print(c_red(f"  ESP-IDF: idf_tools.py export failed (exit {run.returncode}):\n{run.stdout}\n{run.stderr}"))
        return False

    def norm(path: str) -> str:
        return os.path.normcase(os.path.normpath(path))

    roots = (norm(str(idf_dir)), norm(str(tools_dir)))
    with open(os.environ["GITHUB_ENV"], "a", encoding="utf-8") as genv, open(
        os.environ["GITHUB_PATH"], "a", encoding="utf-8"
    ) as gpath:
        genv.write(f"IDF_PATH={idf_dir}\nIDF_TOOLS_PATH={tools_dir}\n")
        for line in run.stdout.splitlines():
            key, _, value = line.partition("=")
            if key == "PATH":
                gpath.writelines(f"{entry}\n" for entry in value.split(os.pathsep) if norm(entry).startswith(roots))
            elif key and key not in ("IDF_PATH", "IDF_TOOLS_PATH", "IDF_DEACTIVATE_FILE_PATH"):
                genv.write(f"{key}={value}\n")
    return True


def install_qemu_esp_portable() -> bool:
    """Install Espressif qemu-system-xtensa into .espidf/tools/ via ESP-IDF idf_tools.py."""
    idf_path, tools_dir = find_espidf()
    if not idf_path:
        if not install_espidf_portable():
            return False
        idf_path, tools_dir = find_espidf()
    if not idf_path:
        return False
    idf_tools_py = idf_path / "tools" / "idf_tools.py"
    if not idf_tools_py.is_file():
        print(c_red(f"  idf_tools.py not found at {idf_tools_py}"))
        return False
    env = os.environ.copy()
    env["IDF_PATH"] = str(idf_path)
    env["IDF_TOOLS_PATH"] = str(tools_dir or (ESPIDF_PORTABLE_DIR / "tools"))
    rc = run_cmd_live([sys.executable, str(idf_tools_py), "install", "qemu-xtensa"], cwd=idf_path, env=env)
    if rc != 0:
        print(c_red(f"  idf_tools.py install qemu-xtensa failed (exit {rc})."))
        return False
    qemu = find_qemu_esp()
    if qemu:
        print(c_green(f"  Installed Espressif QEMU to {qemu}"))
        return True
    print(c_red("  qemu-xtensa install completed, but qemu-system-xtensa binary was not found."))
    return False


def find_free_tcp_port() -> int:
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
        s.bind(("127.0.0.1", 0))
        return int(s.getsockname()[1])


def wait_tcp(host: str, port: int, timeout_s: float = 10.0) -> bool:
    deadline = time.monotonic() + timeout_s
    while time.monotonic() < deadline:
        try:
            with socket.create_connection((host, port), timeout=0.25):
                return True
        except OSError:
            time.sleep(0.08)
    return False


def list_serial_ports() -> list[str]:
    if IS_MACOS:
        return sorted(glob.glob("/dev/cu.usb*") + glob.glob("/dev/cu.SLAB*") + glob.glob("/dev/cu.wch*"))
    if IS_LINUX:
        return sorted(glob.glob("/dev/ttyUSB*") + glob.glob("/dev/ttyACM*"))
    if IS_WINDOWS:
        return [f"COM{i}" for i in range(1, 13)]
    return []


class PosixPtyBridge:
    """Pure-Python bidirectional POSIX PTY pair (no external `socat` required)."""

    def __init__(self) -> None:
        if IS_WINDOWS:
            raise RuntimeError("POSIX PTY bridge is only supported on macOS and Linux.")
        import pty
        import termios
        import tty

        self.master_a, self.slave_a = pty.openpty()
        self.master_b, self.slave_b = pty.openpty()
        for fd in (self.slave_a, self.slave_b):
            tty.setraw(fd, termios.TCSANOW)
        self.path_a = os.ttyname(self.slave_a)
        self.path_b = os.ttyname(self.slave_b)
        self._stop = threading.Event()
        self._thread = threading.Thread(target=self._pump, daemon=True)

    def start(self) -> None:
        self._thread.start()

    def _pump(self) -> None:
        import select
        while not self._stop.is_set():
            try:
                r, _, _ = select.select([self.master_a, self.master_b], [], [], 0.05)
            except OSError:
                break
            for fd in r:
                try:
                    data = os.read(fd, 4096)
                except OSError:
                    continue
                if not data:
                    continue
                dst = self.master_b if fd == self.master_a else self.master_a
                try:
                    os.write(dst, data)
                except OSError:
                    pass

    def close(self) -> None:
        self._stop.set()
        if self._thread.is_alive():
            self._thread.join(timeout=1.0)
        for fd in (self.master_a, self.slave_a, self.master_b, self.slave_b):
            try:
                os.close(fd)
            except OSError:
                pass


def find_built_binary(preset: str, rel_dir: str, name: str) -> Optional[Path]:
    base = REPO_ROOT / "build" / preset / rel_dir
    exe_names = [f"{name}.exe", name] if IS_WINDOWS else [name]
    for d in (base, base / "Debug", base / "Release", base / "RelWithDebInfo"):
        for en in exe_names:
            cand = d / en
            if cand.is_file():
                return cand
    return None


def configure_and_build_preset(preset: str) -> bool:
    print(f"\n{c_cyan('--- Building CMake Preset: ' + preset + ' ---')}")
    env = build_child_env()
    cfg_cmd = ["cmake", "--preset", preset]

    if preset.startswith("host-") and IS_MACOS:
        prefix = find_brew_prefix()
        if prefix:
            cfg_cmd.append(f"-DCMAKE_PREFIX_PATH={prefix}")

    if preset == "web" and IS_WINDOWS:
        # CMake defaults to Visual Studio on Windows, which ignores the
        # Emscripten toolchain and compiles with cl; Emscripten needs Ninja.
        ninja = shutil.which("ninja", path=env.get("PATH"))
        if not ninja:
            print(c_red("  The web preset needs Ninja on Windows (winget install Ninja-build.Ninja)."))
            return False
        cache = REPO_ROOT / "build" / "web" / "CMakeCache.txt"
        if cache.is_file() and "CMAKE_GENERATOR:INTERNAL=Ninja\n" not in cache.read_text(errors="replace"):
            shutil.rmtree(cache.parent)  # configured earlier with another generator
        cfg_cmd += ["-G", "Ninja", f"-DCMAKE_MAKE_PROGRAM={ninja}"]

    if run_cmd_live(cfg_cmd, env=env) != 0:
        print(c_red(f"  Configure failed for {preset}"))
        return False

    if run_cmd_live(["cmake", "--build", "--preset", preset, *parallel_args()], env=env) != 0:
        print(c_red(f"  Build failed for {preset}"))
        return False

    print(c_green(f"  Successfully built {preset}!"))
    return True


def print_prereq_table(statuses: list[PrereqStatus]) -> None:
    print()
    print(f"  {'STATUS':<8} {'PREREQUISITE':<40} {'DETAILS'}")
    print(f"  {'-'*6:<8} {'-'*38:<40} {'-'*36}")
    for s in statuses:
        if s.found:
            badge = c_green("[OK]  ")
        elif s.category == "optional":
            badge = c_yellow("[OPT] ")
        else:
            badge = c_red("[MISS]")
        detail = s.version or s.path or s.note or "not installed"
        if s.note and detail != s.note:
            # Something was found but is not enough (or is worth a remark): say why.
            detail = f"{detail} ({s.note})"
        print(f"  {badge}   {s.name:<40} {c_dim(detail)}")
