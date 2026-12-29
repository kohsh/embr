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
    BoardPresetSpec,
    PrereqRegistry,
    PrereqSpec,
    RecipeBook,
    WorkbenchApp,
    WorkbenchConfig,
    WorkbenchItem,
    run_gate,
)
from embr.workbench import tools  # noqa: E402
from embr.workbench.packs.cmake import resolve_build_bundle, run_ctest  # noqa: E402
from embr.workbench.packs.quality import collect_c_cpp_files, run_format  # noqa: E402
from embr.workbench.tools import (  # noqa: E402
    IS_WINDOWS,
    PrereqStatus,
    build_child_env,
    current_config,
    find_espidf,
    find_ninja,
    find_picotool,
    find_qemu_esp,
    find_riscv_toolchain,
    set_config,
)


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
            self.assertEqual(cfg.tools_dir, root / ".tools")
            self.assertEqual(cfg.riscv_gcc_portable_dir, root / ".tools" / "riscv-gcc")
            self.assertEqual(cfg.picotool_portable_dir, root / ".tools" / "picotool")
            self.assertEqual(cfg.espidf_portable_dir, root / ".espidf")
            self.assertEqual(cfg.docs_index_html, root / "build" / "docs" / "html" / "index.html")

    def test_board_preset_lookup(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            b1 = BoardPresetSpec(
                name="f411",
                label="Black Pill F411",
                firmware_debug_preset="firmware-debug",
                firmware_release_preset="firmware-release",
            )
            b2 = BoardPresetSpec(
                name="g474",
                label="WeAct G474",
                firmware_debug_preset="firmware-g474-debug",
                firmware_release_preset="firmware-g474-release",
                required_prereqs=("arm_gcc",),
            )
            cfg = WorkbenchConfig(
                repo_root=Path(tmp),
                boards=(b1, b2),
                default_board="f411",
            )
            self.assertEqual(cfg.find_board("f411"), b1)
            self.assertEqual(cfg.find_board("g474"), b2)
            self.assertIsNone(cfg.find_board("unknown"))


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

    def test_multi_mcu_standard_prereqs_probe_repo_local_dirs(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            cfg = WorkbenchConfig(repo_root=root, title="Multi", prog="python3 multi.py")
            set_config(cfg)

            # Create synthetic repo-local tools under .tools/ and .espidf/
            exe_sfx = ".exe" if IS_WINDOWS else ""
            riscv_gcc = root / ".tools" / "riscv-gcc" / "bin" / f"riscv-none-elf-gcc{exe_sfx}"
            riscv_gcc.parent.mkdir(parents=True)
            riscv_gcc.write_text("", encoding="utf-8")

            picotool = root / ".tools" / "picotool" / f"picotool{exe_sfx}"
            picotool.parent.mkdir(parents=True)
            picotool.write_text("", encoding="utf-8")

            idf_py = root / ".espidf" / "esp-idf" / "tools" / "idf.py"
            idf_py.parent.mkdir(parents=True)
            idf_py.write_text("", encoding="utf-8")
            (root / ".espidf" / "tools").mkdir(parents=True)

            qemu = (
                root
                / ".espidf"
                / "tools"
                / "tools"
                / "qemu-xtensa"
                / "esp_develop_9.0.0"
                / "qemu"
                / "bin"
                / f"qemu-system-xtensa{exe_sfx}"
            )
            qemu.parent.mkdir(parents=True)
            qemu.write_text("", encoding="utf-8")

            with mock.patch.dict(os.environ, {}, clear=False):
                os.environ.pop("EMBR_RISCV_TOOLCHAIN_PATH", None)
                os.environ.pop("IDF_PATH", None)
                os.environ.pop("IDF_TOOLS_PATH", None)

                self.assertEqual(find_riscv_toolchain("")[0], str(riscv_gcc))
                self.assertEqual(find_picotool(""), str(picotool))
                self.assertEqual(find_espidf(), (root / ".espidf" / "esp-idf", root / ".espidf" / "tools"))
                self.assertEqual(find_qemu_esp(""), str(qemu))

                child_env = build_child_env()
                self.assertEqual(child_env.get("IDF_PATH"), str(root / ".espidf" / "esp-idf"))
                self.assertEqual(child_env.get("IDF_TOOLS_PATH"), str(root / ".espidf" / "tools"))
                self.assertIn(str(riscv_gcc.parent), child_env.get("PATH", ""))

                reg = PrereqRegistry().add_standard(("ninja", "riscv_gcc", "picotool", "esp_idf", "qemu_esp", "renode"))
                with mock.patch("embr.workbench.prereqs.cmd_version", return_value="1.0.0"):
                    statuses = {s.key: s for s in reg.check_all(cfg)}
                for key in ("riscv_gcc", "picotool", "esp_idf", "qemu_esp"):
                    self.assertTrue(statuses[key].found, f"expected {key} to be found")
                    self.assertEqual(statuses[key].category, "optional")
                self.assertIn("multi-MCU emulator", statuses["renode"].name)
                self.assertNotIn("STM32", statuses["renode"].name)
                self.assertEqual(statuses["ninja"].category, "optional")

                # Verify find_ninja also discovers ESP-IDF's bundled ninja
                idf_ninja = root / ".espidf" / "tools" / "tools" / "ninja" / "1.12.1" / "ninja"
                idf_ninja.parent.mkdir(parents=True)
                idf_ninja.write_text("", encoding="utf-8")
                with mock.patch("embr.workbench.tools.IS_MACOS", False), mock.patch("embr.workbench.tools.IS_WINDOWS", False):
                    self.assertEqual(find_ninja(""), str(idf_ninja))


@unittest.skipIf(os.name == "nt", "the stand-in tools are shell scripts")
class ToolVersionTest(unittest.TestCase):
    """Tools that are too old count as missing, and the project's own copies win."""

    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.root = Path(self._tmp.name).resolve()
        self.addCleanup(self._tmp.cleanup)
        self.before = tools.current_config()
        self.addCleanup(lambda: tools.set_config(self.before))
        self.config = WorkbenchConfig(repo_root=self.root)
        tools.set_config(self.config)
        patched = mock.patch.dict(os.environ, {"PATH": f"{self.root / 'path'}:/usr/bin:/bin", "EMSDK": "",
                                               "EMBR_CLANG_FORMAT": "", "EMBR_CLANG_TIDY": ""})
        patched.start()
        self.addCleanup(patched.stop)
        mac = mock.patch.object(tools, "IS_MACOS", False)  # Or Homebrew's come first
        mac.start()
        self.addCleanup(mac.stop)

    def tool(self, path: str, output: str) -> Path:
        file = self.root / path
        file.parent.mkdir(parents=True, exist_ok=True)
        file.write_text(f"#!/bin/sh\ncat <<'X'\n{output}\nX\n", encoding="utf-8")
        file.chmod(0o755)
        return file

    def status(self, key: str) -> PrereqStatus:
        registry = PrereqRegistry().add_standard()
        return next(s for s in registry.check_all(self.config) if s.key == key)

    def test_old_clang_tools_are_a_problem_and_new_ones_are_not(self) -> None:
        self.tool("path/clang-format", "Ubuntu clang-format version 18.1.3 (1ubuntu1)")
        self.tool("path/clang-tidy", "LLVM (http://llvm.org/):\n  LLVM version 18.1.3")
        status = self.status("llvm")
        self.assertFalse(status.found)
        self.assertIn("clang-format 18 is too old (need 23)", status.version)
        self.assertIn("clang-tidy 18 is too old (need 23)", status.version)

        own = self.tool(".tools/llvm/bin/clang-format", "clang-format version 23.1.5")
        self.tool(".tools/llvm/bin/clang-tidy", "LLVM (http://llvm.org/):\n  LLVM version 24.1.0")
        self.assertTrue(self.status("llvm").found, "the same or a newer major version")
        self.assertEqual(tools.find_llvm_tool("clang-format"), str(own))

    def test_formatting_stops_at_an_old_clang_format(self) -> None:
        self.tool("path/clang-format", "clang-format version 18.1.3")
        output = io.StringIO()
        with redirect_stdout(output):
            self.assertEqual(run_format(self.config, check_only=True), 1)
        self.assertIn("too old", output.getvalue())

    def test_old_doxygen_is_a_problem(self) -> None:
        self.tool("path/dot", "dot")
        self.tool("path/doxygen", "1.9.8")
        self.assertIn("doxygen 1.9.8 is too old", self.status("docs").version)
        self.tool("path/doxygen", "1.18.0 (abcdef)")
        self.assertTrue(self.status("docs").found)

    def test_emsdks_node_replaces_an_old_one(self) -> None:
        self.tool("path/emcc", "shared:INFO: (Emscripten: Running sanity checks)\nemcc 7.0.5")
        self.tool("path/node", "v18.19.1")
        status = self.status("web")
        self.assertFalse(status.found)
        self.assertIn("emcc 7.0.5, node v18.19.1 is too old (need 22)", status.version)
        newer = self.tool(".emsdk/node/24.19.0_64bit/bin/node", "v24.19.0")
        self.assertTrue(self.status("web").found)
        self.assertTrue(tools.build_child_env()["PATH"].startswith(str(newer.parent)))

    def test_ctest_needs_a_build(self) -> None:
        output = io.StringIO()
        with redirect_stdout(output):
            self.assertEqual(run_ctest(self.config, "host-debug"), 1)
        self.assertIn("isn't built yet", output.getvalue())


class ToolchainChecksumTest(unittest.TestCase):
    def test_each_riscv_archive_has_a_checksum(self) -> None:
        for plat in ("linux-arm64.tar.gz", "linux-x64.tar.gz", "darwin-arm64.tar.gz", "darwin-x64.tar.gz",
                     "win32-x64.zip"):
            asset = f"xpack-riscv-none-elf-gcc-{tools.RISCV_GCC_VERSION}-{plat}"
            self.assertRegex(tools.riscv_gcc_sha256(asset), r"^[0-9a-f]{64}$", asset)

    def test_an_unknown_archive_has_none(self) -> None:
        with self.assertRaises(RuntimeError):
            tools.riscv_gcc_sha256("xpack-riscv-none-elf-gcc-0.0.0-1-win32-x64.zip")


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
        boards = (
            BoardPresetSpec("b1", "B1", "fw-b1-debug", "fw-b1-release"),
            BoardPresetSpec("b2", "B2", "fw-b2-debug", "fw-b2-release"),
        )
        self.assertEqual(
            resolve_build_bundle("firmware-all", host_presets=host, firmware_presets=fw, boards=boards),
            ["fw-b1-debug", "fw-b1-release", "fw-b2-debug", "fw-b2-release"],
        )
        self.assertEqual(
            resolve_build_bundle("firmware-all", host_presets=host, firmware_presets=fw),
            ["firmware-debug", "firmware-release"],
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

    def test_board_cli_selection_and_interactive_switch(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            boards = (
                BoardPresetSpec("f411", "Black Pill F411", "fw-f411-debug", "fw-f411-release"),
                BoardPresetSpec("g474", "WeAct G474", "fw-g474-debug", "fw-g474-release"),
            )
            cfg = WorkbenchConfig(
                repo_root=Path(tmp),
                title="MultiBoard",
                prog="python3 multiboard.py",
                firmware_presets=("fw-f411-debug", "fw-f411-release", "fw-g474-debug", "fw-g474-release"),
                default_firmware_preset="fw-f411-debug",
                boards=boards,
                default_board="f411",
            )
            reg = PrereqRegistry()
            seen: list[tuple[str, str]] = []
            book = RecipeBook(cfg.prog)
            book.add("show", "Show active board", lambda a: (seen.append((a.board, a.firmware_preset)), 0)[1])
            app = WorkbenchApp(
                config=cfg,
                prereqs=reg,
                recipes=book,
                build_items=lambda _hp, _fp, _st: [
                    WorkbenchItem(key="show", section="MAIN", label="Show", description="Desc")
                ],
                startup_prereq_check=False,
            )

            buf = io.StringIO()
            with redirect_stdout(buf):
                self.assertEqual(app.main(["--board", "g474", "--run", "show", "--no-color"]), 0)
            self.assertEqual(seen, [("g474", "fw-g474-debug")])
            self.assertEqual(app.active_board, "g474")

            # Verify --build firmware-all invokes configure_and_build_preset for every board preset
            built: list[str] = []
            with mock.patch("embr.workbench.app.configure_and_build_preset", side_effect=lambda p: (built.append(p), True)[1]):
                self.assertEqual(app.main(["--build", "firmware-all", "--no-color"]), 0)
            self.assertEqual(built, ["fw-f411-debug", "fw-f411-release", "fw-g474-debug", "fw-g474-release"])

            # Verify plain-mode 'm' hotkey switches board and updates header bar
            app.active_board = "f411"
            plain_out = io.StringIO()
            with mock.patch("builtins.input", side_effect=["m", "2", "0"]), redirect_stdout(plain_out):
                self.assertEqual(app.main(["--menu", "--plain", "--no-color"]), 0)
            rendered = plain_out.getvalue()
            self.assertIn("[host-debug | fw-f411-debug | f411]", rendered)
            self.assertIn("[host-debug | fw-g474-debug | g474]", rendered)


class EspIdfGithubEnvTest(unittest.TestCase):
    """export_espidf_github_env(): the job environment from idf_tools.py's export."""

    def test_writes_variables_and_own_path_entries_without_msystem(self) -> None:
        from embr.workbench import tools

        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            portable = root / ".espidf"
            own = portable / "tools" / "xtensa" / "bin"
            exported = os.pathsep.join([str(own), "/usr/bin"])
            seen: dict[str, dict[str, str]] = {}

            def fake_run(cmd, **kwargs):  # type: ignore[no-untyped-def]
                seen["env"] = kwargs["env"]
                out = f"PATH={exported}\nESP_ROM_ELF_DIR=/roms\nIDF_DEACTIVATE_FILE_PATH=/x\n"
                return mock.Mock(returncode=0, stdout=out, stderr="")

            genv, gpath = root / "env", root / "path"
            environ = {"GITHUB_ENV": str(genv), "GITHUB_PATH": str(gpath), "MSYSTEM": "MINGW64"}
            with (
                mock.patch.object(tools, "ESPIDF_PORTABLE_DIR", portable),
                mock.patch.object(tools.subprocess, "run", fake_run),
                mock.patch.dict(os.environ, environ),
            ):
                self.assertTrue(tools.export_espidf_github_env())
            self.assertNotIn("MSYSTEM", seen["env"])
            lines = genv.read_text(encoding="utf-8").splitlines()
            self.assertIn(f"IDF_PATH={portable / 'esp-idf'}", lines)
            self.assertIn("ESP_ROM_ELF_DIR=/roms", lines)
            self.assertFalse(any(line.startswith("IDF_DEACTIVATE_FILE_PATH") for line in lines))
            self.assertEqual(gpath.read_text(encoding="utf-8").splitlines(), [str(own)])


if __name__ == "__main__":
    os.environ["NO_COLOR"] = "1"
    unittest.main()
