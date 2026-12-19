"""Embr's workbench infrastructure: configuration, prerequisites, recipes, packs, TUI, and app shell."""

from embr.workbench.app import WorkbenchApp
from embr.workbench.config import BoardPresetSpec, WorkbenchConfig
from embr.workbench.prereqs import STANDARD_PREREQ_KEYS, PrereqRegistry, PrereqSpec
from embr.workbench.recipes import (
    PresetSpec,
    Recipe,
    RecipeBook,
    WorkbenchItem,
    interactive_build_checklist,
    run_gate,
    status_pill,
)

__all__ = [
    "BoardPresetSpec",
    "PresetSpec",
    "PrereqRegistry",
    "PrereqSpec",
    "Recipe",
    "RecipeBook",
    "STANDARD_PREREQ_KEYS",
    "WorkbenchApp",
    "WorkbenchConfig",
    "WorkbenchItem",
    "interactive_build_checklist",
    "run_gate",
    "status_pill",
]
