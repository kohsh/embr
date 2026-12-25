#!/usr/bin/env python3
"""Tests of sbom.py."""
from __future__ import annotations

import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from embr.sbom import Component, Sbom, git_source, github_purl, sha256, source_sbom  # noqa: E402

REPO = Path(__file__).resolve().parents[2]


class SbomTest(unittest.TestCase):
    def setUp(self) -> None:
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)

    def test_names_what_a_document_contains(self) -> None:
        sbom = Sbom("app-1", "https://example.invalid/1", "someone")
        app = sbom.add(Component("app", "1.0", "MIT", file="app.zip", sha256="ab" * 32))
        sbom.describe(app)
        lib = Component("lib", "v2", "BSD-3-Clause", url="https://github.com/A/Lib.git", commit="c" * 40)
        sbom.contains(app, sbom.add(lib))
        sbom.contains(app, sbom.add(lib))
        doc = sbom.document()
        self.assertEqual([p["name"] for p in doc["packages"]], ["app", "lib"])
        self.assertEqual(doc["packages"][0]["checksums"][0]["checksumValue"], "ab" * 32)
        self.assertEqual(doc["packages"][1]["downloadLocation"], "git+https://github.com/A/Lib.git@" + "c" * 40)
        self.assertEqual([r["relationshipType"] for r in doc["relationships"]], ["DESCRIBES", "CONTAINS"])

    def test_refuses_what_a_reader_could_not_use(self) -> None:
        sbom = Sbom("app-1", "https://example.invalid/1", "someone")
        part = sbom.add(Component("part", "1", "LicenseRef-Odd"))
        with self.assertRaisesRegex(ValueError, "LicenseRef-Odd"):
            sbom.document()
        sbom.license_text("LicenseRef-Odd", "Odd", "Its terms.")
        with self.assertRaisesRegex(ValueError, "not related"):
            sbom.document()
        sbom.describe(part)
        self.assertEqual(sbom.document()["hasExtractedLicensingInfos"][0]["extractedText"], "Its terms.")
        with self.assertRaisesRegex(ValueError, "two different"):
            sbom.add(Component("part", "1", "MIT"))

    def test_an_unpacked_archive_does_not_answer_for_the_repository_around_it(self) -> None:
        def git(*args: str) -> None:
            subprocess.run(["git", "-C", str(self.root), "-c", "user.name=t", "-c", "user.email=t@example.invalid",
                            *args], check=True, capture_output=True)

        git("init", "-q")
        git("commit", "-q", "--allow-empty", "-m", "one")
        git("tag", "v3")
        inner = self.root / "archive"
        inner.mkdir()
        self.assertIsNone(git_source(inner))
        found = git_source(self.root)
        assert found is not None
        self.assertEqual(found[0], "v3")
        self.assertRegex(found[1], "^[0-9a-f]{40}$")

    def test_package_urls(self) -> None:
        self.assertEqual(github_purl("https://github.com/ObKo/stm32-cmake/", "1"), "pkg:github/obko/stm32-cmake@1")
        self.assertEqual(github_purl("https://example.invalid/a/b", "1"), "")

    def test_embrs_own_covers_every_notice(self) -> None:
        archive = self.root / "embr-9.9.9.tar.gz"
        archive.write_bytes(b"source")
        doc = source_sbom(REPO, "9.9.9", archive).document()
        root = next(p for p in doc["packages"] if p["name"] == "embr")
        self.assertEqual(root["checksums"][0]["checksumValue"], sha256(archive))
        for package in doc["packages"]:
            self.assertNotRegex(package["versionInfo"], "^[0-9a-f]{40}$" if package["name"] != "stm32-cmake" else "^$")
        listed = {p["name"].lower() for p in doc["packages"]}
        listed |= {"freertos kernel", "standalone asio", "raspberry pi pico sdk", "stm32cubef4", "stm32cubeg4"}
        notices = (REPO / "THIRD_PARTY_NOTICES.md").read_text(encoding="utf-8")
        table = [line.split("|")[1] for line in notices.splitlines() if line.startswith("| [")]
        named = [name.lower() for cell in table for name in re.findall(r"\[([^\]]+)\]", cell)]
        self.assertGreater(len(named), 8)
        self.assertEqual([name for name in named if name not in listed], [])


if __name__ == "__main__":
    unittest.main()
