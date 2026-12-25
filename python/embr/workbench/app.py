"""Generic keyboard-driven TUI & CLI workbench shell (`WorkbenchApp`).

A product wires a `WorkbenchConfig`, a `PrereqRegistry`, a `RecipeBook`, and a
callback that builds its `WorkbenchItem` list for the active presets.
`WorkbenchApp` supplies the standard CLI (`--run`, `--list-recipes`, `--check`,
`--build`, `--menu`, `--plain`, `--no-color`, `--yes`, `--skip-install`), the
scrollable alternate-screen TUI with on-demand build/install remediation for
grayed-out items, and the numbered plain-text fallback.
"""

from __future__ import annotations

import argparse
import platform
import signal
import sys
from typing import Callable, Mapping, Optional, Sequence

from embr.workbench.config import BoardPresetSpec, WorkbenchConfig
from embr.workbench.packs.cmake import resolve_build_bundle
from embr.workbench.prereqs import PrereqRegistry
from embr.workbench.recipes import (
    PresetSpec,
    RecipeBook,
    WorkbenchItem,
    interactive_build_checklist,
)
from embr.workbench.tools import (
    ARCH,
    PrereqStatus,
    configure_and_build_preset,
    print_prereq_table,
    set_config,
)
from embr.workbench.tui import (
    Style,
    TuiScreen,
    c_bold,
    c_cyan,
    c_dim,
    c_gray,
    c_green,
    c_purple,
    c_yellow,
    clip_plain,
    pause_after_command,
    read_key,
    term_size,
    tui_confirm,
)

BuildItemsFn = Callable[[str, str, list[PrereqStatus]], list[WorkbenchItem]]
RenderStatusFn = Callable[[str, str, list[PrereqStatus]], list[str]]
PresetSpecsFn = Callable[[str, str, list[PrereqStatus]], list[PresetSpec]]
TogglePresetsFn = Callable[[str, str], tuple[str, str]]
ExecuteFallbackFn = Callable[[WorkbenchItem, str, str, list[PrereqStatus]], tuple[list[PrereqStatus], bool]]


def default_toggle_presets(host_preset: str, fw_preset: str) -> tuple[str, str]:
    """Toggle between Debug and Release host/firmware preset pairs."""
    if host_preset == "host-debug":
        return "host-release", ("firmware-release" if fw_preset else "")
    return "host-debug", ("firmware-debug" if fw_preset else "")


class WorkbenchApp:
    """Reusable CLI + keyboard TUI workbench host for Embr and Embr-based products."""

    def __init__(
        self,
        *,
        config: WorkbenchConfig,
        prereqs: PrereqRegistry,
        recipes: RecipeBook,
        build_items: Optional[BuildItemsFn] = None,
        render_status: Optional[RenderStatusFn] = None,
        preset_specs: Optional[PresetSpecsFn] = None,
        execute_fallback: Optional[ExecuteFallbackFn] = None,
        extra_bundles: Optional[Mapping[str, Sequence[str]]] = None,
        has_firmware_presets: bool = True,
        startup_prereq_check: bool = True,
        bare_mode: str = "tui",  # "tui" or "list"
        preset_arg_name: str = "--host-preset",
        toggle_presets: TogglePresetsFn = default_toggle_presets,
        configure_parser: Optional[Callable[[argparse.ArgumentParser], None]] = None,
        description: str = "",
        epilog: str = "",
    ) -> None:
        self.config = config
        self.prereqs = prereqs
        self.recipes = recipes
        self.build_items = build_items
        self.render_status = render_status
        self.preset_specs = preset_specs
        self.execute_fallback = execute_fallback
        self.extra_bundles = extra_bundles
        self.has_firmware_presets = has_firmware_presets
        self.startup_prereq_check = startup_prereq_check
        self.bare_mode = bare_mode
        self.preset_arg_name = preset_arg_name
        self.toggle_presets = toggle_presets
        self.configure_parser = configure_parser
        self.description = description or f"{config.title} — Unified Build & Launch Workbench"
        self.epilog = epilog
        self.active_board: str = config.default_board or (config.boards[0].name if config.boards else "")

    def build_parser(self) -> argparse.ArgumentParser:
        parser = argparse.ArgumentParser(
            description=self.description,
            formatter_class=argparse.RawDescriptionHelpFormatter,
            epilog=self.epilog or None,
        )
        parser.add_argument("--check", action="store_true", help="Check prerequisites and exit")
        parser.add_argument(
            "--build",
            nargs="?",
            const="standard",
            metavar="BUNDLE",
            help="Build preset bundle (standard, all, everything, host, firmware, firmware-all, or comma list) and exit",
        )
        parser.add_argument(
            "--menu",
            action="store_true",
            help="Open unified workbench directly (skip startup missing-prereq screen)",
        )
        parser.add_argument("--run", metavar="RECIPE", help="Run a named recipe directly (see --list-recipes)")
        parser.add_argument("--list-recipes", action="store_true", help="List all named recipes for --run")

        host_dest = "preset" if self.preset_arg_name == "--preset" else "host_preset"
        parser.add_argument(
            self.preset_arg_name,
            dest=host_dest,
            default=self.config.default_host_preset,
            choices=list(self.config.host_presets),
            help=f"Active host CMake preset (default: {self.config.default_host_preset})",
        )
        if self.has_firmware_presets and self.config.firmware_presets:
            parser.add_argument(
                "--firmware-preset",
                default=None,
                choices=list(self.config.firmware_presets),
                help=f"Active firmware CMake preset (default: {self.config.default_firmware_preset})",
            )
        if self.config.boards:
            default_board = self.config.default_board or self.config.boards[0].name
            board_choices = [b.name for b in self.config.boards]
            if "all" not in board_choices:
                board_choices.append("all")
            parser.add_argument(
                "--board",
                default=default_board,
                choices=board_choices,
                help=f"Active target board (default: {default_board})",
            )
        parser.add_argument(
            "--skip-install",
            action="store_true",
            help="Skip startup prerequisite installer prompt",
        )
        parser.add_argument(
            "--yes",
            "-y",
            action="store_true",
            help="Auto-confirm prerequisite installation prompts",
        )
        parser.add_argument(
            "--plain",
            action="store_true",
            help="Disable keyboard TUI and use plain numbered prompts",
        )
        parser.add_argument("--no-color", action="store_true", help="Disable ANSI terminal colors")
        if self.configure_parser is not None:
            self.configure_parser(parser)
        return parser

    def _active_presets_label(self, host_preset: str, fw_preset: str, board: str = "") -> str:
        parts = [p for p in (host_preset, fw_preset, board) if p]
        return " | ".join(parts)

    def _board_fw_preset(self, board_name: str, host_preset: str) -> str:
        spec = self.config.find_board(board_name) if board_name else None
        if spec is None:
            return self.config.default_firmware_preset if self.has_firmware_presets else ""
        if "release" in host_preset:
            return spec.firmware_release_preset or spec.firmware_debug_preset
        return spec.firmware_debug_preset or spec.firmware_release_preset

    def _toggle_with_board(self, host_preset: str, fw_preset: str, board_name: str) -> tuple[str, str]:
        next_hp, next_fp = self.toggle_presets(host_preset, fw_preset)
        if board_name and self.config.find_board(board_name) is not None and self.has_firmware_presets:
            next_fp = self._board_fw_preset(board_name, next_hp)
        return next_hp, next_fp

    def switch_board(self, board_name: str, host_preset: str, fw_preset: str) -> tuple[str, str]:
        """Update `active_board` and return `(board_name, resolved_fw_preset)`."""
        spec = self.config.find_board(board_name)
        if spec is None:
            return self.active_board, fw_preset
        self.active_board = spec.name
        if self.has_firmware_presets:
            return spec.name, self._board_fw_preset(spec.name, host_preset)
        return spec.name, fw_preset

    def _choose_board(self, current_board: str) -> Optional[str]:
        boards: tuple[BoardPresetSpec, ...] = self.config.boards
        if not boards:
            return None
        if not Style.tui_enabled:
            print("\n=== Switch Target Board ===")
            for idx, b in enumerate(boards, 1):
                mark = "*" if b.name == current_board else " "
                print(f"  [{idx}] {mark} {b.name:<24} {b.label}")
            try:
                raw = input("Select board number (Enter to keep current): ").strip()
            except (EOFError, KeyboardInterrupt):
                return None
            if raw.isdigit():
                i = int(raw) - 1
                if 0 <= i < len(boards):
                    return boards[i].name
            return None

        cur = next((i for i, b in enumerate(boards) if b.name == current_board), 0)
        with TuiScreen() as scr:
            while True:
                w, _ = term_size()
                box_w = min(w - 2, 92)
                lines = [
                    " " + c_cyan("=" * box_w),
                    "  " + c_bold("Switch Target Board"),
                    "  " + c_dim("Select the active firmware board target."),
                    " " + c_cyan("=" * box_w),
                    "",
                ]
                for idx, b in enumerate(boards):
                    is_cur = idx == cur
                    mark = "*" if b.name == current_board else " "
                    plain_row = f"  {mark} {b.name:<24} {b.label}"
                    padded = clip_plain(plain_row, box_w).ljust(box_w)
                    if is_cur:
                        lines.append(" " + Style.wrap(Style.BG_SEL + Style.FG_WHT + Style.BOLD, padded))
                    else:
                        lines.append(f"   {c_green(mark) if mark == '*' else ' '} {c_bold(f'{b.name:<24}')} {c_dim(b.label)}")
                lines += [
                    "",
                    " " + c_cyan("-" * box_w),
                    "  " + c_dim("↑/↓ (k↑ j↓): move  |  Enter: select  |  Esc: cancel"),
                ]
                scr.render(lines)
                k = read_key()
                if k in ("UP", "k"):
                    cur = (cur - 1) % len(boards)
                elif k in ("DOWN", "j"):
                    cur = (cur + 1) % len(boards)
                elif k == "ENTER":
                    return boards[cur].name
                elif k in ("ESC", "q", "Q", "CTRL_C"):
                    return None

    def execute_item(
        self,
        item: WorkbenchItem,
        host_preset: str,
        fw_preset: str,
        statuses: list[PrereqStatus],
    ) -> tuple[list[PrereqStatus], bool]:
        """Run item, offering build/install remediation when it is grayed out."""
        set_config(self.config)
        if not item.enabled:
            if item.missing_tools:
                if tui_confirm(
                    "Missing Prerequisite Tool(s)",
                    [
                        f"'{item.label}' requires: {', '.join(item.missing_tools)}",
                        "",
                        "Open the Prerequisites & Platform Auto-Installer now?",
                    ],
                    yes_label="Open Installer",
                    no_label="Back",
                ):
                    statuses = self.prereqs.interactive_manage(self.config, statuses)
                return statuses, True

            if item.missing_presets:
                if tui_confirm(
                    "Target Not Built Yet",
                    [
                        f"'{item.label}' requires built artifacts from: {', '.join(item.missing_presets)}",
                        "",
                        "Configure & build the missing preset(s) now and then launch?",
                    ],
                    yes_label="Build & Launch",
                    no_label="Back",
                ):
                    for preset in item.missing_presets:
                        if not configure_and_build_preset(preset):
                            pause_after_command()
                            return statuses, True
                    # Fall through to execute the action now that targets are built.
                else:
                    return statuses, False
            elif item.on_disabled is not None:
                refreshed = item.on_disabled()
                return statuses, refreshed
            else:
                return statuses, False

        if item.on_run is not None:
            item.on_run()
            if item.pause_after:
                pause_after_command()
            return statuses, True

        if item.key == "prereqs":
            return self.prereqs.interactive_manage(self.config, statuses), True

        if item.key == "build_checklist" and self.preset_specs is not None:
            specs = self.preset_specs(host_preset, fw_preset, statuses)
            active = {p for p in (host_preset, fw_preset) if p}
            interactive_build_checklist(specs, active)
            return statuses, True

        if self.execute_fallback is not None:
            return self.execute_fallback(item, host_preset, fw_preset, statuses)

        return statuses, True

    def run_plain(self, host_preset: str, fw_preset: str, statuses: list[PrereqStatus]) -> int:
        """Numbered-menu fallback when stdin/stdout is not a TTY or `--plain` is passed."""
        assert self.build_items is not None
        board = self.active_board
        while True:
            items = self.build_items(host_preset, fw_preset, statuses)
            print()
            print("=" * 78)
            print(f"  {self.config.title} — Unified Workbench  [{self._active_presets_label(host_preset, fw_preset, board)}]")
            print("=" * 78)
            if self.render_status is not None:
                for line in self.render_status(host_preset, fw_preset, statuses):
                    print(line)
            last_sec = ""
            for idx, it in enumerate(items, 1):
                if it.section != last_sec:
                    print(f"\n  {it.section}")
                    last_sec = it.section
                mark = "●" if it.enabled else "○"
                tag = f" [{it.badge}]" if it.badge else ""
                print(f"   [{idx:2d}] {mark} {it.label}{tag}")
            board_hint = "   [ m] Switch board" if self.config.boards else ""
            print(f"\n   [ t] Toggle Debug/Release preset{board_hint}   [ 0] Exit")
            try:
                ans = input("\n? Select option [0]: ").strip().lower()
            except (EOFError, KeyboardInterrupt):
                return 0
            if ans in ("", "0", "q", "quit", "exit"):
                return 0
            if ans == "t":
                host_preset, fw_preset = self._toggle_with_board(host_preset, fw_preset, board)
                continue
            if ans == "m" and self.config.boards:
                chosen = self._choose_board(board)
                if chosen:
                    board, fw_preset = self.switch_board(chosen, host_preset, fw_preset)
                continue
            if ans.isdigit():
                i = int(ans) - 1
                if 0 <= i < len(items):
                    statuses, _ = self.execute_item(items[i], host_preset, fw_preset, statuses)

    def run_tui(self, host_preset: str, fw_preset: str, statuses: list[PrereqStatus]) -> int:
        """Full-screen keyboard-driven workbench (falls back to `run_plain()` off a TTY)."""
        assert self.build_items is not None
        if not Style.tui_enabled:
            return self.run_plain(host_preset, fw_preset, statuses)

        cur = 0
        board = self.active_board
        while True:
            items = self.build_items(host_preset, fw_preset, statuses)
            if not items:
                return 0
            cur = max(0, min(cur, len(items) - 1))

            chosen_item: Optional[WorkbenchItem] = None
            action_shortcut: Optional[str] = None
            scroll_top = 0

            with TuiScreen() as scr:
                while True:
                    w, h = term_size()
                    box_w = min(w - 2, 108)
                    status_lines = (
                        self.render_status(host_preset, fw_preset, statuses)
                        if self.render_status is not None
                        else []
                    )

                    header = [
                        " " + c_cyan("=" * box_w),
                        "  "
                        + c_bold(f"{self.config.title} — Unified Build & Launch Workbench")
                        + "   "
                        + c_dim(f"[{self._active_presets_label(host_preset, fw_preset, board)}]  ({platform.system()} {ARCH})"),
                        " " + c_cyan("-" * box_w),
                        *status_lines,
                        " " + c_cyan("=" * box_w),
                    ]

                    display_rows: list[tuple[Optional[int], str]] = []
                    last_sec = ""
                    cur_row_idx = 0
                    for idx, it in enumerate(items):
                        if it.section != last_sec:
                            if last_sec:
                                display_rows.append((None, ""))
                            display_rows.append((None, "  " + c_purple(it.section)))
                            last_sec = it.section
                        if idx == cur:
                            cur_row_idx = len(display_rows)

                        badge_txt = f"[{it.badge}]" if it.badge else ""
                        if it.enabled:
                            icon = "◆" if it.kind in ("build", "docs") else "●"
                        else:
                            icon = "○"

                        left_plain = f"    {icon} {it.label}"
                        pad_len = max(2, box_w - len(left_plain) - len(badge_txt) - 2)
                        full_plain = f"{left_plain}{' ' * pad_len}{badge_txt}"
                        if len(full_plain) > box_w:
                            full_plain = clip_plain(full_plain, box_w)

                        if idx == cur:
                            if it.enabled:
                                row_str = " " + Style.wrap(
                                    Style.BG_SEL + Style.FG_WHT + Style.BOLD, full_plain.ljust(box_w)
                                )
                            else:
                                row_str = " " + Style.wrap(
                                    Style.BG_DIM + Style.GRAY + Style.BOLD, full_plain.ljust(box_w)
                                )
                        else:
                            if not it.enabled:
                                row_str = " " + c_gray(full_plain)
                            else:
                                ic_col = c_cyan(icon) if it.kind in ("build", "docs") else c_green(icon)
                                bdg_col = (
                                    c_yellow(badge_txt)
                                    if it.badge in ("recommended", "missing items")
                                    else (c_green(badge_txt) if it.badge.startswith("ready") else c_dim(badge_txt))
                                )
                                row_str = f"     {ic_col} {it.label}{' ' * pad_len}{bdg_col}"

                        display_rows.append((idx, row_str))

                    sel_item = items[cur]
                    if sel_item.enabled:
                        raw_desc = f"  {sel_item.label} — {sel_item.description}"
                        desc_clipped = clip_plain(raw_desc, box_w)
                        sep_idx = desc_clipped.find(" — ")
                        if sep_idx != -1:
                            desc_line = c_bold(desc_clipped[:sep_idx]) + c_dim(desc_clipped[sep_idx:])
                        else:
                            desc_line = c_bold(desc_clipped)
                    else:
                        raw_desc = (
                            f"  Grayed out ({sel_item.badge}) — press Enter to build/install missing requirement(s) now."
                        )
                        desc_clipped = clip_plain(raw_desc, box_w)
                        sep_idx = desc_clipped.find(" — ")
                        if sep_idx != -1:
                            desc_line = c_yellow(desc_clipped[:sep_idx]) + c_dim(desc_clipped[sep_idx:])
                        else:
                            desc_line = c_yellow(desc_clipped)

                    shortcuts = "↑/↓ (k↑ j↓): move | Enter: run | Tab: Debug↔Release"
                    if self.config.boards:
                        shortcuts += " | m: board"
                    if self.preset_specs is not None:
                        shortcuts += " | b: build"
                    shortcuts += " | p: prereqs | q: quit"
                    footer = [
                        " " + c_cyan("-" * box_w),
                        desc_line,
                        "  " + c_dim(shortcuts),
                    ]

                    avail_rows = max(5, h - len(header) - len(footer) - 1)
                    if cur_row_idx < scroll_top:
                        scroll_top = max(0, cur_row_idx - 1)
                    elif cur_row_idx >= scroll_top + avail_rows:
                        scroll_top = cur_row_idx - avail_rows + 2
                    max_scroll = max(0, len(display_rows) - avail_rows)
                    scroll_top = max(0, min(scroll_top, max_scroll))
                    visible_slice = [r for _, r in display_rows[scroll_top : scroll_top + avail_rows]]

                    if max_scroll > 0:
                        up_ind = "▲" if scroll_top > 0 else " "
                        dn_ind = "▼" if scroll_top < max_scroll else " "
                        footer[0] = " " + c_cyan("-" * (box_w - 14)) + c_dim(f" [scroll {up_ind}/{dn_ind}] ")

                    scr.render(header + visible_slice + footer)

                    k = read_key()
                    if k in ("UP", "k"):
                        cur = (cur - 1) % len(items)
                    elif k in ("DOWN", "j"):
                        cur = (cur + 1) % len(items)
                    elif k == "HOME":
                        cur = 0
                    elif k == "END":
                        cur = len(items) - 1
                    elif k == "PGUP":
                        cur = max(0, cur - 5)
                    elif k == "PGDN":
                        cur = min(len(items) - 1, cur + 5)
                    elif k == "TAB":
                        host_preset, fw_preset = self._toggle_with_board(host_preset, fw_preset, board)
                        items = self.build_items(host_preset, fw_preset, statuses)
                    elif k in ("m", "M") and self.config.boards:
                        action_shortcut = "switch_board"
                        break
                    elif k in ("b", "B") and self.preset_specs is not None:
                        action_shortcut = "build_checklist"
                        break
                    elif k in ("p", "P"):
                        action_shortcut = "prereqs"
                        break
                    elif k == "ENTER":
                        chosen_item = items[cur]
                        break
                    elif k in ("q", "Q", "ESC", "CTRL_C"):
                        return 0

            if action_shortcut == "switch_board":
                chosen = self._choose_board(board)
                if chosen:
                    board, fw_preset = self.switch_board(chosen, host_preset, fw_preset)
            elif action_shortcut == "build_checklist" and self.preset_specs is not None:
                specs = self.preset_specs(host_preset, fw_preset, statuses)
                active = {p for p in (host_preset, fw_preset) if p}
                interactive_build_checklist(specs, active)
            elif action_shortcut == "prereqs":
                statuses = self.prereqs.interactive_manage(self.config, statuses)
            elif chosen_item is not None:
                statuses, _ = self.execute_item(chosen_item, host_preset, fw_preset, statuses)

    def main(self, argv: Optional[Sequence[str]] = None) -> int:
        """Parse CLI flags, handle non-interactive modes, or launch the workbench TUI."""
        set_config(self.config)
        args = self.build_parser().parse_args(argv)
        Style.init(no_color=args.no_color, plain=args.plain)

        host_dest = "preset" if self.preset_arg_name == "--preset" else "host_preset"
        host_preset = getattr(args, host_dest, self.config.default_host_preset)
        board_name = getattr(args, "board", "")
        if board_name == "all" and not args.run:
            board_name = ""
        if board_name:
            self.active_board = board_name
        else:
            self.active_board = self.config.default_board or (self.config.boards[0].name if self.config.boards else "")

        explicit_fw = getattr(args, "firmware_preset", None)
        if explicit_fw is not None:
            fw_preset = explicit_fw
        elif self.active_board and self.has_firmware_presets:
            fw_preset = self._board_fw_preset(self.active_board, host_preset)
        else:
            fw_preset = self.config.default_firmware_preset if self.has_firmware_presets else ""
        if self.has_firmware_presets and hasattr(args, "firmware_preset"):
            args.firmware_preset = fw_preset

        if args.list_recipes:
            print(self.recipes.listing())
            return 0

        if args.run:
            return self.recipes.run(args.run, args)

        if not args.check and args.build is None and not args.menu and self.bare_mode == "list":
            print(self.recipes.listing())
            return 2

        statuses = self.prereqs.check_all(self.config)

        if args.check:
            print(f"\n{self.config.title} — Prerequisites ({platform.system()} {platform.release()} / {ARCH})")
            print_prereq_table(statuses)
            missing_core = [s for s in statuses if not s.found and s.category == "core"]
            return 1 if missing_core else 0

        if self.startup_prereq_check and not args.menu and not args.skip_install:
            missing_non_opt = [s for s in statuses if not s.found and s.category != "optional"]
            if missing_non_opt:
                statuses = self.prereqs.interactive_manage(self.config, statuses, auto_yes=args.yes)

        if args.build is not None:
            fw_presets = (
                (fw_preset,) if (args.build == "firmware" and fw_preset) else self.config.firmware_presets
            )
            presets = resolve_build_bundle(
                args.build,
                host_presets=self.config.host_presets,
                firmware_presets=fw_presets if self.has_firmware_presets else (),
                boards=self.config.boards if self.has_firmware_presets else (),
                extra_bundles=self.extra_bundles,
            )
            all_ok = all(configure_and_build_preset(p) for p in presets)
            return 0 if all_ok else 1

        if self.build_items is None:
            print(self.recipes.listing())
            return 0

        return self.run_tui(host_preset, fw_preset, statuses)

    def run_cli(self, argv: Optional[Sequence[str]] = None) -> int:
        """Install SIGTERM handling and run `main()`."""
        signal.signal(signal.SIGTERM, lambda *_: sys.exit(0))
        return self.main(argv)
