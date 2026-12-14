"""An Embr tree's public API, read from its public headers through Doxygen's
XML output: every file- and namespace-level function, macro, typedef, enum
(with its values), variable, struct and class, with its module, signature and
@since tag."""

from __future__ import annotations

import re
import shutil
import subprocess
import tempfile
import xml.etree.ElementTree as ET
from dataclasses import dataclass
from pathlib import Path

from embr.versioning.modules import Module, owner, public_headers

_MEMBER_KINDS = {"function", "define", "typedef", "enum", "variable"}
_COMPOUND_KINDS = {"struct", "class", "union"}
_COPIED = ("PREDEFINED", "EXPAND_ONLY_PREDEF", "MACRO_EXPANSION", "ALIASES", "ENABLE_PREPROCESSING")


@dataclass
class Symbol:
    """One public name."""

    name: str
    kind: str
    module: str
    since: str | None
    file: Path
    line: int
    signature: str
    parent: str | None = None  # an enum value's enum
    group: str | None = None  # the @name group it is in, if any
    documented: bool = True  # has a comment of its own


def _text(el: ET.Element | None) -> str:
    return re.sub(r"\s+", " ", "".join(el.itertext())).strip() if el is not None else ""


def _since(el: ET.Element) -> str | None:
    """The element's own @since (not a member's)."""
    for part in ("briefdescription", "detaileddescription"):
        desc = el.find(part)
        for sect in desc.iter("simplesect") if desc is not None else ():
            if sect.get("kind") == "since":
                return _text(sect)
    return None


def _group_since(section: ET.Element) -> str | None:
    """A @name group's @since, which its members share."""
    desc = section.find("description")
    for sect in desc.iter("simplesect") if desc is not None else ():
        if sect.get("kind") == "since":
            return _text(sect)
    return None


def _doxyfile_settings(root: Path) -> list[str]:
    """The Doxyfile's preprocessor settings, joined across continuation lines."""
    doxyfile = root / "Doxyfile"
    if not doxyfile.is_file():
        return []
    text = re.sub(r"\\\n", " ", doxyfile.read_text())
    return [line for line in text.splitlines() if line.split("=")[0].strip() in _COPIED]


def extract(root: Path, modules: dict[str, Module], doxygen: str | None = None) -> list[Symbol]:
    """Every public symbol of the tree at root."""
    doxygen = doxygen or shutil.which("doxygen")
    if not doxygen:
        raise RuntimeError("doxygen not found")
    headers = [h for mod in modules.values() for h in public_headers(mod, modules)]
    if not headers:
        return []
    with tempfile.TemporaryDirectory() as tmp:
        cfg = Path(tmp) / "Doxyfile"
        cfg.write_text("\n".join([
            f'INPUT = {" ".join(chr(34) + str(h) + chr(34) for h in headers)}',
            f"OUTPUT_DIRECTORY = {tmp}",
            "GENERATE_XML = YES", "GENERATE_HTML = NO", "GENERATE_LATEX = NO",
            "XML_PROGRAMLISTING = NO", "EXTRACT_ALL = YES", "EXTRACT_STATIC = YES",
            "QUIET = YES", "WARNINGS = NO", "WARN_IF_UNDOCUMENTED = NO", "CASE_SENSE_NAMES = YES",
            *_doxyfile_settings(root),
        ]) + "\n")
        subprocess.run([doxygen, str(cfg)], cwd=root, check=True, stdout=subprocess.DEVNULL)
        return _parse(Path(tmp) / "xml", root, modules, {h.resolve() for h in headers})


def _parse(xml_dir: Path, root: Path, modules: dict[str, Module], headers: set[Path]) -> list[Symbol]:
    by_id: dict[str, Symbol] = {}
    typedef_refs: dict[str, str] = {}
    for xml in sorted(xml_dir.glob("*.xml")):
        if xml.name in ("index.xml", "Doxyfile.xml"):
            continue
        for comp in ET.parse(xml).getroot().iter("compounddef"):
            ckind = comp.get("kind")
            if ckind in _COMPOUND_KINDS:
                _add_compound(comp, root, modules, headers, by_id)
            if ckind not in ("file", "namespace", "group"):
                continue
            for section in comp.findall("sectiondef"):
                group = section.get("kind") == "user-defined"
                for mem in section.findall("memberdef"):
                    if mem.get("kind") not in _MEMBER_KINDS or mem.get("id") in by_id:
                        continue
                    sym = _add_member(mem, root, modules, headers, by_id, typedef_refs)
                    if sym and group:
                        sym.group = f"{xml.name}:{section.findtext('header')}"
                        sym.since = sym.since or _group_since(section)
    # A typedef of a documented struct or enum shares its @since.
    for tid, ref in typedef_refs.items():
        if tid in by_id and by_id[tid].since is None and ref in by_id:
            by_id[tid].since = by_id[ref].since
    for sym in by_id.values():
        if sym.parent:  # enum values share their enum's @since
            sym.since = by_id[sym.parent].since if sym.parent in by_id else sym.since
    return sorted(by_id.values(), key=lambda s: (s.module, str(s.file), s.line, s.name))


def _located(el: ET.Element, root: Path, modules: dict[str, Module], headers: set[Path]):
    loc = el.find("location")
    if loc is None:
        return None
    # Doxygen strips the directory it ran in (root) from the paths it
    # records (STRIP_FROM_PATH's default) when they start with it: on Linux
    # they do; on macOS the temporary directories' /var -> /private/var link
    # keeps them absolute.
    path = (root / loc.get("file", "")).resolve()
    if path not in headers:
        return None
    mod = owner(path, modules)
    return (path, int(loc.get("line", "0")), mod.name) if mod else None


def _add_compound(comp, root, modules, headers, by_id) -> None:
    where = _located(comp, root, modules, headers)
    if not where:
        return
    members = []
    for mem in comp.iter("memberdef"):
        if mem.get("prot") == "public":
            members.append(f'{_text(mem.find("type"))} {mem.findtext("name")}{_text(mem.find("argsstring"))}')
    name = (comp.findtext("compoundname") or "").split("::")[-1]
    by_id[comp.get("id")] = Symbol(name, comp.get("kind"), where[2], _since(comp), where[0], where[1],
                                   "; ".join(members))


def _add_member(mem, root, modules, headers, by_id, typedef_refs) -> Symbol | None:
    where = _located(mem, root, modules, headers)
    if not where:
        return None
    kind, name = mem.get("kind"), mem.findtext("name") or ""
    if kind == "define":
        params = [p.findtext("defname") or "" for p in mem.iter("param")]
        sig = name + (f'({", ".join(params)})' if mem.find("param") is not None else "") + " " + _text(mem.find("initializer"))
    elif kind == "enum":
        sig = "enum " + ", ".join(f'{v.findtext("name")}{_text(v.find("initializer"))}' for v in mem.iter("enumvalue"))
        for v in mem.iter("enumvalue"):
            by_id[v.get("id")] = Symbol(v.findtext("name") or "", "enumvalue", where[2], None, where[0], where[1],
                                        _text(v.find("initializer")), parent=mem.get("id"))
    else:
        sig = f'{_text(mem.find("type"))} {name}{_text(mem.find("argsstring"))} {_text(mem.find("initializer"))}'
    if kind == "typedef":
        ref = mem.find("type/ref")
        if ref is not None:
            typedef_refs[mem.get("id")] = ref.get("refid")
    sym = Symbol(name, kind, where[2], _since(mem), where[0], where[1], sig.strip())
    sym.documented = bool(_text(mem.find("briefdescription")) or _text(mem.find("detaileddescription")))
    by_id[mem.get("id")] = sym
    return sym
