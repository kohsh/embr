"""Declarative prerequisite discovery, cross-platform installation, and TUI management.

Embr ships standard prerequisite specs for its multi-MCU toolchain (`git`,
`cmake`, `cxx`, `ninja`, `arm_gcc`, `riscv_gcc`, `picotool`, `esp_idf`,
`renode`, `docs`, `flash`, `llvm`, `web`, plus legacy `qemu_esp`). A product
builds a `PrereqRegistry`, adds whichever standard specs it needs, and appends
any product-specific specs (such as Swift on macOS or .NET on Windows).
"""

from __future__ import annotations

import platform
import re
import shutil
import sys
from dataclasses import dataclass
from pathlib import Path
from typing import Callable, Iterable, Optional

from embr.workbench.config import WorkbenchConfig
from embr.workbench.tools import (
    ARCH,
    IS_LINUX,
    IS_MACOS,
    IS_WINDOWS,
    PrereqStatus,
    build_child_env,
    cmd_version,
    detect_linux_pkg_manager,
    find_arm_toolchain,
    find_brew_prefix,
    find_cxx_compiler,
    find_doxygen,
    find_emscripten,
    find_espidf,
    find_flash_tools,
    find_graphviz_dot,
    find_llvm_tool,
    find_ninja,
    find_node,
    find_picotool,
    find_qemu_esp,
    find_renode,
    find_riscv_toolchain,
    find_windows_sdk_lib,
    doxygen_problem,
    install_doxygen_portable,
    install_emsdk_portable,
    install_llvm_portable,
    llvm_tool_problem,
    node_is_recent,
    install_espidf_portable,
    install_openocd_portable_windows,
    install_picotool_portable,
    install_qemu_esp_portable,
    install_renode_portable,
    install_riscv_gcc_portable,
    run_cmd_live,
    set_config,
)
from embr.workbench.tui import CheckItem, c_bold, c_yellow, pause_after_command, tui_multiselect

STANDARD_PREREQ_KEYS: tuple[str, ...] = (
    "git",
    "cmake",
    "cxx",
    "ninja",
    "arm_gcc",
    "riscv_gcc",
    "picotool",
    "esp_idf",
    "renode",
    "docs",
    "flash",
    "llvm",
    "web",
)

_ALL_BUILTIN_PREREQ_KEYS: tuple[str, ...] = STANDARD_PREREQ_KEYS + ("qemu_esp",)


@dataclass(frozen=True)
class PrereqSpec:
    """One prerequisite entry: how to probe it and (optionally) how to install it."""

    key: str
    check: Callable[[WorkbenchConfig, str], PrereqStatus]
    install: Optional[Callable[[WorkbenchConfig], None]] = None


def _check_git(_config: WorkbenchConfig, search_path: str) -> PrereqStatus:
    git_p = shutil.which("git", path=search_path)
    return PrereqStatus(
        "git",
        "Git",
        "core",
        bool(git_p),
        path=git_p or "",
        version=cmd_version([git_p, "--version"]) if git_p else "",
    )


def _check_cmake(_config: WorkbenchConfig, search_path: str) -> PrereqStatus:
    cmake_p = shutil.which("cmake", path=search_path)
    cmake_ver = cmd_version([cmake_p, "--version"]) if cmake_p else ""
    cmake_ok = bool(cmake_p)
    cmake_note = ""
    if cmake_ver:
        m = re.search(r"(\d+)\.(\d+)", cmake_ver)
        if m and (int(m.group(1)), int(m.group(2))) < (3, 21):
            cmake_ok = False
            cmake_note = "Need CMake >= 3.21"
    return PrereqStatus(
        "cmake",
        "CMake (>= 3.21)",
        "core",
        cmake_ok,
        path=cmake_p or "",
        version=cmake_ver,
        note=cmake_note,
    )


def _check_cxx(config: WorkbenchConfig, _search_path: str) -> PrereqStatus:
    cxx_p, cxx_ver = find_cxx_compiler()
    cxx_note = ""
    if cxx_p and IS_WINDOWS and not find_windows_sdk_lib():
        # MSVC without the Windows SDK compiles but cannot link anything.
        cxx_note = f"Windows SDK missing (no kernel32.lib); install {config.windows_sdk_winget_id}"
    return PrereqStatus(
        "cxx",
        "C++20 Compiler",
        "core",
        bool(cxx_p) and not cxx_note,
        path=cxx_p or "",
        version=cxx_ver,
        note=cxx_note,
    )


def _check_ninja(_config: WorkbenchConfig, search_path: str) -> PrereqStatus:
    ninja_p = find_ninja(search_path)
    return PrereqStatus(
        "ninja",
        "Ninja (ESP-IDF & fast builds)",
        "optional",
        bool(ninja_p),
        path=ninja_p or "",
        version=cmd_version([ninja_p, "--version"]) if ninja_p else "",
        note="" if ninja_p else "Required for ESP32-P4/S3 ESP-IDF builds; optional for faster CMake & gate parity",
    )


def _check_arm_gcc(_config: WorkbenchConfig, _search_path: str) -> PrereqStatus:
    arm_gcc, arm_root = find_arm_toolchain()
    return PrereqStatus(
        "arm_gcc",
        "Arm GNU Toolchain (STM32 / RP2350)",
        "optional",
        bool(arm_gcc),
        path=arm_gcc or "",
        version=cmd_version([arm_gcc, "--version"]) if arm_gcc else "",
        note=(
            f"STM32_TOOLCHAIN_PATH={arm_root}"
            if (arm_root and not shutil.which("arm-none-eabi-gcc"))
            else ("" if arm_gcc else "Auto-fetched by CMake FetchContent if not installed")
        ),
    )


def _check_riscv_gcc(_config: WorkbenchConfig, search_path: str) -> PrereqStatus:
    riscv_gcc, riscv_root = find_riscv_toolchain(search_path)
    return PrereqStatus(
        "riscv_gcc",
        "RISC-V GCC (RP2350 Hazard3)",
        "optional",
        bool(riscv_gcc),
        path=riscv_gcc or "",
        version=cmd_version([riscv_gcc, "--version"]) if riscv_gcc else "",
        note=(
            f"EMBR_RISCV_TOOLCHAIN_PATH={riscv_root}"
            if (riscv_root and not shutil.which(Path(riscv_gcc).name if riscv_gcc else ""))
            else ("" if riscv_gcc else "Installs into .tools/riscv-gcc/ or auto-fetched by CMake")
        ),
    )


def _check_picotool(_config: WorkbenchConfig, search_path: str) -> PrereqStatus:
    pt = find_picotool(search_path)
    return PrereqStatus(
        "picotool",
        "picotool (RP2350 UF2 & flashing)",
        "optional",
        bool(pt),
        path=pt or "",
        version=cmd_version([pt, "version"]) if pt else "",
        note="" if pt else "Optional (for RP2350 .uf2 inspection & BOOTSEL flashing; installs into .tools/picotool/)",
    )


def _read_espidf_version(idf_path: Path, tools_path: Optional[Path]) -> str:
    ver_cmake = idf_path / "tools" / "cmake" / "version.cmake"
    if ver_cmake.is_file():
        text = ver_cmake.read_text(encoding="utf-8", errors="replace")
        maj = re.search(r"set\(IDF_VERSION_MAJOR\s+(\d+)\)", text)
        mnr = re.search(r"set\(IDF_VERSION_MINOR\s+(\d+)\)", text)
        pat = re.search(r"set\(IDF_VERSION_PATCH\s+(\d+)\)", text)
        if maj and mnr and pat:
            return f"ESP-IDF v{maj.group(1)}.{mnr.group(1)}.{pat.group(1)}"
    idf_py = idf_path / "tools" / "idf.py"
    if idf_py.is_file() and tools_path:
        py_glob = "python_env/idf*_env/Scripts/python.exe" if IS_WINDOWS else "python_env/idf*_env/bin/python"
        pythons = sorted(tools_path.glob(py_glob))
        if pythons:
            ver = cmd_version([str(pythons[-1]), str(idf_py), "--version"])
            if ver and "No module named" not in ver:
                return ver
    return str(idf_path)


def _check_esp_idf(config: WorkbenchConfig, _search_path: str) -> PrereqStatus:
    idf_path, tools_path = find_espidf()
    ver = _read_espidf_version(idf_path, tools_path) if idf_path else ""
    return PrereqStatus(
        "esp_idf",
        f"ESP-IDF ({config.espidf_version} for ESP32-P4/S3)",
        "optional",
        bool(idf_path),
        path=str(idf_path) if idf_path else "",
        version=ver,
        note="" if idf_path else "Optional (installs isolated checkout, toolchains & esptool into .espidf/)",
    )


def _check_qemu_esp(_config: WorkbenchConfig, search_path: str) -> PrereqStatus:
    qemu = find_qemu_esp(search_path)
    return PrereqStatus(
        "qemu_esp",
        "Espressif QEMU (qemu-system-xtensa ESP32-S3)",
        "optional",
        bool(qemu),
        path=qemu or "",
        version=cmd_version([qemu, "--version"]) if qemu else "",
        note="" if qemu else "Optional (Xtensa fallback via ESP-IDF idf_tools.py into .espidf/tools/)",
    )


def _make_check_renode(category: str = "emulation") -> Callable[[WorkbenchConfig, str], PrereqStatus]:
    def _check(config: WorkbenchConfig, _search_path: str) -> PrereqStatus:
        renode_p = find_renode()
        return PrereqStatus(
            "renode",
            f"Renode (v{config.renode_version} multi-MCU emulator)",
            category,
            bool(renode_p),
            path=renode_p or "",
            version=cmd_version([renode_p, "--version"]) if renode_p else "",
        )

    return _check


def _check_docs(_config: WorkbenchConfig, search_path: str) -> PrereqStatus:
    dox_p = find_doxygen(search_path)
    dot_p = find_graphviz_dot(search_path)
    problem = doxygen_problem(dox_p)
    return PrereqStatus(
        "docs",
        "Doxygen + Graphviz (HTML docs)",
        "optional",
        bool(dot_p) and not problem,
        path=dox_p or "",
        version=(problem or f"doxygen {cmd_version([dox_p or '', '--version'])}")
        + (", graphviz OK" if dot_p else ", missing dot"),
    )


def _check_flash(_config: WorkbenchConfig, search_path: str) -> PrereqStatus:
    flash_tools = find_flash_tools(search_path)
    return PrereqStatus(
        "flash",
        "SWD Flasher (OpenOCD: STM32/RP2350)",
        "optional",
        bool(flash_tools),
        path=next(iter(flash_tools.values()), ""),
        version=", ".join(sorted(flash_tools.keys())) if flash_tools else "",
        note=""
        if flash_tools
        else "Optional (openocd/probe-rs/pyocd for SWD; RP2350 also uses picotool, ESP32 uses esptool via ESP-IDF)",
    )


def _check_llvm(config: WorkbenchConfig, search_path: str) -> PrereqStatus:
    cf_p = find_llvm_tool("clang-format", search_path)
    ct_p = find_llvm_tool("clang-tidy", search_path)
    problems = [p for p in (llvm_tool_problem("clang-format", cf_p), llvm_tool_problem("clang-tidy", ct_p)) if p]
    return PrereqStatus(
        "llvm",
        "LLVM (clang-format + clang-tidy)",
        "optional",
        not problems,
        path=ct_p or cf_p or "",
        version=", ".join(problems) if problems else f"{cmd_version([cf_p or '', '--version'])}, clang-tidy OK",
        note=f"Optional (for `{config.prog} --run format` / `--run lint`)" if problems else "",
    )


def _check_web(_config: WorkbenchConfig, search_path: str) -> PrereqStatus:
    emcc_p = find_emscripten(search_path)
    node_p = find_node(search_path)
    node_ok = bool(node_p) and node_is_recent(node_p or "")
    return PrereqStatus(
        "web",
        "Emscripten + Node (WebAssembly)",
        "optional",
        bool(emcc_p) and node_ok,
        path=emcc_p or node_p or "",
        version=(cmd_version([emcc_p, "--version"]) if emcc_p else "missing emcc")
        + (f", node {cmd_version([node_p, '--version'])}" if node_p else ", missing node")
        + ("" if node_ok or not node_p else f" is too old (need {_config.node_min_major})"),
        note="" if (emcc_p and node_ok) else "Optional (for the `web` preset and WebAssembly tests)",
    )


def _install_standard_keys(config: WorkbenchConfig, keys: set[str]) -> None:
    """Install built-in Embr toolchain prerequisites for the current OS."""
    if not keys:
        return
    set_config(config)

    if IS_MACOS:
        if "cxx" in keys:
            print(c_yellow("  Triggering Xcode Command Line Tools installer..."))
            run_cmd_live(["xcode-select", "--install"])
        brew = shutil.which("brew")
        if not brew and (keys - {"cxx", "renode"}):
            print(c_yellow("  Homebrew not found. Installing Homebrew..."))
            run_cmd_live(
                ["/bin/bash", "-c", "$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/HEAD/install.sh)"]
            )
            prefix = find_brew_prefix()
            brew = str(Path(prefix) / "bin" / "brew") if prefix else shutil.which("brew")
        if brew:
            formulae: list[str] = []
            casks: list[str] = []
            if "git" in keys:
                formulae.append("git")
            if "cmake" in keys:
                formulae.append("cmake")
            if "ninja" in keys:
                formulae.append("ninja")
            if "docs" in keys:
                formulae += ["doxygen", "graphviz"]
            if "flash" in keys:
                formulae.append("open-ocd")
            if "llvm" in keys:
                formulae.append("llvm")
            if "web" in keys:
                formulae += ["emscripten", "node"]
            if "arm_gcc" in keys:
                casks.append("gcc-arm-embedded")
            if formulae:
                run_cmd_live([brew, "install", *formulae])
            if casks:
                rc = run_cmd_live([brew, "install", "--cask", *casks])
                if rc != 0 and "arm_gcc" in keys:
                    run_cmd_live([brew, "install", "arm-none-eabi-gcc"])
        if "renode" in keys:
            install_renode_portable()

    elif IS_LINUX:
        mgr = detect_linux_pkg_manager()
        pkgs: list[str] = []
        if mgr == "apt-get":
            if "git" in keys:
                pkgs.append("git")
            if "cmake" in keys:
                pkgs.append("cmake")
            if "ninja" in keys:
                pkgs.append("ninja-build")
            if "cxx" in keys:
                pkgs.append("build-essential")
            if "arm_gcc" in keys:
                pkgs += ["gcc-arm-none-eabi", "libnewlib-arm-none-eabi"]
            if "docs" in keys:
                pkgs.append("graphviz")
            if "flash" in keys:
                pkgs.append("openocd")
            if "llvm" in keys:
                pkgs.append("python3-venv")
            if pkgs:
                run_cmd_live(["sudo", "apt-get", "update"])
                run_cmd_live(["sudo", "apt-get", "install", "-y", *pkgs])
        elif mgr == "dnf":
            if "git" in keys:
                pkgs.append("git")
            if "cmake" in keys:
                pkgs.append("cmake")
            if "ninja" in keys:
                pkgs.append("ninja-build")
            if "cxx" in keys:
                pkgs += ["gcc-c++", "make"]
            if "arm_gcc" in keys:
                pkgs += ["arm-none-eabi-gcc-cs", "arm-none-eabi-newlib"]
            if "docs" in keys:
                pkgs.append("graphviz")
            if "flash" in keys:
                pkgs.append("openocd")
            if pkgs:
                run_cmd_live(["sudo", "dnf", "install", "-y", *pkgs])
        elif mgr == "pacman":
            if "git" in keys:
                pkgs.append("git")
            if "cmake" in keys:
                pkgs.append("cmake")
            if "ninja" in keys:
                pkgs.append("ninja")
            if "cxx" in keys:
                pkgs.append("base-devel")
            if "arm_gcc" in keys:
                pkgs += ["arm-none-eabi-gcc", "arm-none-eabi-newlib"]
            if "docs" in keys:
                pkgs.append("graphviz")
            if "flash" in keys:
                pkgs.append("openocd")
            if pkgs:
                run_cmd_live(["sudo", "pacman", "-S", "--needed", "--noconfirm", *pkgs])
        else:
            print(c_yellow("  Unrecognized Linux package manager; install system packages manually."))
        if "llvm" in keys:
            install_llvm_portable()
        if "docs" in keys and doxygen_problem(find_doxygen()):
            install_doxygen_portable()
        if "web" in keys and not (find_emscripten() and node_is_recent(find_node() or "")):
            install_emsdk_portable()  # Brings its own Node
        if "renode" in keys:
            install_renode_portable()

    elif IS_WINDOWS:
        winget = shutil.which("winget")
        choco = shutil.which("choco")
        if winget:
            wg_flags = ["-e", "--accept-source-agreements", "--accept-package-agreements"]
            wg_map = {
                "git": "Git.Git",
                "cmake": "Kitware.CMake",
                "ninja": "Ninja-build.Ninja",
                "arm_gcc": "Arm.GnuArmEmbeddedToolchain",
                "cxx": "Microsoft.VisualStudio.2022.BuildTools",
                "llvm": "LLVM.LLVM",
                "web": "OpenJS.NodeJS.LTS",
            }
            for k, pkg_id in wg_map.items():
                if k == "cxx" and find_cxx_compiler()[0]:
                    continue  # MSVC is present and only the SDK is missing
                if k in keys:
                    run_cmd_live([winget, "install", "--id", pkg_id, *wg_flags])
            if "cxx" in keys and not find_windows_sdk_lib():
                run_cmd_live([winget, "install", "--id", config.windows_sdk_winget_id, *wg_flags])
            if "docs" in keys:
                if not find_doxygen():
                    run_cmd_live([winget, "install", "--id", "DimitriVanHeesch.Doxygen", *wg_flags])
                if not find_graphviz_dot():
                    run_cmd_live([winget, "install", "--id", "Graphviz.Graphviz", *wg_flags])
            if "flash" in keys:
                if not install_openocd_portable_windows():
                    rc = run_cmd_live([sys.executable, "-m", "pip", "install", "--user", "pyocd"])
                    if rc != 0:
                        print(
                            c_yellow(
                                "  Tip (Windows SWD Flasher): install OpenOCD via `choco install openocd`"
                                " or `pip install pyocd` or `cargo install probe-rs-tools`."
                            )
                        )
        elif choco:
            choco_map = {
                "git": "git",
                "cmake": "cmake",
                "ninja": "ninja",
                "arm_gcc": "gcc-arm-embedded",
                "flash": "openocd",
                "llvm": "llvm",
            }
            for k, pkg in choco_map.items():
                if k in keys:
                    run_cmd_live([choco, "install", "-y", pkg])
            if "docs" in keys:
                if not find_doxygen():
                    run_cmd_live([choco, "install", "-y", "doxygen.install"])
                if not find_graphviz_dot():
                    run_cmd_live([choco, "install", "-y", "graphviz"])
        else:
            print(c_yellow("  Neither winget nor choco found; install CMake / Arm GNU Toolchain manually."))
            if "flash" in keys:
                install_openocd_portable_windows()
        if "web" in keys and not find_emscripten():
            install_emsdk_portable()
        if "renode" in keys:
            install_renode_portable()

    # Cross-platform repo-local tool installers (.tools/, .espidf/)
    if "riscv_gcc" in keys and not find_riscv_toolchain()[0]:
        install_riscv_gcc_portable()
    if "picotool" in keys and not find_picotool():
        install_picotool_portable()
    if "esp_idf" in keys and not find_espidf()[0]:
        install_espidf_portable()
    if "qemu_esp" in keys and not find_qemu_esp():
        install_qemu_esp_portable()


class PrereqRegistry:
    """Ordered set of prerequisites a workbench probes and can install."""

    def __init__(self) -> None:
        self._specs: list[PrereqSpec] = []
        self._by_key: dict[str, PrereqSpec] = {}

    def add(self, spec: PrereqSpec) -> "PrereqRegistry":
        if spec.key in self._by_key:
            raise ValueError(f"prerequisite {spec.key!r} is already registered")
        self._specs.append(spec)
        self._by_key[spec.key] = spec
        return self

    def add_standard(
        self,
        keys: Iterable[str] = STANDARD_PREREQ_KEYS,
        *,
        renode_category: str = "emulation",
    ) -> "PrereqRegistry":
        """Register any subset of Embr's standard toolchain prerequisites."""
        builtins: dict[str, PrereqSpec] = {
            "git": PrereqSpec("git", _check_git),
            "cmake": PrereqSpec("cmake", _check_cmake),
            "cxx": PrereqSpec("cxx", _check_cxx),
            "ninja": PrereqSpec("ninja", _check_ninja),
            "arm_gcc": PrereqSpec("arm_gcc", _check_arm_gcc),
            "riscv_gcc": PrereqSpec("riscv_gcc", _check_riscv_gcc),
            "picotool": PrereqSpec("picotool", _check_picotool),
            "esp_idf": PrereqSpec("esp_idf", _check_esp_idf),
            "qemu_esp": PrereqSpec("qemu_esp", _check_qemu_esp),
            "renode": PrereqSpec("renode", _make_check_renode(renode_category)),
            "docs": PrereqSpec("docs", _check_docs),
            "flash": PrereqSpec("flash", _check_flash),
            "llvm": PrereqSpec("llvm", _check_llvm),
            "web": PrereqSpec("web", _check_web),
        }
        for key in keys:
            if key not in builtins:
                raise ValueError(f"unknown standard prerequisite {key!r}")
            self.add(builtins[key])
        return self

    def keys(self) -> list[str]:
        return [s.key for s in self._specs]

    def check_all(self, config: WorkbenchConfig) -> list[PrereqStatus]:
        set_config(config)
        search_path = build_child_env().get("PATH", "")
        return [spec.check(config, search_path) for spec in self._specs]

    def install_keys(self, config: WorkbenchConfig, keys: set[str]) -> None:
        if not keys:
            return
        print(c_bold(f"\nInstalling prerequisites for {platform.system()} ({ARCH}): {', '.join(sorted(keys))}"))
        standard = {
            k
            for k in keys
            if k in _ALL_BUILTIN_PREREQ_KEYS and self._by_key.get(k, PrereqSpec(k, _check_git)).install is None
        }
        if standard:
            _install_standard_keys(config, standard)
        for spec in self._specs:
            if spec.key in keys and spec.install is not None:
                spec.install(config)

    def interactive_manage(
        self,
        config: WorkbenchConfig,
        statuses: list[PrereqStatus],
        auto_yes: bool = False,
    ) -> list[PrereqStatus]:
        """Interactive multi-select prerequisite installer (or auto-install missing required tools)."""
        if auto_yes:
            missing = {s.key for s in statuses if not s.found and s.category != "optional"}
            if missing:
                self.install_keys(config, missing)
                return self.check_all(config)
            return statuses

        items: list[CheckItem] = []
        for s in statuses:
            badge = "[OK]" if s.found else ("[OPT]" if s.category == "optional" else "[MISS]")
            det = s.version or s.path or s.note or "not installed"
            if s.note and det != s.note:
                det = f"{det} ({s.note})"
            items.append(
                CheckItem(
                    key=s.key,
                    label=s.name,
                    detail=det,
                    checked=(not s.found and s.category != "optional"),
                    disabled=False,
                    locked_ok=s.found,
                    status_badge=badge,
                )
            )

        selected = tui_multiselect(
            "Prerequisites & Platform Auto-Installer",
            f"Platform: {platform.system()} ({ARCH}) — ✓ [OK] tools are already installed. Toggle [MISS]/[OPT] items with Space.",
            items,
            confirm_label="Install Selected",
        )
        if selected:
            self.install_keys(config, set(selected))
            pause_after_command()
            return self.check_all(config)
        return statuses
