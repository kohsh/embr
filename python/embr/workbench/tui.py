"""The workbench's terminal: colours, raw keys, and full-screen menus, checklists
and forms that fall back to numbered prompts when not on a TTY.

Standard library only (Python 3.10+).
"""

from __future__ import annotations

import os
import re
import shutil
import sys
import time
from dataclasses import dataclass, field
from typing import Callable, Optional

IS_WINDOWS = os.name == "nt"


class Style:
    enabled: bool = True
    tui_enabled: bool = True

    RESET   = "\033[0m"
    BOLD    = "\033[1m"
    DIM     = "\033[2m"
    REVERSE = "\033[7m"
    RED     = "\033[31m"
    GREEN   = "\033[32m"
    YELLOW  = "\033[33m"
    BLUE    = "\033[34m"
    PURPLE  = "\033[35m"
    CYAN    = "\033[36m"
    GRAY    = "\033[90m"
    BG_SEL  = "\033[48;5;24m"
    BG_DIM  = "\033[48;5;236m"
    FG_WHT  = "\033[97m"

    @classmethod
    def init(cls, no_color: bool = False, plain: bool = False) -> None:
        is_tty = sys.stdin.isatty() and sys.stdout.isatty()
        cls.tui_enabled = is_tty and not plain
        if no_color or not sys.stdout.isatty() or os.environ.get("NO_COLOR"):
            cls.enabled = False
            return
        if IS_WINDOWS:
            try:
                import ctypes
                kernel32 = ctypes.windll.kernel32  # type: ignore[attr-defined]
                handle = kernel32.GetStdHandle(-11)
                mode = ctypes.c_uint32()
                if kernel32.GetConsoleMode(handle, ctypes.byref(mode)):
                    kernel32.SetConsoleMode(handle, mode.value | 0x0004)
            except Exception:
                cls.enabled = False

    @classmethod
    def wrap(cls, code: str, text: str) -> str:
        if not cls.enabled:
            return text
        return f"{code}{text}{cls.RESET}"


ANSI_RE = re.compile(r"\x1b\[[0-9;?]*[a-zA-Z]")


def visible_len(text: str) -> int:
    return len(ANSI_RE.sub("", text))


def clip_plain(text: str, max_w: int) -> str:
    if max_w <= 0:
        return ""
    if len(text) <= max_w:
        return text
    if max_w <= 1:
        return text[:max_w]
    return text[: max_w - 1] + "…"


def c_bold(t: str) -> str:   return Style.wrap(Style.BOLD, t)


def c_dim(t: str) -> str:    return Style.wrap(Style.DIM, t)


def c_gray(t: str) -> str:   return Style.wrap(Style.GRAY, t)


def c_red(t: str) -> str:    return Style.wrap(Style.RED + Style.BOLD, t)


def c_green(t: str) -> str:  return Style.wrap(Style.GREEN + Style.BOLD, t)


def c_yellow(t: str) -> str: return Style.wrap(Style.YELLOW + Style.BOLD, t)


def c_cyan(t: str) -> str:   return Style.wrap(Style.CYAN + Style.BOLD, t)


def c_purple(t: str) -> str: return Style.wrap(Style.PURPLE + Style.BOLD, t)


def term_size() -> tuple[int, int]:
    sz = shutil.get_terminal_size((100, 32))
    return max(60, sz.columns), max(18, sz.lines)


class TuiScreen:
    """Context manager for clean alternate-screen + raw-keyboard mode with guaranteed restore."""

    def __init__(self) -> None:
        self._active = False
        self._old_termios = None

    def __enter__(self) -> "TuiScreen":
        if Style.tui_enabled:
            if not IS_WINDOWS:
                import termios
                import tty
                fd = sys.stdin.fileno()
                self._old_termios = termios.tcgetattr(fd)
                tty.setraw(fd)
            sys.stdout.write("\033[?1049h\033[?25l\033[2J\033[H")
            sys.stdout.flush()
            self._active = True
        return self

    def suspend_raw(self) -> None:
        """Temporarily restore cooked terminal mode for inline line editing."""
        if not IS_WINDOWS and self._old_termios is not None:
            import termios
            termios.tcsetattr(sys.stdin.fileno(), termios.TCSADRAIN, self._old_termios)

    def resume_raw(self) -> None:
        """Re-enter raw keyboard mode after inline line editing."""
        if not IS_WINDOWS and self._old_termios is not None:
            import tty
            tty.setraw(sys.stdin.fileno())

    def clear_home(self) -> None:
        if self._active:
            sys.stdout.write("\033[H\033[2J")
            sys.stdout.flush()

    def render(self, lines: list[str]) -> None:
        if self._active:
            buf = ["\033[H"]
            for line in lines:
                buf.append(line + "\033[K\r\n")
            buf.append("\033[J")
            sys.stdout.write("".join(buf))
            sys.stdout.flush()
        else:
            print("\n".join(lines))

    def __exit__(self, *_: object) -> None:
        if self._active:
            sys.stdout.write("\033[?25h\033[?1049l")
            sys.stdout.flush()
            self._active = False
        if not IS_WINDOWS and self._old_termios is not None:
            import termios
            termios.tcsetattr(sys.stdin.fileno(), termios.TCSADRAIN, self._old_termios)
            self._old_termios = None


def _parse_escape_seq(seq: bytes) -> str:
    """Decode CSI (\x1b[...) and SS3 (\x1bO...) terminal key sequences."""
    if not seq:
        return "ESC"
    # Application cursor mode (SS3): \x1bOA..D, \x1bOH, \x1bOF
    if seq.startswith(b"O") and len(seq) >= 2:
        code = seq[1:2]
        return {b"A": "UP", b"B": "DOWN", b"C": "RIGHT", b"D": "LEFT", b"H": "HOME", b"F": "END"}.get(code, "")
    # Standard CSI: \x1b[A..D, \x1b[1;...A..D, \x1b[5~, \x1b[6~
    if seq.startswith(b"[") and len(seq) >= 2:
        last = seq[-1:]
        if last == b"A":
            return "UP"
        if last == b"B":
            return "DOWN"
        if last == b"C":
            return "RIGHT"
        if last == b"D":
            return "LEFT"
        if last == b"H":
            return "HOME"
        if last == b"F":
            return "END"
        if seq == b"[5~":
            return "PGUP"
        if seq == b"[6~":
            return "PGDN"
    return ""


def read_key(already_raw: bool = True) -> str:
    """Cross-platform single keypress reader supporting CSI and SS3 arrow sequences."""
    if IS_WINDOWS:
        import msvcrt
        ch = msvcrt.getwch()
        if ch in ("\x00", "\xe0"):
            code = msvcrt.getwch()
            return {"H": "UP", "P": "DOWN", "K": "LEFT", "M": "RIGHT", "I": "PGUP", "Q": "PGDN"}.get(code, "")
        if ch == "\x03":
            return "CTRL_C"
        if ch in ("\r", "\n"):
            return "ENTER"
        if ch == "\x1b":
            return "ESC"
        if ch == "\t":
            return "TAB"
        if ch == " ":
            return "SPACE"
        return ch

    import select
    import termios
    import tty

    fd = sys.stdin.fileno()
    old = None
    if not already_raw:
        old = termios.tcgetattr(fd)
        tty.setraw(fd)
    try:
        b = os.read(fd, 1)
        if not b:
            return "ESC"
        if b == b"\x03":
            return "CTRL_C"
        if b in (b"\r", b"\n"):
            return "ENTER"
        if b == b"\t":
            return "TAB"
        if b == b" ":
            return "SPACE"
        if b == b"\x1b":
            # Wait up to 80 ms for the start of an escape sequence (CSI '[' or SS3 'O')
            if not select.select([fd], [], [], 0.08)[0]:
                return "ESC"
            first = os.read(fd, 1)
            seq = bytearray(first)
            if first in (b"[", b"O"):
                # Read parameter/final bytes until an ASCII letter or '~' (0x40..0x7E)
                deadline = time.monotonic() + 0.08
                while len(seq) < 12:
                    rem = deadline - time.monotonic()
                    if rem <= 0 or not select.select([fd], [], [], rem)[0]:
                        break
                    nxt = os.read(fd, 1)
                    if not nxt:
                        break
                    seq.extend(nxt)
                    if 0x40 <= nxt[0] <= 0x7E:
                        break
            return _parse_escape_seq(bytes(seq))
        return b.decode("utf-8", errors="ignore")
    finally:
        if old is not None:
            termios.tcsetattr(fd, termios.TCSADRAIN, old)


def pause_after_command() -> None:
    """Wait for a single key press (or Enter in plain mode) after running a command."""
    if not sys.stdin.isatty():
        return
    if Style.tui_enabled:
        print()
        sys.stdout.write(c_cyan("  Press any key to return to the workbench..."))
        sys.stdout.flush()
        try:
            read_key(already_raw=False)
        except Exception:
            pass
        print()
    else:
        try:
            input(c_dim("\nPress Enter to return to the menu..."))
        except (EOFError, KeyboardInterrupt):
            print()


def tui_confirm(
    title: str,
    body_lines: list[str],
    yes_label: str = "Yes",
    no_label: str = "Cancel",
    default_yes: bool = True,
    auto_yes: bool = False,
) -> bool:
    if auto_yes:
        return True
    if not Style.tui_enabled:
        print(f"\n=== {title} ===")
        for line in body_lines:
            print(f"  {line}")
        hint = "Y/n" if default_yes else "y/N"
        try:
            ans = input(f"? {yes_label}? [{hint}]: ").strip().lower()
        except (EOFError, KeyboardInterrupt):
            return False
        if not ans:
            return default_yes
        return ans in ("y", "yes")

    selected_yes = default_yes
    with TuiScreen() as scr:
        while True:
            w, _ = term_size()
            box_w = min(w - 4, 76)
            yes_btn = (
                Style.wrap(Style.BG_SEL + Style.FG_WHT + Style.BOLD, f"  {yes_label}  ")
                if selected_yes
                else Style.wrap(Style.DIM, f"[ {yes_label} ]")
            )
            no_btn = (
                Style.wrap(Style.BG_SEL + Style.FG_WHT + Style.BOLD, f"  {no_label}  ")
                if not selected_yes
                else Style.wrap(Style.DIM, f"[ {no_label} ]")
            )
            lines = [
                "",
                "  " + c_cyan("=" * box_w),
                "  " + c_bold(f"  {title}"),
                "  " + c_cyan("=" * box_w),
                "",
            ]
            for bl in body_lines:
                lines.append("    " + clip_plain(bl, box_w - 4))
            lines += [
                "",
                f"    {yes_btn}      {no_btn}",
                "",
                "  " + c_dim("  ←/→ or Tab: switch  |  Enter: confirm  |  y/n  |  Esc: cancel"),
            ]
            scr.render(lines)
            k = read_key()
            if k in ("LEFT", "RIGHT", "TAB", "h", "l"):
                selected_yes = not selected_yes
            elif k in ("y", "Y"):
                return True
            elif k in ("n", "N", "ESC", "CTRL_C", "q"):
                return False
            elif k == "ENTER":
                return selected_yes


@dataclass
class CheckItem:
    key: str
    label: str
    detail: str
    checked: bool = False
    disabled: bool = False
    locked_ok: bool = False
    status_badge: str = ""


def tui_multiselect(
    title: str,
    subtitle: str,
    items: list[CheckItem],
    confirm_label: str = "Run Selected",
) -> Optional[list[str]]:
    """Interactive checkbox checklist with arrow keys, Space toggle, 'a' toggle all, Enter confirm."""
    if not Style.tui_enabled:
        print(f"\n=== {title} ===")
        print(f"  {subtitle}")
        for idx, it in enumerate(items, 1):
            mark = "✓" if it.locked_ok else ("x" if it.checked else " ")
            tag = f" {it.status_badge}" if it.status_badge else ""
            print(f"  [{idx}] [{mark}] {it.label}{tag} — {it.detail}")
        try:
            raw = input("Enter numbers to select (comma-separated), Enter for defaults, or 'c' to cancel: ").strip()
        except (EOFError, KeyboardInterrupt):
            return None
        if raw.lower() in ("c", "q"):
            return None
        if not raw:
            return [it.key for it in items if it.checked and not it.disabled and not it.locked_ok]
        chosen: list[str] = []
        for tok in raw.split(","):
            if tok.strip().isdigit():
                i = int(tok.strip()) - 1
                if 0 <= i < len(items) and not items[i].disabled and not items[i].locked_ok:
                    chosen.append(items[i].key)
        return chosen

    cur = 0
    for i, it in enumerate(items):
        if not it.disabled and not it.locked_ok:
            cur = i
            break

    with TuiScreen() as scr:
        while True:
            w, h = term_size()
            box_w = min(w - 2, 108)
            selected_count = sum(1 for it in items if it.checked and not it.disabled and not it.locked_ok)
            lines = [
                " " + c_cyan("=" * box_w),
                "  " + c_bold(title),
                "  " + c_dim(clip_plain(subtitle, box_w - 2)),
                " " + c_cyan("=" * box_w),
                "",
            ]
            label_col_w = min(44, max((len(it.label) for it in items), default=24) + 2)
            badge_col_w = min(15, max((len(it.status_badge) for it in items), default=8) + 1)

            for idx, it in enumerate(items):
                is_cur = idx == cur
                if it.locked_ok:
                    box = " ✓ "
                elif it.disabled:
                    box = " - "
                else:
                    box = "[x]" if it.checked else "[ ]"

                lbl_pad = clip_plain(it.label, label_col_w).ljust(label_col_w)
                bdg_pad = it.status_badge.ljust(badge_col_w)
                prefix_plain = f"  {box} {bdg_pad} {lbl_pad} "
                max_detail = max(12, box_w - len(prefix_plain) - 1)
                det = clip_plain(it.detail, max_detail)
                plain_row = f"{prefix_plain}{det}"
                padded = plain_row + " " * max(0, box_w - len(plain_row))

                if is_cur:
                    if it.disabled:
                        row = Style.wrap(Style.BG_DIM + Style.GRAY, padded)
                    else:
                        row = Style.wrap(Style.BG_SEL + Style.FG_WHT + Style.BOLD, padded)
                elif it.locked_ok:
                    row = f"  {c_green(box)} {c_green(bdg_pad)} {lbl_pad} {c_dim(det)}"
                elif it.disabled:
                    row = c_gray(plain_row)
                else:
                    box_col = c_green(box) if it.checked else c_dim(box)
                    if "MISS" in it.status_badge:
                        bdg_col = c_red(bdg_pad)
                    elif "OPT" in it.status_badge:
                        bdg_col = c_yellow(bdg_pad)
                    elif "built" in it.status_badge and "not" not in it.status_badge:
                        bdg_col = c_green(bdg_pad)
                    else:
                        bdg_col = c_dim(bdg_pad)
                    row = f"  {box_col} {bdg_col} {c_bold(lbl_pad)} {c_dim(det)}"
                lines.append(" " + row)

            lines += [
                "",
                " " + c_cyan("-" * box_w),
                f"  Selected: {c_green(str(selected_count))}  "
                + c_dim(f"↑/↓ (k↑ j↓): move | Space: toggle | a: all | Enter: {confirm_label} | Esc: back"),
            ]
            scr.render(lines[:h])

            k = read_key()
            if k in ("UP", "k"):
                cur = (cur - 1) % len(items)
            elif k in ("DOWN", "j"):
                cur = (cur + 1) % len(items)
            elif k == "SPACE":
                if not items[cur].disabled and not items[cur].locked_ok:
                    items[cur].checked = not items[cur].checked
            elif k in ("a", "A"):
                toggleable = [it for it in items if not it.disabled and not it.locked_ok]
                if toggleable:
                    all_on = all(it.checked for it in toggleable)
                    for it in toggleable:
                        it.checked = not all_on
            elif k == "ENTER":
                return [it.key for it in items if it.checked and not it.disabled and not it.locked_ok]
            elif k in ("ESC", "q", "CTRL_C"):
                return None


@dataclass
class FormField:
    key: str
    label: str
    value: str
    choices: list[str] = field(default_factory=list)  # non-empty => cycle with Left/Right/Space; empty => text edit
    help_text: str = ""


def tui_form(
    title: str,
    subtitle: str,
    fields: list[FormField],
    submit_label: str = "Launch",
) -> Optional[dict[str, str]]:
    """Interactive keyboard form with toggleable choice pills, inline text edit, and Launch button."""
    if not Style.tui_enabled:
        print(f"\n=== {title} ===")
        result: dict[str, str] = {}
        for f in fields:
            hint = f" ({'/'.join(f.choices)})" if f.choices else ""
            try:
                ans = input(f"? {f.label}{hint} [{f.value}]: ").strip()
            except (EOFError, KeyboardInterrupt):
                return None
            result[f.key] = ans if ans else f.value
        return result

    cur = 0
    submit_idx = len(fields)

    with TuiScreen() as scr:
        while True:
            w, h = term_size()
            box_w = min(w - 2, 92)
            lines = [
                " " + c_cyan("=" * box_w),
                "  " + c_bold(title),
                "  " + c_dim(clip_plain(subtitle, box_w - 2)),
                " " + c_cyan("=" * box_w),
                "",
            ]
            for idx, f in enumerate(fields):
                is_cur = idx == cur
                if f.choices:
                    val_disp = f"< {f.value} >"
                else:
                    val_disp = f"[ {f.value or '(empty)'} ]  (Enter to edit)"
                plain_row = f"  {f.label:<30} {val_disp}"
                padded = plain_row + " " * max(0, box_w - len(plain_row))
                if is_cur:
                    lines.append(" " + Style.wrap(Style.BG_SEL + Style.FG_WHT + Style.BOLD, padded))
                else:
                    lines.append(f"   {f.label:<30} {c_cyan(val_disp) if f.choices else c_bold(val_disp)}")

            lines.append("")
            submit_txt = f"  ▶ {submit_label}  "
            if cur == submit_idx:
                lines.append("   " + Style.wrap(Style.BG_SEL + Style.FG_WHT + Style.BOLD, submit_txt))
            else:
                lines.append("   " + c_green(f"[ ▶ {submit_label} ]"))

            active_help = fields[cur].help_text if cur < len(fields) else f"Press Enter to {submit_label.lower()} with the settings above."
            lines += [
                "",
                " " + c_cyan("-" * box_w),
                "  " + c_dim(clip_plain(active_help, box_w - 2)),
                "  " + c_dim("↑/↓ (k↑ j↓): field  |  ←/→/Space: toggle option  |  Enter: edit / launch  |  Esc: back"),
            ]
            scr.render(lines[:h])

            k = read_key()
            if k in ("UP", "k"):
                cur = (cur - 1) % (len(fields) + 1)
            elif k in ("DOWN", "j", "TAB"):
                cur = (cur + 1) % (len(fields) + 1)
            elif k in ("LEFT", "RIGHT", "SPACE", "h", "l") and cur < len(fields) and fields[cur].choices:
                ch = fields[cur].choices
                pos = ch.index(fields[cur].value) if fields[cur].value in ch else 0
                delta = -1 if k in ("LEFT", "h") else 1
                fields[cur].value = ch[(pos + delta) % len(ch)]
            elif k == "ENTER":
                if cur == submit_idx:
                    return {f.key: f.value for f in fields}
                f = fields[cur]
                if f.choices:
                    pos = f.choices.index(f.value) if f.value in f.choices else 0
                    f.value = f.choices[(pos + 1) % len(f.choices)]
                else:
                    # Temporarily restore cooked mode + visible cursor for clean native line editing
                    scr.suspend_raw()
                    sys.stdout.write("\033[?25h\r\n")
                    sys.stdout.flush()
                    try:
                        new_val = input(f"  Edit {f.label} [{f.value}] (type '-' to clear): ").strip()
                        if new_val == "-":
                            f.value = ""
                        elif new_val:
                            f.value = new_val
                    except (EOFError, KeyboardInterrupt):
                        pass
                    sys.stdout.write("\033[?25l")
                    sys.stdout.flush()
                    scr.resume_raw()
            elif k in ("ESC", "q", "CTRL_C"):
                return None
