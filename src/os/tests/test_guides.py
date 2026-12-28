#!/usr/bin/env python3
"""What the guides say about Embr has to be true of this version: the names of its calls, and the
release that a new project fetches."""

from __future__ import annotations

import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
GUIDES = ("docs/topics/os_from_others.md", "docs/topics/first_program.md", "template/README.md", "src/os/README.md")
#: What a word may be that isn't a name of its own: a family (`embrOs`), or made by EMBR_OS_QUEUE_TYPE().
FAMILIES = {"embrOs", "EMBR_OS"}


class GuidesTest(unittest.TestCase):
    def test_every_name_exists(self) -> None:
        code = "\n".join(p.read_text(encoding="utf-8") for folder in ("src", "cmake")
                         for p in sorted((ROOT / folder).rglob("*"))
                         if p.suffix in (".h", ".hpp", ".cmake") or p.name == "CMakeLists.txt")
        code += (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
        known = set(re.findall(r"\w+", code))
        for guide in GUIDES:
            named = set(re.findall(r"\b(?:embr[A-Z]\w+|EMBR_\w+[A-Z0-9])\b", (ROOT / guide).read_text(encoding="utf-8")))
            with self.subTest(guide):
                self.assertEqual(sorted(named - known - FAMILIES), [])

    def test_a_new_project_fetches_this_release(self) -> None:
        version = re.search(r"project\(\s*embr\s+VERSION ([\d.]+)", (ROOT / "CMakeLists.txt").read_text(encoding="utf-8"))
        assert version is not None
        for file in ("template/CMakeLists.txt", "README.md"):
            with self.subTest(file):
                tag = re.search(r"GIT_TAG\s+v([\d.]+)", (ROOT / file).read_text(encoding="utf-8"))
                assert tag is not None
                self.assertEqual(tag.group(1), version.group(1))


if __name__ == "__main__":
    unittest.main()
