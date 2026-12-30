"""Find upstream code in the camera compiler inputs and resolve its license."""

from dataclasses import dataclass, field
import json
from pathlib import Path
import re
import subprocess

from toolchains import arm_runtime

NOTICE = re.compile(
    r"^\s*(?:[/#*;!]+\s*)?"
    r"(?:Copyright\s*(?:\(c\)|©|[0-9]{4})|SPDX-FileCopyrightText:).*|"
    r"Permission is hereby granted, free of charge|Licensed under the Apache License|"
    r"Redistribution and use in source and binary forms|zlib/libpng license|"
    r"^\s*(?:[/#*;!]+\s*)?SPDX-License-Identifier:\s*([^\n*]+)",
    re.I | re.M,
)
PROJECT_LICENSES = {"GPL-2.0", "GPL-2.0+", "GPL-2.0-only", "GPL-2.0-or-later"}
LICENSE_FILE = re.compile(r"^(?:licen[cs]e|copying|ofl)(?:[._-].*)?$", re.I)


def git(root, *args):
    return subprocess.check_output(["git", "-C", root, *args], text=True).strip()


def license_id(text):
    if "Apache-2.0" in text and "GPL-2.0-or-later" in text:
        return "Apache-2.0 OR GPL-2.0-or-later"
    if "Permission is hereby granted, free of charge" in text:
        return "MIT"
    if re.search(r"Apache License\s+Version 2\.0", text):
        return "Apache-2.0"
    if "ISC License" in text or re.search(
        r"Permission to use, copy, modify, and/or distribute this software for\s+"
        r"any\s+purpose with or without fee is hereby granted", text
    ):
        return "ISC"
    if "1-clause BSD" in text:
        return "BSD-1-Clause"
    if "Redistribution and use in source and binary forms" in text:
        return "BSD-3-Clause" if re.search(r"neither the name|may not be used to endorse", text, re.I) else "BSD-2-Clause"
    if "zlib/libpng license" in text:
        return "Zlib"
    if re.search(r"SIL OPEN FONT LICENSE\s+Version 1\.1", text):
        return "OFL-1.1"
    return None


def source_notice(text):
    for match in re.finditer(r"/\*[\s\S]*?\*/", text):
        notice = match[0]
        if license_id(notice):
            return notice
    return None


def foreign_notice(text):
    for notice in NOTICE.finditer(text):
        if notice[1] is not None:
            if notice[1].strip().removesuffix("*/").strip() in PROJECT_LICENSES:
                continue
        elif re.search(r"\bFujiMod contributors\b", notice[0], re.I):
            continue
        return True
    return False


@dataclass
class Upstream:
    name: str
    version: str
    source: str
    texts: dict[str, str] = field(default_factory=dict)

    def add_license(self, text, path):
        identifier = license_id(text)
        if identifier is None:
            raise ValueError(f"{path}: cannot identify the upstream license")
        self.texts[text] = identifier

    def component(self):
        licenses = sorted(set(self.texts.values()))
        if not licenses:
            raise ValueError(f"{self.name}: no local license text")
        return dict(name=self.name, version=self.version, source=self.source,
                    license=" AND ".join(f"({item})" if len(licenses) > 1 and " OR " in item
                                         else item for item in licenses),
                    texts=sorted(self.texts), products=["camera"])


class CameraLicenses:
    def __init__(self, root, compiler=None, *, facts=None):
        self.root = root.resolve()
        self.facts = facts if facts is not None else json.loads(
            Path(__file__).with_name("camera_upstream.json").read_text())
        self.modules = {}
        self.module_keys = {}
        self.pins = {}
        self.upstreams = {}
        self.visited = set()
        self.generated_names = set()
        # Header directory -> the compiler that ships it.
        self.compiler_headers = {}
        if compiler is not None:
            self.add_compiler(compiler)

    def add_compiler(self, compiler):
        for name in ("include", "include-fixed"):
            path = Path(subprocess.check_output(
                [compiler, f"-print-file-name={name}"], text=True).strip())
            if path.is_absolute():
                self.compiler_headers[path.resolve()] = compiler

    def gitlinks(self, root):
        if root not in self.modules:
            self.modules[root] = {
                root / name: revision
                for entry in git(root, "ls-tree", "-rz", "HEAD").split("\0")
                for fields, _, name in [entry.partition("\t")]
                if fields.startswith("160000 commit ")
                for revision in [fields.split()[2]]
            }
        return self.modules[root]

    def submodule_pin(self, root, directory, revision):
        if directory not in self.pins:
            if git(directory, "rev-parse", "HEAD") != revision:
                raise ValueError(f"{directory}: checkout differs from its gitlink")
            module_path = directory.relative_to(root).as_posix()
            if root not in self.module_keys:
                keys = git(root, "config", "-f", ".gitmodules", "--get-regexp", r"^submodule\..*\.path$")
                names = {}
                for row in keys.splitlines():
                    key, value = row.split(maxsplit=1)
                    names.setdefault(value, key)
                self.module_keys[root] = names
            key = self.module_keys[root].get(module_path)
            if not key:
                raise ValueError(f"{directory}: no submodule metadata")
            repository = git(root, "config", "-f", ".gitmodules", "--get", key[:-4] + "url")
            self.pins[directory] = {"repository": repository, "revision": revision}
        return self.pins[directory]

    def module_origin(self, path, root):
        for directory, revision in self.gitlinks(root).items():
            if not path.is_relative_to(directory):
                continue
            facts = self.submodule_pin(root, directory, revision)
            return self.module_origin(path, directory) or (directory, facts)
        return None

    def upstream(self, directory, facts, path, text):
        version = facts.get("version") or facts["revision"]
        repository = facts.get("repository", "").removesuffix(".git")
        source = facts.get("source") or f"{repository}/tree/{version}"
        name = facts.get("name") or repository.rsplit("/", 1)[-1]
        if not name or not version or not source.startswith("https://"):
            raise ValueError(f"{path}: upstream identity needs a pinned source")
        key = (name, version, source)
        component = self.upstreams.setdefault(key, Upstream(*key))
        if not component.texts:
            root = directory if directory.is_dir() else directory.parent
            files = [root / facts["license_file"]] if "license_file" in facts else sorted(
                item for item in root.iterdir() if item.is_file() and LICENSE_FILE.fullmatch(item.name))
            texts = [(file, file.read_text()) for file in files]
            for file, notice in texts:
                if license_id(notice):
                    component.add_license(notice, file)
            if files and not component.texts:
                raise ValueError(f"{root}: no identifiable license in {', '.join(p.name for p in files)}")
        # Mixed-license snapshots may carry additional full notices in compiled sources.
        if (notice := source_notice(text)) is not None:
            identifier = license_id(notice)
            if not component.texts or identifier not in component.texts.values():
                component.add_license(notice, path)
        if not component.texts:
            raise ValueError(f"{path}: no local upstream license file or source notice")

    def add(self, path):
        path = Path(path).resolve()
        if path in self.visited:
            return
        self.visited.add(path)
        for directory, compiler in self.compiler_headers.items():
            if path.is_relative_to(directory):
                self.add_compiler_headers(compiler)
                return
        text = path.read_text(errors="replace")
        relative = path.relative_to(self.root).as_posix() if path.is_relative_to(self.root) else None
        copy = self.facts["copies"].get(relative)
        if copy is None and foreign_notice(text):
            copy = self.facts["generated_copies"].get(path.name)
        if copy:
            self.add(self.root / copy)
            return
        if (origin := self.module_origin(path, self.root)) is not None:
            self.upstream(*origin, path, text)
            return
        for tree, facts in self.facts["snapshots"].items():
            if relative in facts.get("extra_files", ()):
                self.upstream(self.root / tree, facts, path, text)
                return
        for directory in (path, *path.parents):
            if not directory.is_relative_to(self.root):
                break
            if facts := self.facts["snapshots"].get(directory.relative_to(self.root).as_posix()):
                self.upstream(directory, facts, path, text)
                return
        if foreign_notice(text):
            raise ValueError(f"{path}: foreign copyright or license notice has no pinned upstream provenance")

    def add_compiler_headers(self, compiler):
        version = subprocess.check_output([compiler, "-dumpversion"], text=True).strip()
        key = ("GCC target headers", version, f"https://gcc.gnu.org/git/?p=gcc.git;a=tree;hb=refs/tags/releases/gcc-{version}")
        if key not in self.upstreams:
            self.add_runtime_license(key, self.root / "toolchains/licenses", "GPL-3.0.txt",
                                     "GCC-RUNTIME-EXCEPTION-3.1.txt")

    def add_runtime_license(self, key, directory, gpl, exception):
        self.upstreams[key] = Upstream(*key, {
            (directory / gpl).read_text(): "GPL-3.0-only WITH GCC-exception-3.1",
            (directory / exception).read_text(): "GPL-3.0-only WITH GCC-exception-3.1",
        })

    def add_receipt(self, receipt):
        for path in receipt["sources"]:
            self.add(path)
        for path in receipt["generated"]:
            self.add(path)
            self.generated_names.add(Path(path).name)
        for path in receipt["archives"]:
            self.add_archive(Path(path))

    def add_boot_inputs(self):
        files = json.loads(subprocess.check_output([
            "cargo", "run", "--locked", "--offline", "--quiet",
            "--manifest-path", "tools/sd-card-loaders/Cargo.toml", "--", "sd-boot-v2-source-inputs",
        ], cwd=self.root))
        for name in files:
            path = self.root / name
            # The loader's settings codec products are generated by a separate Ninja request.
            # The checked-in generator and the identical jsmn header are covered by the image inputs.
            if path.is_file():
                self.add(path)
            elif not path.is_relative_to(self.root / "decomp/mods/lib/settings/generated"):
                raise ValueError(f"{path}: missing SD boot source")

    def add_archive(self, path):
        if path in self.visited:
            return
        if path.name != "libgcc.a" or arm_runtime.digest(path) != arm_runtime.ARCHIVE_SHA256:
            raise ValueError(f"{path}: no pinned upstream archive provenance")
        self.visited.add(path)
        version = arm_runtime.MEMBER.split("/")[0].split("-")[3]
        self.add_runtime_license(("GNU Arm Toolchain libgcc", version, arm_runtime.URL),
                                 self.root / "toolchains/licenses", "GPL-3.0.txt",
                                 "GCC-RUNTIME-EXCEPTION-3.1.txt")

    def components(self):
        return [self.upstreams[key].component() for key in sorted(self.upstreams)]
