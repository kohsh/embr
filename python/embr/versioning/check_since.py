#!/usr/bin/env python3
"""Checks every public symbol's `@since <module> <version>` and each module's
uses of other modules' symbols (docs/topics/versioning.md):

- every public function, macro, typedef, enum, variable, struct and class has
  @since, naming its own module and a version no newer than the module's;
- a module that uses another module's symbol requires that module, at a
  minimum no older than the symbol's @since.

  python3 python/embr/versioning/check_since.py          # check
  python3 python/embr/versioning/check_since.py --fix    # add the missing tags

--fix tags each untagged symbol with its module's current version.
"""

from __future__ import annotations

import argparse
import re
import sys
from collections import defaultdict
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from embr.versioning import api  # noqa: E402
from embr.versioning.modules import Module, load, own_files, parse_version  # noqa: E402

_IDENT = re.compile(r"\b[A-Za-z_]\w*\b")
_COMMENT = re.compile(r"/\*.*?\*/|//[^\n]*|\"(?:\\.|[^\"\\])*\"", re.S)


def check_tags(symbols: list[api.Symbol], modules: dict[str, Module]) -> list[str]:
    errors = []
    for s in symbols:
        if s.kind == "enumvalue":
            continue
        where = f"{s.file}:{s.line}: {s.name}"
        if not s.since:
            errors.append(f"{where} has no @since")
            continue
        parts = s.since.split()
        version = parse_version(parts[-1]) if len(parts) == 2 else None
        if version is None:
            errors.append(f"{where}: @since {s.since!r} is not `<module> <major>.<minor>.<patch>`")
        elif parts[0] != s.module:
            errors.append(f"{where}: @since names {parts[0]}, but the symbol is {s.module}'s")
        elif version > modules[s.module].version:
            errors.append(f"{where}: @since {parts[1]} is newer than {s.module} {modules[s.module].version_text}")
    return errors


def check_uses(symbols: list[api.Symbol], modules: dict[str, Module]) -> list[str]:
    by_name: dict[str, list[api.Symbol]] = defaultdict(list)
    for s in symbols:
        by_name[s.name].append(s)
    errors = []
    for mod in modules.values():
        own = {s.name for s in symbols if s.module == mod.name}
        seen: dict[str, Path] = {}
        for path in own_files(mod, modules, (".c", ".cpp", ".h")):
            for ident in _IDENT.findall(_COMMENT.sub(" ", path.read_text(errors="replace"))):
                if ident in by_name and ident not in own:
                    seen.setdefault(ident, path)
        for ident, path in sorted(seen.items()):
            errors += _check_use(mod, ident, path, by_name[ident])
    return errors


def _check_use(mod: Module, ident: str, path: Path, candidates: list[api.Symbol]) -> list[str]:
    problems = []
    for s in candidates:
        minimum = mod.requires.get(s.module)
        if minimum is None:
            problems.append(f"{path}: {mod.name} uses {ident} ({s.module}) but does not require {s.module}")
            continue
        since = parse_version(s.since.split()[-1]) if s.since else None
        if since and (since[0], since[1]) > minimum:
            problems.append(f"{path}: {mod.name} uses {ident}, @since {s.module} {s.since.split()[-1]}, "
                            f"but requires only {s.module} {minimum[0]}.{minimum[1]}")
            continue
        return []  # one owner satisfies the use
    return problems


def fix(symbols: list[api.Symbol], modules: dict[str, Module]) -> int:
    """Adds `@since <module> <version>` to each untagged symbol's comment."""
    by_file: dict[Path, list[api.Symbol]] = defaultdict(list)
    groups: set[str] = set()
    for s in sorted(symbols, key=lambda x: (str(x.file), x.line)):
        if s.kind == "enumvalue" or s.since:
            continue
        if s.group and not s.documented:  # one tag on the group's comment
            if s.group in groups:
                continue
            groups.add(s.group)
        by_file[s.file].append(s)
    added = 0
    for path, syms in by_file.items():
        lines = path.read_text().split("\n")
        for s in sorted(syms, key=lambda x: -x.line):
            if _tag(lines, s.line - 1, f"@since {s.module} {modules[s.module].version_text}"):
                added += 1
        path.write_text("\n".join(lines))
    return added


def _tag(lines: list[str], decl: int, tag: str) -> bool:
    """Puts tag into the comment above lines[decl] (or a new one). Returns True if added."""
    first = decl
    # A declaration may start a few lines up (template<>, a return type on its own line).
    while first > 0 and first > decl - 3 and lines[first - 1].strip() and not _is_comment_end(lines[first - 1]):
        first -= 1
    above = first - 1
    indent = re.match(r"\s*", lines[first]).group(0)
    if above >= 0 and lines[above].strip().endswith("*/"):
        text = lines[above]
        if "/**" in text or "/*!" in text:  # one-line block
            lines[above:above + 1] = _one_line(text, tag)
            return True
        body = text[: text.rindex("*/")].rstrip()
        star_indent = re.match(r"\s*", text).group(0)
        new = [f"{star_indent}* {tag}", f"{star_indent}*/"] if body.strip() in ("", "*") else \
              [body, f"{star_indent}* {tag}", f"{star_indent}*/"]
        lines[above:above + 1] = new
        return True
    if above >= 0 and lines[above].lstrip().startswith("///"):
        # Not inside the f-string: a backslash there needs Python 3.12.
        lead = re.match(r"\s*", lines[above]).group(0)
        lines.insert(above + 1, f"{lead}/// {tag}")
        return True
    lines.insert(first, f"{indent}/** {tag} */")
    return True


def _one_line(text: str, tag: str, width: int = 80) -> list[str]:
    """A one-line comment with the tag, or a block when that is too wide."""
    line = text[: text.rindex("*/")].rstrip() + f" {tag} */"
    if len(line) <= width:
        return [line]
    indent = re.match(r"\s*", text).group(0)
    body = text.strip()[3:-2].strip()
    return [f"{indent}/**", f"{indent} * {body}", f"{indent} * {tag}", f"{indent} */"]


def _is_comment_end(line: str) -> bool:
    s = line.strip()
    return s.endswith("*/") or s.startswith("///") or s.startswith("#") or s.endswith(";") or s.endswith("{") or s.endswith("}")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[3])
    parser.add_argument("--fix", action="store_true", help="add the missing @since tags")
    args = parser.parse_args(argv)
    modules = load(args.root)
    symbols = api.extract(args.root, modules)
    if args.fix:
        # Types first: a typedef of a tagged struct or enum shares its tag.
        added = fix([s for s in symbols if s.kind != "typedef"], modules)
        symbols = api.extract(args.root, modules)
        added += fix([s for s in symbols if s.kind == "typedef"], modules)
        symbols = api.extract(args.root, modules)
        print(f"Added {added} @since tags.")
    errors = check_tags(symbols, modules) + check_uses(symbols, modules)
    for e in errors:
        print(e)
    if errors:
        print(f"\n{len(errors)} problem(s) with @since tags or REQUIRES.")
        return 1
    print(f"@since and REQUIRES agree: {len(symbols)} public symbols in {len(modules)} modules.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
