"""The workbench's recipes, TUI menu items, preset checklist, and gate runner.

`RecipeBook` holds named CLI recipes (`--run NAME`). `WorkbenchItem` describes
an entry in the interactive TUI/plain menu (with optional missing-tool /
missing-preset gating and on-demand remediation). `run_gate()` executes a
sequence of named steps fail-fast with timing.
"""

from __future__ import annotations

import time
from dataclasses import dataclass, field
from typing import Any, Callable, Iterator, Optional

from embr.workbench.tools import configure_and_build_preset
from embr.workbench.tui import (
    CheckItem,
    c_cyan,
    c_gray,
    c_green,
    c_red,
    c_yellow,
    pause_after_command,
    tui_multiselect,
)


@dataclass(frozen=True)
class Recipe:
    """One named CLI action: `--run NAME` runs `fn(args)` and returns its exit code."""

    name: str
    help: str
    fn: Callable[[Any], int]


class RecipeBook:
    """The recipes a workbench offers, in the order they were added."""

    def __init__(self, prog: str) -> None:
        self.prog = prog
        self._recipes: dict[str, Recipe] = {}

    def add(self, name: str, help: str, fn: Callable[[Any], int]) -> None:
        if name in self._recipes:
            raise ValueError(f"recipe {name!r} is already in the book")
        self._recipes[name] = Recipe(name, help, fn)

    def __contains__(self, name: object) -> bool:
        return name in self._recipes

    def __iter__(self) -> Iterator[Recipe]:
        return iter(self._recipes.values())

    def names(self) -> list[str]:
        return list(self._recipes)

    def listing(self) -> str:
        width = max((len(n) for n in self._recipes), default=0) + 2
        lines = [f"Recipes for `{self.prog} --run <recipe>`:", ""]
        lines += [f"  {r.name:<{width}}{r.help}" for r in self]
        return "\n".join(lines)

    def run(self, name: str, args: Any) -> int:
        """Run a recipe; 2 if there is none by that name."""
        recipe = self._recipes.get(name)
        if recipe is None:
            print(f"Unknown recipe `{name}`. `{self.prog} --list-recipes` lists them.")
            return 2
        return recipe.fn(args)


@dataclass
class WorkbenchItem:
    """One selectable row in the unified TUI / plain-text workbench menu."""

    key: str
    section: str
    label: str
    description: str
    enabled: bool = True
    missing_presets: list[str] = field(default_factory=list)
    missing_tools: list[str] = field(default_factory=list)
    badge: str = ""
    kind: str = "run"  # "build", "docs", "run"
    on_run: Optional[Callable[[], Any]] = None
    on_disabled: Optional[Callable[[], bool]] = None
    pause_after: bool = True


@dataclass(frozen=True)
class PresetSpec:
    """Metadata for one selectable preset in `interactive_build_checklist()`."""

    name: str
    description: str
    is_built: Callable[[], bool]
    can_build: Callable[[], bool]


def status_pill(label: str, ok: bool, opt: bool = False) -> str:
    """Render a compact status indicator for a workbench header strip."""
    if ok:
        return c_green(f"● {label}")
    return c_yellow(f"○ {label}") if opt else c_gray(f"○ {label}")


def interactive_build_checklist(
    presets: list[PresetSpec],
    active_presets: set[str],
) -> bool:
    """Prompt the user to pick CMake presets to configure & build."""
    items: list[CheckItem] = []
    for spec in presets:
        built = spec.is_built()
        can_build = spec.can_build()
        badge = "[built]" if built else ("[no toolchain]" if not can_build else "[not built]")
        items.append(
            CheckItem(
                key=spec.name,
                label=spec.name,
                detail=spec.description,
                checked=(spec.name in active_presets) and can_build,
                disabled=not can_build,
                status_badge=badge,
            )
        )

    selected = tui_multiselect(
        "Build CMake Presets",
        "Toggle presets with Space, press Enter to configure & compile selected presets.",
        items,
        confirm_label="Build Selected",
    )
    if not selected:
        return False

    all_ok = True
    for preset in selected:
        if not configure_and_build_preset(preset):
            all_ok = False
    pause_after_command()
    return all_ok


def run_gate(steps: list[tuple[str, Callable[[], int]]]) -> int:
    """Run named gate steps in order, stopping at the first non-zero exit code."""
    started = time.monotonic()
    for name, step in steps:
        print(c_cyan(f"\n== gate: {name}"), flush=True)
        if step() != 0:
            print(c_red(f"\n  The gate failed at: {name}"), flush=True)
            return 1
    print(c_green(f"\n  The gate passed ({len(steps)} steps, {time.monotonic() - started:.0f} s)."))
    return 0
