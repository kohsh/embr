"""Writes software bills of materials (SBOMs) as SPDX 2.3 JSON.

  python3 python/embr/sbom.py source --version 1.2.3 --archive dist/embr-1.2.3.tar.gz --out dist/embr-1.2.3.spdx.json

`Sbom` collects packages and what contains what; `git_source()` says which
version of a fetched dependency a build really used. Products use both to
describe their binaries. `source` writes Embr's own: a source archive, which
contains no third-party code but the documentation theme, and the libraries a
build of it fetches.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import subprocess
import sys
import uuid
from dataclasses import dataclass, field
from datetime import datetime, timezone
from pathlib import Path
from typing import Any


@dataclass(frozen=True)
class Component:
    """One piece of software: @p license is an SPDX expression, @p purl a package URL."""

    name: str
    version: str
    license: str
    supplier: str = ""
    url: str = ""
    commit: str = ""
    purl: str = ""
    file: str = ""
    sha256: str = ""
    comment: str = ""


@dataclass
class Sbom:
    """An SPDX document under construction."""

    name: str
    #: A URL no other document has; it need not lead anywhere.
    namespace: str
    creator: str
    created: datetime = field(default_factory=lambda: datetime.now(timezone.utc))
    _packages: dict[str, dict[str, Any]] = field(default_factory=dict)
    _relations: list[tuple[str, str, str]] = field(default_factory=list)
    _license_texts: dict[str, tuple[str, str]] = field(default_factory=dict)

    def license_text(self, ref: str, name: str, text: str) -> None:
        """Explains a licence that has no SPDX identifier (@p ref: LicenseRef-...)."""
        self._license_texts[ref] = (name, text)

    def add(self, part: Component) -> str:
        """Adds @p part once, and returns its ID."""
        key = "-".join(p for p in (part.name, part.version, part.file) if p)
        ident = "SPDXRef-" + re.sub(r"[^A-Za-z0-9.-]+", "-", key).strip("-")
        entry: dict[str, Any] = {
            "SPDXID": ident,
            "name": part.name,
            "versionInfo": part.version,
            "supplier": f"Organization: {part.supplier}" if part.supplier else "NOASSERTION",
            "downloadLocation": _location(part),
            "filesAnalyzed": False,
            "licenseConcluded": part.license,
            "licenseDeclared": part.license,
            "copyrightText": "NOASSERTION",
        }
        if part.file:
            entry["packageFileName"] = part.file
        if part.sha256:
            entry["checksums"] = [{"algorithm": "SHA256", "checksumValue": part.sha256}]
        if part.purl:
            entry["externalRefs"] = [{
                "referenceCategory": "PACKAGE-MANAGER",
                "referenceType": "purl",
                "referenceLocator": part.purl,
            }]
        if part.comment:
            entry["comment"] = part.comment
        known = self._packages.setdefault(ident, entry)
        if known != entry:
            raise ValueError(f"two different packages called {ident}")
        return ident

    def describe(self, ident: str) -> None:
        """@p ident is something the document is about."""
        self._relate("SPDXRef-DOCUMENT", "DESCRIBES", ident)

    def contains(self, whole: str, part: str) -> None:
        self._relate(whole, "CONTAINS", part)

    def builds_with(self, whole: str, part: str) -> None:
        """Building @p whole fetches @p part, which isn't in it."""
        self._relate(part, "BUILD_DEPENDENCY_OF", whole)

    def _relate(self, left: str, kind: str, right: str) -> None:
        if (left, kind, right) not in self._relations:
            self._relations.append((left, kind, right))

    def document(self) -> dict[str, Any]:
        """The SPDX document. Refuses unexplained licences and loose packages."""
        text = json.dumps(list(self._packages.values()))
        unexplained = set(re.findall(r"LicenseRef-[A-Za-z0-9.-]+", text)) - set(self._license_texts)
        if unexplained:
            raise ValueError(f"no text for {', '.join(sorted(unexplained))}")
        linked = {end for left, _, right in self._relations for end in (left, right)}
        loose = set(self._packages) - linked
        if loose:
            raise ValueError(f"not related to anything: {', '.join(sorted(loose))}")
        doc: dict[str, Any] = {
            "spdxVersion": "SPDX-2.3",
            "dataLicense": "CC0-1.0",
            "SPDXID": "SPDXRef-DOCUMENT",
            "name": self.name,
            "documentNamespace": self.namespace,
            "creationInfo": {
                "created": self.created.strftime("%Y-%m-%dT%H:%M:%SZ"),
                "creators": [f"Organization: {self.creator}", "Tool: embr.sbom"],
            },
            "packages": sorted(self._packages.values(), key=lambda p: str(p["SPDXID"])),
            "relationships": [
                {"spdxElementId": left, "relationshipType": kind, "relatedSpdxElement": right}
                for left, kind, right in self._relations
            ],
        }
        if self._license_texts:
            doc["hasExtractedLicensingInfos"] = [
                {"licenseId": ref, "name": name, "extractedText": body}
                for ref, (name, body) in sorted(self._license_texts.items())
                if ref in text
            ]
        return doc

    def write(self, path: Path) -> None:
        path.write_text(json.dumps(self.document(), indent=2) + "\n", encoding="utf-8")


def _location(part: Component) -> str:
    if not part.url:
        return "NOASSERTION"
    if part.commit:
        base = part.url.rstrip("/").removesuffix(".git")
        return f"git+{base}.git@{part.commit}"
    return part.url


def github_purl(url: str, version: str) -> str:
    """The package URL of a GitHub repository at @p version, "" for other hosts."""
    match = re.match(r"https://github\.com/([^/]+)/([^/]+?)(?:\.git)?/?$", url)
    return f"pkg:github/{match[1].lower()}/{match[2].lower()}@{version}" if match else ""


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def git_source(folder: Path) -> tuple[str, str, str] | None:
    """(version, commit, URL) of the git checkout at @p folder. None if it isn't
    one: an unpacked archive inside another repository would answer for that."""

    def git(*args: str) -> str:
        done = subprocess.run(["git", "-C", str(folder), *args], capture_output=True, text=True)
        return done.stdout.strip() if done.returncode == 0 else ""

    top = git("rev-parse", "--show-toplevel")
    if not top or Path(top).resolve() != folder.resolve():
        return None
    commit = git("rev-parse", "HEAD")
    version = git("describe", "--tags", "--exact-match") or commit
    return version, commit, git("remote", "get-url", "origin")


#: What a build of Embr fetches: (name, SPDX licence, supplier, URL, file with
#: the pin, pattern of the pin).
FETCHED: tuple[tuple[str, str, str, str, str, str], ...] = (
    ("Monocypher", "BSD-2-Clause OR CC0-1.0", "Loup Vaillant", "https://github.com/LoupVaillant/Monocypher",
     "cmake/EmbrMonocypher.cmake", r"GIT_TAG\s+(\S+)(?:\s+#\s*(\S+))?"),
    ("asio", "BSL-1.0", "Christopher M. Kohlhoff", "https://github.com/chriskohlhoff/asio",
     "cmake/EmbrHostDeps.cmake", r"chriskohlhoff/asio[^)]*?GIT_TAG\s+(\S+)(?:\s+#\s*(\S+))?"),
    ("CLI11", "BSD-3-Clause", "University of Cincinnati", "https://github.com/CLIUtils/CLI11",
     "cmake/EmbrHostDeps.cmake", r"CLIUtils/CLI11[^)]*?GIT_TAG\s+(\S+)(?:\s+#\s*(\S+))?"),
    ("GoogleTest", "BSD-3-Clause", "Google", "https://github.com/google/googletest",
     "cmake/EmbrHostDeps.cmake", r"google/googletest[^)]*?GIT_TAG\s+(\S+)(?:\s+#\s*(\S+))?"),
    ("FreeRTOS-Kernel", "MIT", "Amazon Web Services", "https://github.com/FreeRTOS/FreeRTOS-Kernel",
     "src/os/freertos/CMakeLists.txt", r"GIT_TAG\s+(\S+)(?:\s+#\s*(\S+))?"),
    ("stm32-cmake", "MIT", "ObKo", "https://github.com/ObKo/stm32-cmake",
     "cmake/EmbrFirmwareTarget.cmake", r"ObKo/stm32-cmake[^)]*?GIT_TAG\s+(\S+)(?:\s+#\s*(\S+))?"),
    ("pico-sdk", "BSD-3-Clause", "Raspberry Pi Ltd", "https://github.com/raspberrypi/pico-sdk",
     "cmake/EmbrPicoSdk.cmake", r'EMBR_PICO_SDK_TAG "([^"]+)"'),
)

#: stm32-cmake fetches these, in the versions this commit of it names
#: (cmake/stm32/f4.cmake and g4.cmake; cmsis_core's is in the STM32Cube release).
STM32_CMAKE_COMMIT = "8cafff4e6fc97bbdee786129fcd79180d757014e"
STM32_LIBRARIES: tuple[tuple[str, str, str], ...] = (
    ("cmsis_core", "v5.6.0", "Apache-2.0"),
    ("cmsis_device_f4", "v2.6.9", "Apache-2.0"),
    ("cmsis_device_g4", "v1.2.1", "Apache-2.0"),
    ("stm32f4xx_hal_driver", "v1.8.2", "BSD-3-Clause"),
    ("stm32g4xx_hal_driver", "v1.2.1", "BSD-3-Clause"),
)

THEME = Component(
    name="doxygen-awesome-css", version="2.5.0", license="MIT AND Apache-2.0", supplier="jothepro",
    url="https://github.com/jothepro/doxygen-awesome-css", purl="pkg:github/jothepro/doxygen-awesome-css@v2.5.0",
    comment="The documentation site's theme (docs/theme/), with icons under Apache-2.0.")


def source_sbom(repo: Path, version: str, archive: Path) -> Sbom:
    """Embr's own SBOM, for its source archive."""
    home = "https://github.com/kohsh/embr"
    sbom = Sbom(f"embr-{version}", f"{home}/releases/tag/v{version}/sbom-{uuid.uuid4()}", "kohsh")
    root = sbom.add(Component(
        name="embr", version=version, license="MIT", supplier="kohsh",
        url=f"{home}/releases/download/v{version}/{archive.name}", purl=github_purl(home, f"v{version}"),
        file=archive.name, sha256=sha256(archive)))
    sbom.describe(root)
    sbom.contains(root, sbom.add(THEME))
    for name, licence, supplier, url, pin_file, pattern in FETCHED:
        match = re.search(pattern, (repo / pin_file).read_text(encoding="utf-8"), re.S)
        if not match:
            raise ValueError(f"{pin_file}: no pin found for {name}")
        pin = match[1]
        is_commit = re.fullmatch(r"[0-9a-f]{40}", pin) is not None
        # A commit's comment names its release.
        release = match[2] if len(match.groups()) > 1 and match[2] else pin
        if name == "stm32-cmake" and pin != STM32_CMAKE_COMMIT:
            raise ValueError("stm32-cmake moved: check the versions in STM32_LIBRARIES")
        sbom.builds_with(root, sbom.add(Component(
            name=name, version=release, license=licence, supplier=supplier, url=url,
            commit=pin if is_commit else "", purl=github_purl(url, release))))
    for name, version_, licence in STM32_LIBRARIES:
        url = f"https://github.com/STMicroelectronics/{name}"
        sbom.builds_with(root, sbom.add(Component(
            name=name, version=version_, license=licence, supplier="STMicroelectronics", url=url,
            purl=github_purl(url, version_))))
    idf = re.search(r'DEFAULT_ESPIDF_VERSION = "([^"]+)"',
                    (repo / "python/embr/workbench/config.py").read_text(encoding="utf-8"))
    if not idf:
        raise ValueError("python/embr/workbench/config.py: no DEFAULT_ESPIDF_VERSION")
    url = "https://github.com/espressif/esp-idf"
    sbom.builds_with(root, sbom.add(Component(
        name="esp-idf", version=idf[1], license="Apache-2.0", supplier="Espressif Systems", url=url,
        purl=github_purl(url, idf[1]), comment="An external install, for the ESP32 boards only.")))
    return sbom


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=(__doc__ or "").splitlines()[0])
    commands = parser.add_subparsers(dest="command", required=True)
    source = commands.add_parser("source", help="Embr's own SBOM, for a source archive")
    source.add_argument("--repo", type=Path, default=Path.cwd())
    source.add_argument("--version", required=True)
    source.add_argument("--archive", type=Path, required=True)
    source.add_argument("--out", type=Path, required=True)
    args = parser.parse_args(argv)
    try:
        source_sbom(args.repo, args.version, args.archive).write(args.out)
    except (OSError, ValueError) as error:
        print(f"embr.sbom: {error}", file=sys.stderr)
        return 1
    print(f"Wrote {args.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
