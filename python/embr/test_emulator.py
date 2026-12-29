"""Unit tests for `embr.emulator.compile_models_once` and `embr.emulator.own_settings`."""

from __future__ import annotations

import sys
import tempfile
import unittest
from pathlib import Path

PYTHON_ROOT = Path(__file__).resolve().parents[1]
if str(PYTHON_ROOT) not in sys.path:
    sys.path.insert(0, str(PYTHON_ROOT))

from embr.emulator import compile_models_once, own_settings  # noqa: E402


class CompileModelsOnceTest(unittest.TestCase):
    """The models of a script and of the scripts it includes, built as one file."""

    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.root = Path(self._tmp.name)
        self.out = self.root / "out"
        self.write("models/A.cs", "using System;\nusing Antmicro.Renode.Core;\nnamespace N { class A { } }\n")
        self.write("models/B.cs", "using System;\nnamespace N { class B : A { void F() { using (var x = G()) { } } } }\n")
        self.write("machine.resc", 'mach create "m"\ninclude @models/A.cs\ninclude @models/B.cs\n'
                                   'machine LoadPlatformDescription @board.repl\n'
                                   'macro reset\n"""\n    include @models/A.cs\n"""\n')

    def tearDown(self) -> None:
        self._tmp.cleanup()

    def write(self, name: str, text: str) -> None:
        (self.root / name).parent.mkdir(parents=True, exist_ok=True)
        (self.root / name).write_text(text, encoding="utf-8")

    @staticmethod
    def included(command: str) -> list[str]:
        return Path(command.strip().removeprefix("include @")).read_text(encoding="utf-8").splitlines()

    def test_one_file_for_all_models(self) -> None:
        commands = compile_models_once("$x=@a.bin; include @machine.resc; include @models/A.cs; sysbus.p Step 1; start",
                                       self.root, self.out).split(";")
        # The models where the first one was; the other commands as they were, for Renode's log.
        self.assertEqual(len(commands), 5)
        self.assertEqual(commands[0], "$x=@a.bin")
        self.assertRegex(commands[1], r"^ include @.*/models-\w+\.cs$")
        self.assertRegex(commands[2], r"^ include @.*/script-\w+\.resc$")
        self.assertEqual(commands[3:], [" sysbus.p Step 1", " start"])
        self.assertEqual(self.included(commands[2]), ['mach create "m"', "machine LoadPlatformDescription @board.repl",
                                                      "macro reset", '"""', "    include @models/A.cs", '"""'])
        source = "\n".join(self.included(commands[1]))
        self.assertEqual(source.count("using System;"), 1)
        self.assertLess(source.index("using Antmicro.Renode.Core;"), source.index("class A"))
        self.assertLess(source.index("class A"), source.index("class B"))
        self.assertIn("using (var x = G())", source)

    def test_same_script_same_files(self) -> None:
        first = compile_models_once("include @machine.resc", self.root, self.out)
        self.assertEqual(compile_models_once("include @machine.resc", self.root, self.out), first)
        self.assertEqual(len(list(self.out.iterdir())), 2)

    def test_a_changed_model_is_built_again(self) -> None:
        first = compile_models_once("include @machine.resc", self.root, self.out)
        self.write("models/B.cs", "namespace N { class B { } }\n")
        self.assertNotEqual(compile_models_once("include @machine.resc", self.root, self.out), first)

    def test_without_models_unchanged(self) -> None:
        self.assertEqual(compile_models_once("mach create; start", self.root, self.out), "mach create; start")


class OwnSettingsTest(unittest.TestCase):
    """Settings, and so the monitor's history, of Renode's own for each run."""

    def test_settings_and_history_in_the_folder(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp) / "a"
            args = own_settings(folder)
            self.assertEqual(args, ["--config", str(folder / "renode.config")])
            self.assertIn(f"history-path = {folder / 'history'}", (folder / "renode.config").read_text())

    def test_two_folders_two_histories(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            self.assertNotEqual(own_settings(Path(tmp) / "a"), own_settings(Path(tmp) / "b"))


if __name__ == "__main__":
    unittest.main()
