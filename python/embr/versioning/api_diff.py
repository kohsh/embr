#!/usr/bin/env python3
"""Compares the public API with the last release and fails when a module's
version doesn't move far enough (docs/topics/versioning.md):

- removing or changing a symbol needs a major bump (a minor one before 1.0);
- adding one needs a minor bump, and its @since must name the new version;
- the repository's version moves at least as far as its biggest module bump.

Adding members at the end of a struct or enum, or methods to a class, counts
as an addition.

  python3 python/embr/versioning/api_diff.py [--base vX.Y.Z]
"""

from __future__ import annotations

import argparse
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from embr.versioning import api, releases  # noqa: E402
from embr.versioning.modules import Version, load  # noqa: E402

LEVELS = ("none", "patch", "minor", "major")


def bump(old: Version, new: Version) -> str:
    if new[0] != old[0]:
        return "major"
    if new[1] != old[1]:
        return "minor"
    return "patch" if new[2] != old[2] else "none"


def _change(old: api.Symbol, new: api.Symbol) -> str:
    """'same', 'added' (only grew) or 'changed'."""
    if old.signature == new.signature and old.kind == new.kind:
        return "same"
    if old.kind == new.kind and old.kind in ("struct", "union", "enum"):
        a = [x for x in old.signature.split("; " if old.kind != "enum" else ", ") if x]
        b = [x for x in new.signature.split("; " if new.kind != "enum" else ", ") if x]
        if b[: len(a)] == a:
            return "added"
    if old.kind == new.kind == "class" and set(old.signature.split("; ")) <= set(new.signature.split("; ")):
        return "added"
    return "changed"


def diff(root: Path, base_root: Path) -> list[str]:
    mods, base_mods = load(root), load(base_root)
    syms, base_syms = api.extract(root, mods), api.extract(base_root, base_mods)
    errors: list[str] = []
    biggest = "none"
    for name in sorted(base_mods.keys() - mods.keys()):
        errors.append(f"{name}: removed since the last release (a major release)")
        biggest = "major"
    for name, mod in sorted(mods.items()):
        if name not in base_mods:
            continue
        old_v, new_v = base_mods[name].version, mod.version
        if new_v < old_v:
            errors.append(f"{name}: {mod.version_text} is older than the release's {base_mods[name].version_text}")
            continue
        cur = {(s.name, s.kind): s for s in syms if s.module == name and s.kind != "enumvalue"}
        old = {(s.name, s.kind): s for s in base_syms if s.module == name and s.kind != "enumvalue"}
        notes, need = [], "none"
        for key in sorted(old.keys() - cur.keys()):
            notes.append(f"removed {key[0]}")
            need = "major"
        for key in sorted(old.keys() & cur.keys()):
            change = _change(old[key], cur[key])
            if change == "changed":
                notes.append(f"changed {key[0]}")
                need = "major"
            elif change == "added" and need == "none":
                notes.append(f"grew {key[0]}")
                need = "minor"
        for key in sorted(cur.keys() - old.keys()):
            notes.append(f"added {key[0]}")
            need = need if need == "major" else "minor"
            since = (cur[key].since or "").split()
            new_minor = mod.version_text.rsplit(".", 1)[0]
            if len(since) != 2 or since[1].rsplit(".", 1)[0] != new_minor:
                errors.append(f"{cur[key].file}:{cur[key].line}: {key[0]} is new in {name} {mod.version_text}, "
                              f"but its @since says {' '.join(since) or 'nothing'}")
        if need == "major" and old_v[0] == 0:
            need = "minor"  # before 1.0 a minor bump may break
        got = bump(old_v, new_v)
        if LEVELS.index(got) < LEVELS.index(need):
            errors.append(f"{name}: {base_mods[name].version_text} -> {mod.version_text} is a {got} bump, "
                          f"but the API change needs a {need} one: {', '.join(notes)}")
        biggest = max(biggest, got, key=LEVELS.index)
    old_repo, new_repo = releases.repo_version(base_root), releases.repo_version(root)
    if old_repo and new_repo:
        got = bump(old_repo, new_repo)
        if LEVELS.index(got) < LEVELS.index(biggest):
            errors.append(f"the repository's version ({'.'.join(map(str, new_repo))}) needs a {biggest} bump "
                          f"from {'.'.join(map(str, old_repo))}, like its biggest module")
    return errors


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[3])
    parser.add_argument("--base", help="the release to compare with (default: the last one before HEAD)")
    args = parser.parse_args(argv)
    base = args.base or releases.last_release(args.root)
    if not base:
        print("No release before this one: nothing to compare the API with.")
        return 0
    with tempfile.TemporaryDirectory() as tmp:
        errors = diff(args.root, releases.export(args.root, base, Path(tmp)))
    for e in errors:
        print(e)
    if errors:
        print(f"\nThe API changed beyond what the versions say, since {base}.")
        return 1
    print(f"The versions cover every API change since {base}.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
