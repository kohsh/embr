#!/usr/bin/env python3
"""Tests of check_notices.py on small made-up repositories."""
from __future__ import annotations

import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from embr.check_notices import MIT_TEXT, REPO_ROOT, check, foreign_headers  # noqa: E402


class CheckNoticesTest(unittest.TestCase):
    def setUp(self) -> None:
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.write("LICENSE", MIT_TEXT)
        self.write("docs/theme/LICENSE", MIT_TEXT)
        self.write("THIRD_PARTY_NOTICES.md", "doxygen-awesome-css")
        self.write("src/part/own.c", "/** @file own.c */\n; Copyright (c) 2026 Embr contributors\n")

    def write(self, name: str, text: str) -> None:
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")

    def test_a_clean_tree_passes(self) -> None:
        self.assertEqual(check(self.root, require_site=False), [])

    def test_vendor_headers_are_found(self) -> None:
        for header in (
            " * Copyright (c) 2023 STMicroelectronics.",
            " * <h2>&copy; Copyright (c) 2017 STMicroelectronics.",
            "// SPDX-License-Identifier: BSD-3-Clause",
            " * This software is licensed under terms that can be found in the LICENSE file",
            " * This software component is licensed by ST under BSD 3-Clause license,",
        ):
            with self.subTest(header=header):
                self.write("src/part/vendor.c", f"/*\n{header}\n */\n")
                self.assertEqual(len(foreign_headers(self.root)), 1)
                self.assertIn("src/part/vendor.c:2", check(self.root, require_site=False)[0])

    def test_missing_notices_are_found(self) -> None:
        for name in ("LICENSE", "docs/theme/LICENSE", "THIRD_PARTY_NOTICES.md"):
            with self.subTest(name=name):
                path = self.root / name
                text = path.read_text(encoding="utf-8")
                path.unlink()
                self.assertTrue(any(p.startswith(name) for p in check(self.root, require_site=False)))
                path.write_text(text, encoding="utf-8")

    def test_the_site_needs_the_theme_licence(self) -> None:
        self.assertEqual(len(check(self.root, require_site=True)), 1)
        self.write("build/docs/html/index.html", "")
        self.assertEqual(len(check(self.root, require_site=False)), 1)
        self.write("build/docs/html/LICENSE", MIT_TEXT)
        self.assertEqual(check(self.root, require_site=True), [])

    def test_this_repository_passes(self) -> None:
        self.assertEqual(foreign_headers(REPO_ROOT), [])


if __name__ == "__main__":
    unittest.main()
