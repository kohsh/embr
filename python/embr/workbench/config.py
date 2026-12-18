"""Immutable configuration for an Embr workbench (`WorkbenchConfig`).

A product constructs one `WorkbenchConfig` describing its repository layout,
CMake presets, pinned portable tool versions, and quality roots, then passes it
to `WorkbenchApp` and the standard recipe packs instead of mutating module-level
globals.
"""

from __future__ import annotations

from dataclasses import dataclass
from pathlib import Path

DEFAULT_RENODE_VERSION = "1.17.1"
DEFAULT_OPENOCD_VERSION = "0.12.0-7"
DEFAULT_EMSDK_VERSION = "7.0.5"
DEFAULT_WINDOWS_SDK_WINGET_ID = "Microsoft.WindowsSDK.10.0.22621"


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
    renode_version: str = DEFAULT_RENODE_VERSION
    openocd_version: str = DEFAULT_OPENOCD_VERSION
    emsdk_version: str = DEFAULT_EMSDK_VERSION
    windows_sdk_winget_id: str = DEFAULT_WINDOWS_SDK_WINGET_ID
    format_roots: tuple[str, ...] = ("src", "tests")
    lint_roots: tuple[str, ...] = ("src", "tests")
    lint_shard_env: str = "EMBR_LINT_SHARD"
    doxyfile: str = "Doxyfile"
    docs_output_dir: str = "build/docs"

    def __post_init__(self) -> None:
        object.__setattr__(self, "repo_root", Path(self.repo_root).resolve())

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
    def docs_dir(self) -> Path:
        return self.repo_root / self.docs_output_dir

    @property
    def docs_index_html(self) -> Path:
        return self.docs_dir / "html" / "index.html"
