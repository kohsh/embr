"""Composable built-in recipe packs for Embr workbenches (`cmake`, `quality`)."""

from embr.workbench.packs.cmake import (
    build_and_test_ninja,
    build_preset,
    register_cmake_recipes,
    resolve_build_bundle,
    run_ctest,
)
from embr.workbench.packs.quality import (
    collect_c_cpp_files,
    register_quality_recipes,
    run_docs,
    run_format,
    run_lint,
)

__all__ = [
    "build_and_test_ninja",
    "build_preset",
    "collect_c_cpp_files",
    "register_cmake_recipes",
    "register_quality_recipes",
    "resolve_build_bundle",
    "run_ctest",
    "run_docs",
    "run_format",
    "run_lint",
]
