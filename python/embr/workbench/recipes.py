"""The workbench's recipes as plug-ins: each is a name, a line of help and a
function, added to a RecipeBook by Embr or by the product's own script.

    book = RecipeBook("python3 mytool.py")
    book.add("test", "Build and run the unit tests", lambda args: run_tests(args.preset))
    sys.exit(book.run(name, args))
"""

from __future__ import annotations

from dataclasses import dataclass
from typing import Any, Callable, Iterator


@dataclass(frozen=True)
class Recipe:
    """One named action: `--run NAME` runs `fn(args)` and returns its exit code."""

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
