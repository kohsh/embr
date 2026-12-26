"""Immutable configuration for an Embr workbench (`WorkbenchConfig`).

A product constructs one `WorkbenchConfig` describing its repository layout,
CMake presets, pinned portable tool versions, and quality roots, then passes it
to `WorkbenchApp` and the standard recipe packs instead of mutating module-level
globals.
"""

from __future__ import annotations

from dataclasses import dataclass
from pathlib import Path
from typing import Optional

DEFAULT_RENODE_VERSION = "1.17.1"
DEFAULT_OPENOCD_VERSION = "0.12.0-7"
DEFAULT_EMSDK_VERSION = "7.0.5"
DEFAULT_RISCV_GCC_VERSION = "14.2.0-3"
DEFAULT_ESPIDF_VERSION = "v5.4.5"
DEFAULT_WINDOWS_SDK_WINGET_ID = "Microsoft.WindowsSDK.10.0.22621"

# CI's versions. An older clang can't read .clang-format, and an older Doxygen the docs' diagrams.
DEFAULT_CLANG_FORMAT_VERSION = "23.1.5"
DEFAULT_CLANG_TIDY_VERSION = "23.1.6"
DEFAULT_DOXYGEN_VERSION = "1.18.0"
# The web tests use Node's own WebSocket
DEFAULT_NODE_MIN_MAJOR = 22


@dataclass(frozen=True)
class BoardPresetSpec:
    """One selectable firmware board preset for multi-board workbenches."""

    name: str
    label: str
    firmware_debug_preset: str
    firmware_release_preset: str
    bootloader_board: str = ""
    required_prereqs: tuple[str, ...] = ()


@dataclass(frozen=True)
class WorkbenchConfig:
    """Repository-specific parameters consumed by `embr.workbench`."""

    repo_root: Path
    title: str = "Embr"
    prog: str = "python3 embr.py"
    host_presets: tuple[str, ...] = ("host-debug", "host-release")
    firmware_presets: tuple[str, ...] = ("firmware-debug", "firmware-release")
    default_host_preset: str = "host-debug"
    default_firmware_preset: str = "firmware-debug"
    boards: tuple[BoardPresetSpec, ...] = ()
    default_board: str = ""
    renode_version: str = DEFAULT_RENODE_VERSION
    openocd_version: str = DEFAULT_OPENOCD_VERSION
    emsdk_version: str = DEFAULT_EMSDK_VERSION
    riscv_gcc_version: str = DEFAULT_RISCV_GCC_VERSION
    espidf_version: str = DEFAULT_ESPIDF_VERSION
    windows_sdk_winget_id: str = DEFAULT_WINDOWS_SDK_WINGET_ID
    clang_format_version: str = DEFAULT_CLANG_FORMAT_VERSION
    clang_tidy_version: str = DEFAULT_CLANG_TIDY_VERSION
    doxygen_version: str = DEFAULT_DOXYGEN_VERSION
    node_min_major: int = DEFAULT_NODE_MIN_MAJOR
    format_roots: tuple[str, ...] = ("src", "tests")
    lint_roots: tuple[str, ...] = ("src", "tests")
    lint_shard_env: str = "EMBR_LINT_SHARD"
    doxyfile: str = "Doxyfile"
    docs_output_dir: str = "build/docs"

    def __post_init__(self) -> None:
        object.__setattr__(self, "repo_root", Path(self.repo_root).resolve())

    def find_board(self, name: str) -> Optional[BoardPresetSpec]:
        """Return the `BoardPresetSpec` matching @p name, or None."""
        for board in self.boards:
            if board.name == name:
                return board
        return None

    @property
    def renode_portable_dir(self) -> Path:
        return self.repo_root / ".renode-portable"

    @property
    def openocd_portable_dir(self) -> Path:
        return self.repo_root / ".openocd-portable"

    @property
    def emsdk_portable_dir(self) -> Path:
        return self.repo_root / ".emsdk"

    @property
    def tools_dir(self) -> Path:
        return self.repo_root / ".tools"

    @property
    def riscv_gcc_portable_dir(self) -> Path:
        return self.tools_dir / "riscv-gcc"

    @property
    def picotool_portable_dir(self) -> Path:
        return self.tools_dir / "picotool"

    @property
    def espidf_portable_dir(self) -> Path:
        return self.repo_root / ".espidf"

    @property
    def docs_dir(self) -> Path:
        return self.repo_root / self.docs_output_dir

    @property
    def docs_index_html(self) -> Path:
        return self.docs_dir / "html" / "index.html"
