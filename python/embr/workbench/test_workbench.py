"""Unit tests for the `embr.workbench` infrastructure (config, prereqs, recipes, packs, app)."""

from __future__ import annotations

import io
import os
import sys
import tempfile
import unittest
from contextlib import redirect_stdout
from pathlib import Path
from unittest import mock

PYTHON_ROOT = Path(__file__).resolve().parents[2]
if str(PYTHON_ROOT) not in sys.path:
    sys.path.insert(0, str(PYTHON_ROOT))

from embr.workbench import (  # noqa: E402
    PrereqRegistry,
    PrereqSpec,
    RecipeBook,
    WorkbenchApp,
    WorkbenchConfig,
    WorkbenchItem,
    run_gate,
)
from embr.workbench.packs.cmake import resolve_build_bundle  # noqa: E402
from embr.workbench.packs.quality import collect_c_cpp_files  # noqa: E402
from embr.workbench.tools import PrereqStatus, current_config, set_config  # noqa: E402


class WorkbenchConfigTest(unittest.TestCase):
    def test_derived_paths_and_tools_binding(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            cfg = WorkbenchConfig(
                repo_root=root,
                title="TestProd",
                prog="python3 testprod.py",
                renode_version="1.99.0",
            )
            set_config(cfg)
            self.assertEqual(current_config(), cfg)
            self.assertEqual(cfg.renode_portable_dir, root / ".renode-portable")
            self.assertEqual(cfg.openocd_portable_dir, root / ".openocd-portable")
            self.assertEqual(cfg.emsdk_portable_dir, root / ".emsdk")
            self.assertEqual(cfg.docs_index_html, root / "build" / "docs" / "html" / "index.html")


class RecipeBookAndGateTest(unittest.TestCase):
    def test_recipe_book_dispatch_and_unknown_exit_code(self) -> None:
        book = RecipeBook("python3 tool.py")
        seen: list[str] = []
        book.add("alpha", "Run alpha", lambda a: (seen.append(a.tag), 0)[1])
        self.assertIn("alpha", book)
        self.assertEqual(book.names(), ["alpha"])
        with self.assertRaises(ValueError):
            book.add("alpha", "Duplicate", lambda _a: 0)

        ns = mock.Mock(tag="ok")
        self.assertEqual(book.run("alpha", ns), 0)
        self.assertEqual(seen, ["ok"])

        buf = io.StringIO()
        with redirect_stdout(buf):
            self.assertEqual(book.run("missing", ns), 2)
        self.assertIn("Unknown recipe `missing`", buf.getvalue())

    def test_run_gate_stops_on_first_failure(self) -> None:
        order: list[str] = []

        def ok_step(name: str) -> int:
            order.append(name)
            return 0

        def bad_step(name: str) -> int:
            order.append(name)
            return 1

        buf = io.StringIO()
        with redirect_stdout(buf):
            rc = run_gate(
                [
                    ("first", lambda: ok_step("first")),
                    ("second", lambda: bad_step("second")),
                    ("third", lambda: ok_step("third")),
                ]
            )
        self.assertEqual(rc, 1)
        self.assertEqual(order, ["first", "second"])
        self.assertIn("failed at: second", buf.getvalue())


class PrereqRegistryTest(unittest.TestCase):
    def test_custom_prereq_check_and_install(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            cfg = WorkbenchConfig(repo_root=Path(tmp), title="Demo", prog="python3 demo.py")
            installed: list[str] = []

            reg = PrereqRegistry()
            reg.add(
                PrereqSpec(
                    key="custom_tool",
                    check=lambda _c, _p: PrereqStatus("custom_tool", "Custom Tool", "core", False),
                    install=lambda c: installed.append(c.title),
                )
            )
            statuses = reg.check_all(cfg)
            self.assertEqual(len(statuses), 1)
            self.assertEqual(statuses[0].key, "custom_tool")
            self.assertFalse(statuses[0].found)

            buf = io.StringIO()
            with redirect_stdout(buf):
                reg.install_keys(cfg, {"custom_tool"})
            self.assertEqual(installed, ["Demo"])

    def test_unknown_standard_key_raises(self) -> None:
        with self.assertRaises(ValueError):
            PrereqRegistry().add_standard(["not_a_real_tool"])


class PacksTest(unittest.TestCase):
    def test_resolve_build_bundle(self) -> None:
        host = ("host-debug", "host-release", "host-asan", "host-tsan")
        fw = ("firmware-debug", "firmware-release")
        self.assertEqual(
            resolve_build_bundle("standard", host_presets=host, firmware_presets=fw),
            ["host-debug", "firmware-debug"],
        )
        self.assertEqual(
            resolve_build_bundle("all", host_presets=host, firmware_presets=fw),
            ["host-debug", "host-release", "firmware-debug", "firmware-release"],
        )
        self.assertEqual(
            resolve_build_bundle("host", host_presets=host, firmware_presets=fw),
            ["host-debug"],
        )
        self.assertEqual(
            resolve_build_bundle("firmware", host_presets=host, firmware_presets=fw),
            ["firmware-debug"],
        )
        self.assertEqual(
            resolve_build_bundle("apps", host_presets=host, firmware_presets=fw, extra_bundles={"apps": ["web", "macos-app"]}),
            ["web", "macos-app"],
        )
        self.assertEqual(
            resolve_build_bundle("host-release, web", host_presets=host, firmware_presets=fw),
            ["host-release", "web"],
        )

    def test_collect_c_cpp_files_honors_ignore(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "src" / "a").mkdir(parents=True)
            (root / "src" / "vendor").mkdir(parents=True)
            (root / "src" / "a" / "foo.c").write_text("int x;\n", encoding="utf-8")
            (root / "src" / "a" / "foo.h").write_text("extern int x;\n", encoding="utf-8")
            (root / "src" / "a" / "readme.md").write_text("hi\n", encoding="utf-8")
            (root / "src" / "vendor" / "gen.c").write_text("int y;\n", encoding="utf-8")
            (root / ".clang-format-ignore").write_text("# comment\nsrc/vendor/*\n", encoding="utf-8")

            found = [p.relative_to(root).as_posix() for p in collect_c_cpp_files(root, ("src",))]
            self.assertEqual(found, ["src/a/foo.c", "src/a/foo.h"])


class WorkbenchAppTest(unittest.TestCase):
    def _make_app(self, root: Path, *, core_ok: bool = True, bare_mode: str = "list") -> WorkbenchApp:
        cfg = WorkbenchConfig(repo_root=root, title="Widget", prog="python3 widget.py")
        reg = PrereqRegistry().add(
            PrereqSpec(
                key="core_tool",
                check=lambda _c, _p: PrereqStatus("core_tool", "Core Tool", "core", core_ok),
            )
        )
        book = RecipeBook(cfg.prog)
        book.add("hello", "Say hello", lambda a: (print(f"hello {a.host_preset}"), 0)[1])
        return WorkbenchApp(
            config=cfg,
            prereqs=reg,
            recipes=book,
            build_items=lambda _hp, _fp, _st: [
                WorkbenchItem(key="hello", section="MAIN", label="Hello", description="Desc")
            ],
            bare_mode=bare_mode,
        )

    def test_cli_list_run_check_and_bare_mode(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            app = self._make_app(Path(tmp), core_ok=True, bare_mode="list")

            buf = io.StringIO()
            with redirect_stdout(buf):
                self.assertEqual(app.main(["--list-recipes", "--no-color"]), 0)
            self.assertIn("hello", buf.getvalue())

            buf = io.StringIO()
            with redirect_stdout(buf):
                self.assertEqual(app.main(["--run", "hello", "--host-preset", "host-release", "--no-color"]), 0)
            self.assertIn("hello host-release", buf.getvalue())

            buf = io.StringIO()
            with redirect_stdout(buf):
                self.assertEqual(app.main(["--check", "--no-color"]), 0)
            self.assertIn("Core Tool", buf.getvalue())

            buf = io.StringIO()
            with redirect_stdout(buf):
                self.assertEqual(app.main(["--no-color"]), 2)
            self.assertIn("Recipes for", buf.getvalue())

    def test_check_fails_when_core_prereq_missing(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            app = self._make_app(Path(tmp), core_ok=False)
            buf = io.StringIO()
            with redirect_stdout(buf):
                self.assertEqual(app.main(["--check", "--no-color"]), 1)

    def test_execute_item_runs_action(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            app = self._make_app(Path(tmp))
            ran: list[bool] = []
            item = WorkbenchItem(
                key="act",
                section="MAIN",
                label="Act",
                description="Run action",
                on_run=lambda: ran.append(True),
                pause_after=False,
            )
            _, refreshed = app.execute_item(item, "host-debug", "firmware-debug", [])
            self.assertTrue(refreshed)
            self.assertEqual(ran, [True])


if __name__ == "__main__":
    os.environ["NO_COLOR"] = "1"
    unittest.main()
