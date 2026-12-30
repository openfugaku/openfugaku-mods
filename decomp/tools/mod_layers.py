"""Layers of mod code: what a mod or library may contain, use and be named.

The design is decomp/mods/LAYERS.md. A mod.json or lib.json declares its
layer with "layer"; `check` enforces that layer's rules. `todo` lists, from
the tree as it is, what stands between every other component and a layer.

    python -m decomp.tools.mod_layers            # the to-do list
    python -m decomp.tools.mod_layers todo NAME  # one mod or lib/NAME in detail
    python -m decomp.tools.mod_layers check      # fail on a broken declared layer
    python -m decomp.tools.mod_layers check NAME # the same, and NAME must declare one
    python -m decomp.tools.mod_layers measure   # report every package rule violation
    python -m decomp.tools.mod_layers plan NAME  # one interface of the plan and every row planned into it
    python -m decomp.tools.mod_layers snapshot   # record today's totals in decomp/mods/layers-progress.jsonl
"""
from __future__ import annotations

import argparse
from collections import Counter
import datetime
from dataclasses import dataclass, field
from difflib import SequenceMatcher
from functools import cached_property
import json
import os
from pathlib import Path
import re
import subprocess
import sys

from decomp.tools import hook_rename, mod, mod_hook_policy, mod_library_dependencies, mod_package, mod_package_layout, mod_stock_package, strict_json
from tools.ctest.run import MANIFEST_NAME as C_TEST_MANIFEST
from tools.firmware_registry import RegistryError
from tools.workspace import sparse
from decomp.tools import cdefs

# The top-level directories the check reads: the mods and the code they build
# with, the firmware registry, and the registry's and the builder's own files.
READS = ("decomp", "firmware", "tools")
LAYERS = ("feature", "interface", "implementation", "pure")
# A mod is always a feature; mechanism lives in libraries.
MOD_LAYERS = ("feature",)
# Layers whose code is the same on every camera, on a computer and in a browser.
CAMERA_NEUTRAL = ("feature", "interface", "pure")
# How a message names each layer.
NOUNS = {"feature": "a feature", "interface": "an interface", "implementation": "an implementation",
         "pure": "a pure library"}
# The portable layers each layer's own "libs" may name; providers are checked by ownership.
MAY_USE = {
    "feature": frozenset({"feature", "interface", "pure"}),
    "interface": frozenset({"interface", "pure"}),
    "pure": frozenset({"pure"}),
}
# An implementation's folder is named for a processor generation or one of these:
# the computer, the browser, and code every camera generation shares because the
# stock names it calls exist on all of them.
HOST_SCOPES = ("host", "web", "camera")
ARCHITECTURES = ("arm32", "aarch64")
ARCHITECTURE_NAMES = frozenset({"arm32", "aarch64", "armv7a"})
FAMILY_SECTIONS = ("xpp", "xp4", "aarch64")
FAMILY_TARGET_SECTIONS = ("xpp_targets", "xp4_targets")
SELECTION_KEYS = ("target_libs", "soc_libs")
BODY_WIRING_KEYS = frozenset({"target_libs", "targets", "target_sources", "target_requires_mods",
                              "unported", *FAMILY_TARGET_SECTIONS})
# Manifest keys that bind code to one firmware's stock code, memory or builds.
FIRMWARE_KEYS = ("symbols", "layout_fields", "owns_stock", "replaces_stock", "allow_raw", "stock_fallbacks",
                 "targets", "unported", "target_requires_mods", "audit")
# Manifest keys that read a located value by one name on every body: data, not
# code. An interface's shared code may read one; needing one is no reason for a
# provider. A feature asks an interface, and a pure library takes arguments.
CATALOG_VALUE_KEYS = ("target_fields", "firmware_target_fields")
STOCK_PACKAGE_RULE = "stock-package"
STOCK_DECLARATIONS = frozenset({"symbols", "layout_fields"})
STOCK_HEADER_ROOTS = ("app", "include", "kernel/src")
# Top-level libraries named for one generation or body from before the folder
# rule. The list only shrinks: check refuses a name that is not on it.
MISPLACED = "misplaced-libraries.json"
# The mods and libraries that had no layer when new work began to need one:
# a mod's directory name, or lib/NAME for a library. The list only shrinks: a
# mod or library that is not on it declares a layer.
BEFORE = "ratchets/before-layers.txt"
# The per-family copies mods held when the rule against another one began. The
# list only shrinks: a copy that is gone, or whose mod declares a layer, leaves it.
COPIES = "per-family-copies"
# The "weak_calls" entries manifests held when new ones stopped being allowed,
# one "component name" per line. The list only shrinks (LAYERS.md, weak-calls).
WEAK_CALLS = "weak-calls"
# Layer findings the owner accepted so a component could land before it was
# finished, one "component category path: message" per line, without line
# numbers. The list only shrinks: an entry that no longer matches is refused.
LAYER_EXCEPTIONS = "layer-exceptions"
# What a feature that still uses a library from before the rules is not yet
# held to: the old library's interface makes its caller place the state it
# shares, and the feature builds for the processors that library builds for.
OWED_WITH_OLD_LIBRARIES = ("placement", "processor")
# Where every library and shipped mod goes: the interfaces, a destination per
# library and what leaves each mod.
PLAN = "restructure.json"
DESTINATION = re.compile(r"^(?:pure|feature-lib|probe|interface (?P<interface>[\w-]+)"
                         r"|impl (?P<implementation>[\w-]+)/[\w/-]+|fact (?P<fact>[\w-]+)/[\w-]+: .+"
                         r"|split: .+|merge-into (?P<merge>[\w/-]+)|retire: .+|program [\w-]+|unsure: .+)$")
# The interface a split or a mod's moves sends code to, where prose surrounds the destinations.
SENT_TO = re.compile(r"(?:(?:impl|fact) ([\w-]+)/|-> interface ([\w-]+))")
# What the catalog says of an interface. operations is what a caller can ask
# for; not is what is deliberately outside it; queries is what only some
# generations can do; provisional is what today's shape takes from one generation.
CATALOG_LISTS = ("operations", "not", "queries", "provisional")
CATALOG_FIELDS = {"group", "capability", "platform_providers", *CATALOG_LISTS}
# A library's row: where it goes, and for one read part by part, how much of
# it is pure and how much must touch the camera, the storage it owns, and the
# reader's verdict on the row.
ROW_FIELDS = {"to", "confidence", "why", "pure_lines", "platform_lines", "storage", "review"}
REVIEWS = ("row-right", "thin-already", "more-pure", "all-data", "owns-storage")
# Logic written more than once across libraries: the copies and what replaces them.
GROUP_FIELDS = {"what", "libraries", "to"}
# The totals recorded by `snapshot`, one JSON object per line, so the counts are a trend.
PROGRESS = "layers-progress.jsonl"
# The layer a library declares once a destination of this kind is carried out in place.
DONE_IN_PLACE = {"pure": "pure", "feature-lib": "feature", "interface": "interface"}
# How the report names where a library's lines are, or are planned to go.
LINE_KINDS = {"pure": "pure", "feature": "shared feature code", "feature-lib": "shared feature code",
              "interface": "service shared code", "implementation": "platform-specific", "impl": "platform-specific",
              "program": "platform-specific", "fact": "to become located values", "merge-into": "duplicates",
              "split": "to split", "retire": "retiring", "probe": "development only", "unsure": "undecided",
              "unplanned": "undecided"}
# How the catalog describes an interface; nothing is enforced by it.
GROUPS = ("kernel", "devices", "camera", "services")
INCLUDE = re.compile(r'^[ \t]*#[ \t]*include[ \t]*(["<])([^">\n]+)[">]', re.M)
HOOK_RATCHET = "hook-declarations"
PLACEMENT = re.compile(r"\b(?:X70|FM)_(?:SHARED|DATA_REGION(?:_ZERO)?)\b")
INLINE_ASSEMBLY = re.compile(r"\b(?:__asm__|__asm|asm)\s*(?:volatile\s*)?\(")
# Instructions that read or change processor state rather than compute a value.
PROCESSOR_STATE = re.compile(r"\b(?:mrc|mcr|mrs|msr|cpsid|cpsie|svc|wfi|sys|dc|ic)\b[ \t]+[\w#]", re.I)
PROCESSOR_CONDITION = re.compile(r"^[ \t]*#[ \t]*(?:if|ifdef|ifndef|elif)\b[^\n]*"
                                 r"\b(?:__aarch64__|__arm__|__thumb__|__LP64__|__ILP32__|__SIZEOF_POINTER__)\b", re.M)
# A memory address kept in a 32-bit number is cut short on a 64-bit processor.
ADDRESS_INTEGER = re.compile(r"\b(?:unsigned\s+int|unsigned|uint32_t|u32)\s+(?:\w+_)?(?:address|addr|pointer|ptr)(?:_\w+)?\b"
                             r"|\(\s*(?:unsigned\s+int|unsigned|uint32_t|u32)\s*\)\s*&")
# A name declared as optional and defined elsewhere: a dependency the manifest does not show.
WEAK_EXTERN = re.compile(r"^[ \t]*extern\b[^;{]*__attribute__\s*\(\(\s*weak\s*\)\)[^;{]*;", re.M)
WEAK_ATTRIBUTE = re.compile(r"__attribute__\s*\(\(\s*weak\s*\)\)")
# The name one such declaration declares: the identifier before "(" or "[", or the last declarator word.
WEAK_NAME = re.compile(r"\b([A-Za-z_]\w*)\s*(?:\(|\[|=|;|$)")
# A file-scope definition of a variable a weak name may resolve to, outside any function.
DATA_DEFINITION = re.compile(r"^[ \t]*(?:const\s+|volatile\s+|X70_SHARED\s+|FM_SHARED\s+|static\s+)*"
                             r"(?:unsigned\s+|signed\s+)?(?:char|short|int|long|float|double|u8|u16|u32|u64|"
                             r"s8|s16|s32|struct\s+\w+|union\s+\w+|\w+_t)\s+([A-Za-z_]\w*)\s*"
                             r"(?:\[[^\]\n]*\])*\s*(?:=|;)", re.M)
LONG = re.compile(r"\blong\b(?:\s+long\b)?")
# A writable array defined at file scope: storage the library owns. A pure
# library takes its buffers as arguments, so the caller decides where they live.
STORAGE = re.compile(
    r"^(?:(?:static|volatile|X70_SHARED|FM_SHARED)\s+)*(?!const\b|extern\b|typedef\b|return\b|static\s+const\b)"
    r"(?:(?:unsigned|signed)\s+)?(?:char|short|int|long|float|double|u8|u16|u32|u64|s8|s16|s32|struct\s+\w+|union\s+\w+|\w+_t)"
    r"\s+\w+\s*(?:\[[^\]\n]*\])+\s*(?:__attribute__\s*\(\(.*?\)\)\s*)?(?:=|;)", re.M)
BITFIELD = re.compile(r"\b[A-Za-z_]\w*\s*:\s*\d+\s*;")
# A struct and its members, and a function pointer member or declarator.
STRUCT_BODY = re.compile(r"\bstruct\s+(\w+)\s*\{([^{}]*)\}")
FUNCTION_POINTER = re.compile(r"\(\s*\*\s*(?:const\s+)?\w+\s*\)\s*\(")
# An initialized definition of a struct: the table a provider fills.
STRUCT_DEFINITION = r"\bstruct\s+{}\s+(?:const\s+)?(\w+)\s*(?:\[[^\]\n]*\])?\s*(?:__attribute__\s*\(\(.*?\)\)\s*)?=\s*\{{"
# An initialized array of functions: dispatch by index, which links every entry.
FUNCTION_ARRAY = re.compile(r"^(?![ \t]*extern\b)[^\n;{}]*\(\s*\*\s*(?:const\s+)?(\w+)\s*\[[^\]\n]*\]\s*\)"
                            r"\s*\([^)]*\)\s*=\s*\{", re.M)

FINDING_ORDER = ("manifest", "layout", "processor", "dependency", "undeclared", "selection", "hook", "stock-name",
                 "stock-include", "include", "placement", "storage", "assembly", "width")
# Findings in a component's own files and manifest; the rest describe its libraries.
OWN_FINDINGS = ("manifest", "layout", "processor", "hook", "stock-name", "stock-include", "placement",
                "storage", "assembly", "width")
FINDING_NOUNS = {  # (one, several)
    "manifest": ("firmware-specific manifest key", "firmware-specific manifest keys"),
    "layout": ("folder out of place", "folders out of place"),
    "processor": ("tie to one processor width", "ties to one processor width"),
    "dependency": ("library outside the layer", "libraries outside the layer"),
    "undeclared": ("use of a library it does not declare", "uses of libraries it does not declare"),
    "selection": ("selection outside the rules", "selections outside the rules"),
    "hook": ("firmware patch", "firmware patches"),
    "stock-name": ("stock address name", "stock address names"),
    "stock-include": ("stock or hook header", "stock or hook headers"),
    "include": ("header from outside the layer", "headers from outside the layer"),
    "placement": ("memory placement", "memory placements"),
    "storage": ("buffer of its own", "buffers of its own"),
    "assembly": ("use of assembly", "uses of assembly"),
    "width": ("width-dependent declaration", "width-dependent declarations"),
}


@dataclass(frozen=True)
class Finding:
    component: str
    category: str
    message: str
    path: str = ""
    line: int = 0

    def __str__(self):
        where = f"{self.path}:{self.line}: " if self.line else f"{self.path}: " if self.path else ""
        return f"{self.component}: {where}{self.message}"


@dataclass(frozen=True)
class Bodies:
    """Processor generations and the bodies and firmwares of each."""
    generations: frozenset = frozenset()
    firmwares: dict = field(default_factory=dict)   # firmware id -> generation
    bodies: dict = field(default_factory=dict)      # body id -> generation

    @classmethod
    def from_catalog(cls, catalog):
        bodies = {}
        for path in sorted(Path(catalog).glob("bodies/*/body.json")):
            record = strict_json.load(path)
            if record.get("soc_id"):
                bodies[record.get("id", path.parent.name)] = record["soc_id"]
        firmwares = {}
        for path in sorted(Path(catalog).glob("firmware/*/*/firmware.json")):
            record = strict_json.load(path)
            if record.get("body_id") in bodies and record.get("id"):
                firmwares[record["id"]] = bodies[record["body_id"]]
        return cls(frozenset(bodies.values()), firmwares, bodies)

    @classmethod
    def known(cls, catalog):
        """Every generation bring-up names (EXR and EXR Pro included, before any
        of their bodies has a catalog record), with the catalog's and the
        firmware registry's bodies and firmwares."""
        from tools import firmware_registry as registry
        from tools.bringup import catalog_files
        from tools.bringup.generations import PROCESSORS
        published = cls.from_catalog(catalog)
        ids = {label: key for key, label in PROCESSORS.items()}
        firmwares, bodies = dict(published.firmwares), dict(published.bodies)
        for firmware_id in registry.entries():
            entry = registry.load(firmware_id)
            generation = ids.get((entry.get("generation") or {}).get("processor"))
            if generation:
                firmwares.setdefault(firmware_id, generation)
                bodies.setdefault(catalog_files.body_id(entry), generation)
        return cls(published.generations | frozenset(PROCESSORS), firmwares, bodies)

    def scope(self, leaf):
        """What a folder name stands for: ("generation", id), ("host", name),
        ("body", its generation) or None."""
        if leaf in self.generations:
            return "generation", leaf
        if leaf in HOST_SCOPES:
            return "host", leaf
        generation = self.firmwares.get(leaf) or self.bodies.get(leaf)
        return ("body", generation) if generation else None

    def named_for_one(self, name):
        """Whether a library's own name carries a generation, body, firmware or
        processor architecture: `glyphs-x70`, `xpp-still`, `aarch64-boot`."""
        tokens = set(name.split("-"))
        if tokens & (self.generations | set(self.bodies) | ARCHITECTURE_NAMES):
            return True
        return any(f"-{firmware}-" in f"-{name}-" for firmware in self.firmwares)


@dataclass(frozen=True)
class Component:
    name: str          # a mod's directory name, or "lib/NAME"
    directory: Path
    meta: dict
    is_library: bool
    public_headers: mod_package_layout.PublicHeaders

    @property
    def layer(self):
        return self.meta.get("layer")

    @property
    def leaf(self):
        return self.name.rsplit("/", 1)[-1]

    @property
    def parent(self):
        """The enclosing library's name, or None at the top level."""
        head = self.name.rsplit("/", 1)[0]
        return head if self.is_library and "/" in head else None

    @property
    def manifest(self):
        return self.directory / ("lib.json" if self.is_library else "mod.json")

    @cached_property
    def layout(self):
        return not mod_package_layout.selection_keys(self.meta)

    @cached_property
    def base_sources(self):
        if "sources" in self.meta:
            return tuple(self.meta["sources"])
        return tuple(path.relative_to(self.directory).as_posix()
                     for path in mod_package_layout.portable_sources(self.directory))

    @cached_property
    def sections(self):
        """Every per-family or per-firmware block of the manifest: {where: block}."""
        found = {}
        for key in FAMILY_SECTIONS:
            if isinstance(self.meta.get(key), dict):
                found[key] = self.meta[key]
        for key in FAMILY_TARGET_SECTIONS:
            for target, block in (self.meta.get(key) or {}).items():
                if isinstance(block, dict):
                    found[f"{key}.{target}"] = block
        return found

    @cached_property
    def family_sources(self):
        """{where: source names} compiled for one family or firmware only."""
        found = {}
        for where, block in self.sections.items():
            if block.get("sources"):
                found[where] = tuple(block["sources"])
            for target, names in (block.get("target_sources") or {}).items():
                found[f"{where}.target_sources.{target}"] = tuple(names)
        for target, names in (self.meta.get("target_sources") or {}).items():
            found[f"target_sources.{target}"] = tuple(names)
        for generation, names in (self.meta.get("soc_sources") or {}).items():
            found[f"soc_sources.{generation}"] = tuple(names)
        return found

    @cached_property
    def private_includes(self):
        return mod_package_layout.private_include_dirs(self.directory, self.meta)

    @cached_property
    def _layout_libs(self):
        return {}

    def layout_libs(self, architecture):
        """The libraries its sources include for one compiler architecture, read
        once: every firmware of that architecture compiles the same sources."""
        if architecture not in self._layout_libs:
            sources = (*mod_package_layout.selected_sources(self.directory, architecture, self.meta),
                       *mod_package_layout.extension_sources(self.directory))
            self._layout_libs[architecture] = tuple(self.public_headers.dependencies(
                self.directory, sources, architecture,
                stock=bool(self.meta.get(mod_stock_package.REFERENCE)), private_includes=self.private_includes))
        return self._layout_libs[architecture]

    @cached_property
    def base_libs(self):
        if self.layout:
            return tuple(dict.fromkeys(library for architecture in ARCHITECTURES
                                       for library in self.layout_libs(architecture)))
        if "libs" in self.meta:
            return tuple(self.meta["libs"])
        return tuple(self.layout_libs("arm32"))

    @cached_property
    def section_libs(self):
        """{where: library names} linked for one family only."""
        return {where: tuple(block["libs"]) for where, block in self.sections.items() if block.get("libs")}

    @cached_property
    def selected_libs(self):
        """{where: library names} a firmware or processor selects."""
        found = {}
        for prefix, block in (("", self.meta), *((where + ".", block) for where, block in self.sections.items())):
            for key in SELECTION_KEYS:
                for target, names in (block.get(key) or {}).items():
                    found[f"{prefix}{key}.{target}"] = tuple(names)
        return found

    @cached_property
    def all_libs(self):
        names = dict.fromkeys(self.base_libs)
        for group in (self.section_libs, self.selected_libs):
            for libs in group.values():
                names.update(dict.fromkeys(libs))
        return tuple(names)

    @cached_property
    def rewritten_sources(self):
        """Family sources the default build does not compile: code written again."""
        base = set(self.base_sources)
        return tuple(dict.fromkeys(name for names in self.family_sources.values()
                                   for name in names if name not in base))

    @cached_property
    def rewritten_lines(self):
        return sum(_line_count(self.directory / name) for name in self.rewritten_sources)

    @cached_property
    def one_firmware_lines(self):
        """Lines of its own sources compiled for a single firmware."""
        names = dict.fromkeys(name for where, sources in self.family_sources.items()
                              if "target_sources" in where or "_targets." in where for name in sources)
        return sum(_line_count(self.directory / name) for name in names if name not in self.base_sources)


def _line_count(path):
    try:
        return path.read_bytes().count(b"\n")
    except OSError:
        return 0


class Tree:
    """Every mod and library under one mods directory."""

    def __init__(self, mods=mod.MODS, decomp=mod.DECOMP, bodies=None):
        self.mods = Path(mods)
        self.libs = self.mods / "lib"
        self.public_headers = mod_package_layout.PublicHeaders(self.libs)
        self.decomp = Path(decomp)
        self.bodies = Bodies.known(mod.CATALOG) if bodies is None else bodies
        self.components = {}
        for path in sorted(self.mods.glob("*/mod.json")):
            self._add(path.parent.name, path, False)
        # Build output under a library holds very large trees; never walk into it.
        for directory, subdirs, names in os.walk(self.libs):
            subdirs[:] = sorted(name for name in subdirs if name not in mod.SHARED_SKIP)
            if "lib.json" in names:
                path = Path(directory) / "lib.json"
                self._add("lib/" + path.parent.relative_to(self.libs).as_posix(), path, True)
        self._directories = {component.directory: name for name, component in self.components.items()}

    def _add(self, name, path, is_library):
        self.components[name] = Component(name, path.parent.resolve(), strict_json.load(path), is_library,
                                          self.public_headers)

    @cached_property
    def shipped(self):
        """The mods of the shared selection, in its order."""
        path = self.mods / "fujimod.json"
        names = strict_json.load(path)["mods"] if path.is_file() else []
        return tuple(name for name in names if name in self.components)

    @cached_property
    def layers(self):
        return {name: component.layer for name, component in self.components.items()}

    @cached_property
    def package_manifests(self):
        return {mod_package_layout.component_name(path, self.mods): (path, strict_json.load(path))
                for path in mod_package_layout.manifests(self.mods)}

    @cached_property
    def stock_targets(self):
        return mod_stock_package.targets(self.mods)

    @cached_property
    def other_mod_manifests(self):
        paths = sorted((self.mods / "profiles").glob("*.json"))
        if (selection := self.mods / "fujimod.json").is_file():
            paths.append(selection)
        return self.stock_targets | {path: strict_json.load(path) for path in paths}

    @cached_property
    def before(self):
        """{"mods": names, "libraries": names} without a layer from before new work needed one."""
        path = self.mods / BEFORE
        names = {line.strip() for line in path.read_text().splitlines()} if path.is_file() else set()
        names.discard("")
        return {"mods": frozenset(name for name in names if not name.startswith("lib/")),
                "libraries": frozenset(name for name in names if name.startswith("lib/"))}

    def old_library(self, name):
        """Whether a feature may still use this library without a layer: it is
        from before the rules and the plan does not retire it."""
        row = self.plan["libraries"].get(name.removeprefix("lib/"), {})
        return name in self.before["libraries"] and not row.get("to", "").startswith("retire")

    @cached_property
    def misplaced(self):
        path = self.mods / MISPLACED
        return tuple(strict_json.load(path)["libraries"]) if path.is_file() else ()

    @cached_property
    def plan(self):
        path = self.mods / PLAN
        document = strict_json.load(path) if path.is_file() else {}
        return {key: document.get(key, {}) for key in ("interfaces", "groups", "libraries", "mods")}

    @cached_property
    def progress(self):
        """The recorded totals, oldest first: one entry per `snapshot`."""
        path = self.mods / PROGRESS
        return [json.loads(line) for line in path.read_text().splitlines() if line.strip()] if path.is_file() else []

    @cached_property
    def targets(self):
        """Firmwares with a mod target: the builds a shipped mod can be part of."""
        return tuple(sorted(path.stem for path in (self.mods / "targets").glob("*.json")
                            if path.stem in self.bodies.firmwares))

    @cached_property
    def target_generations(self):
        """Generations some body has a mod target for: where a feature is expected to run."""
        return frozenset(self.bodies.firmwares[firmware] for firmware in self.targets)

    @cached_property
    def target_wiring(self):
        profiles = {}
        result = {}
        for path, target in self.stock_targets.items():
            wiring = mod_library_dependencies.wiring_path(self.mods, target)
            if wiring is not None:
                if wiring not in profiles:
                    profiles[wiring] = mod_library_dependencies.read_wiring(wiring)
                result[path.stem] = profiles[wiring]
        return result

    def libs_for(self, component, firmware):
        """The libraries a component links for one firmware."""
        generation = self.bodies.firmwares[firmware]
        wiring = self.target_wiring.get(firmware)
        wired = mod_library_dependencies.wired_libraries(
            component.meta, wiring or mod_library_dependencies.read_wiring(None),
            component.name.removeprefix("lib/"), generation=generation,
            target_name=firmware) if component.is_library else None
        if wired is None and component.layout:
            return component.layout_libs("aarch64" if generation == "xp5" else "arm32")
        return mod_library_dependencies.dependencies(
            component.meta, generation=generation, target_name=firmware,
            library=component.is_library and wired is None,
            base_libs=component.base_libs if wired is None else wired,
            family_sections=wired is None)

    @cached_property
    def linked(self):
        """{library: firmwares whose build of the shipped mods links it}."""
        def builds(component, firmware):
            targets = component.meta.get("targets")
            return (not isinstance(targets, list) or firmware in targets) \
                and firmware not in (component.meta.get("unported") or {})

        found = {}
        for firmware in self.targets:
            pending = [self.components[name] for name in self.shipped if builds(self.components[name], firmware)]
            seen = set()
            while pending:
                try:
                    dependencies = self.libs_for(pending.pop(), firmware)
                except mod_library_dependencies.MissingSelection:
                    continue
                for library in dependencies:
                    key = "lib/" + library
                    component = self.components.get(key)
                    if component is not None and key not in seen and builds(component, firmware):
                        seen.add(key)
                        found.setdefault(key, set()).add(firmware)
                        pending.append(component)
        return found

    def owner(self, path):
        """The component whose directory holds a path, nested libraries first."""
        for directory in (path, *path.parents):
            if directory in self._directories:
                return self._directories[directory]
        return None

    def directories(self, component):
        """A component's own directories below its root that hold files, nested
        libraries and build output excluded."""
        found = []
        for directory, subdirs, _ in os.walk(component.directory):
            directory = Path(directory)
            subdirs[:] = sorted(name for name in subdirs if name not in mod.SHARED_SKIP
                                and (directory / name) not in self._directories)
            found += [directory / name for name in subdirs]
        return [directory for directory in found if any(self._files(directory))]

    def _files(self, directory):
        """Every file below a directory outside build output and nested libraries."""
        for parent, subdirs, names in os.walk(directory):
            parent = Path(parent)
            subdirs[:] = sorted(name for name in subdirs if name not in mod.SHARED_SKIP
                                and (parent / name) not in self._directories)
            for name in sorted(names):
                yield parent / name

    def family_folders(self, component):
        """Its directories named for one generation, body or architecture."""
        found = []
        for directory in self.directories(component):
            if component.layout and directory.parent == component.directory / "arch" and directory.name in ARCHITECTURES:
                continue
            scope = self.bodies.scope(directory.name)
            if (scope and scope[0] != "host") or directory.name in ARCHITECTURE_NAMES:
                found.append(directory)
        return found

    def files(self, component):
        """A component's own code and headers: nested libraries, build output,
        previews and tests excluded."""
        found = []
        for directory in (component.directory, *self.directories(component)):
            found += [path for path in sorted(directory.iterdir())
                      if path.suffix in (".c", ".S", ".h", ".inc") and path.is_file()]
        return found

    @cached_property
    def lines(self):
        """{component: lines of its own sources}."""
        return {name: sum(_line_count(path) for path in self.files(component))
                for name, component in self.components.items()}

    @cached_property
    def headers(self):
        """{include path: libraries that export it} from every library's include directories."""
        index = {}
        for name, component in self.components.items():
            if not component.is_library:
                continue
            for root in self.include_roots(component):
                for path in self._files(root):
                    relative = path.relative_to(root)
                    if path.suffix == ".h" and relative.parts[0] != "target":
                        owner = self.owner(path.resolve().parent) or name
                        index.setdefault(relative.as_posix(), set()).add(owner)
        return index

    @staticmethod
    def include_roots(component):
        blocks = (component.meta, *component.sections.values())
        names = {"include"}
        for block in blocks:
            if isinstance(block.get("include"), str):
                names.add(block["include"])
            names.update(block.get("include_dirs") or ())
        return [root for root in (component.directory / name for name in sorted(names)) if root.is_dir()]

    @cached_property
    def definers(self):
        """{name: components whose source defines it}: every function and
        file-scope data definition in the mods tree, so a weak name can be
        resolved to the library that answers it."""
        index = {}
        for name, component in self.components.items():
            for path in self.files(component):
                if path.suffix == ".S":
                    continue
                for defined in _once_per_file(_FILE_DEFINITIONS, (), path, _defined_names):
                    index.setdefault(defined, set()).add(name)
        return {name: frozenset(owners) for name, owners in index.items()}

    def closure(self, component, *, every=False):
        """Libraries a component reaches through "libs"; with every, also through
        family sections and firmware selections."""
        seen, pending = {}, [component]
        while pending:
            current = pending.pop()
            for name in (current.all_libs if every else current.base_libs):
                key = "lib/" + name
                if key not in seen:
                    seen[key] = None
                    if key in self.components:
                        pending.append(self.components[key])
        return tuple(seen)

    def nested_libs(self, component):
        """{folder: libraries} for each mod manifest inside the component that
        names its own "libs", which its files are built with."""
        found = {}
        for path in component.directory.glob("*/mod.json") if not component.is_library else ():
            meta = strict_json.load(path)
            names = [*meta.get("libs", ()), *meta.get("extension", {}).get("libs", ())]
            pending = [self.components["lib/" + name] for name in names if "lib/" + name in self.components]
            found[path.parent] = {"lib/" + name for name in names}.union(
                *(self.closure(library) for library in pending))
        return found

    @cached_property
    def selectors(self):
        """{library: {where it is selected for one firmware or processor}}."""
        found = {}
        for name, component in self.components.items():
            for where, libs in component.selected_libs.items():
                for library in libs:
                    found.setdefault("lib/" + library, {}).setdefault(name, set()).add(where)
        return found

    @cached_property
    def listed(self):
        """Libraries some component links on every body or for a whole family."""
        return {"lib/" + library for component in self.components.values()
                for libs in (component.base_libs, *component.section_libs.values()) for library in libs}

    @cached_property
    def interfaces(self):
        """{library: the declared interfaces that select it}."""
        found = {}
        for name, component in self.components.items():
            if component.layer != "interface":
                continue
            for group in (component.selected_libs, component.section_libs):
                for libs in group.values():
                    for library in libs:
                        found.setdefault("lib/" + library, set()).add(name)
        return found

    def implementations(self, interface):
        """{generation or host scope: implementation} in a declared interface's folder."""
        found = {}
        for name, component in self.components.items():
            if component.parent == interface.name and component.layer == "implementation":
                scope = self.bodies.scope(component.leaf)
                if scope and scope[0] in ("generation", "host"):
                    found[component.leaf] = name
        return found

    @cached_property
    def scans(self):
        return {}

    def scan(self, component):
        """Lexical facts about a component's own files, cached per component."""
        if component.name not in self.scans:
            self.scans[component.name] = [self._scan_file(component, path) for path in self.files(component)]
        return self.scans[component.name]

    def _scan_file(self, component, path):
        return _once_per_file(_FILE_SCANS, (self.mods, component.name), path,
                              lambda path: _scan_file(self, component, path))


_FILE_SCANS = {}
_FILE_DEFINITIONS = {}


def _once_per_file(cache, scope, path, read):
    """What `read` finds in a file. A caller that lists work after each step
    builds a new tree every time; an unchanged file is read once per process."""
    status = path.stat()
    key = (*scope, path, status.st_mtime_ns, status.st_size)
    if key not in cache:
        cache[key] = read(path)
    return cache[key]


def _defined_names(path):
    code = mod.strip_comments(path.read_text(errors="replace"))
    return (*cdefs.defined_names(code), *DATA_DEFINITION.findall(code))


@dataclass(frozen=True)
class FileScan:
    path: Path
    public: bool        # a header other components include
    hooks: tuple[mod_hook_policy.Declaration, ...]
    stock_names: tuple
    placements: tuple
    processor_state: tuple
    conditions: tuple
    addresses: tuple
    longs: tuple
    bitfields: tuple
    weak_externs: tuple
    storage: tuple      # file-scope writable arrays
    includes: tuple     # (line, header, kind, owners): kind is own, library, stock, hook-header or unknown


def _matches(pattern, code):
    return tuple((code.count("\n", 0, match.start()) + 1, " ".join(match.group(0).split()))
                 for match in pattern.finditer(code))


def _scan_file(tree, component, path):
    text = path.read_text(errors="replace")
    assembly_file = path.suffix in (".S", ".inc")
    code = mod.strip_comments(text, assembly=assembly_file)
    assembly = ((1, "assembly source"),) if assembly_file else _matches(INLINE_ASSEMBLY, code)
    includes = []
    for match in INCLUDE.finditer(code):
        line = code.count("\n", 0, match.start()) + 1
        includes.append((line, match.group(2), *_classify_include(tree, component, path, match.group(2))))
    public = path.suffix == ".h" and any(path.is_relative_to(root) for root in tree.include_roots(component))
    return FileScan(
        path=path,
        public=public,
        hooks=tuple(mod_hook_policy.declarations(text, assembly=assembly_file)),
        stock_names=_matches(mod.STOCK_NAME, code),
        placements=_matches(PLACEMENT, code),
        processor_state=_matches(PROCESSOR_STATE, code) if assembly else (),
        conditions=_matches(PROCESSOR_CONDITION, code),
        addresses=() if assembly_file else _matches(ADDRESS_INTEGER, code),
        longs=tuple(row for row in _matches(LONG, code) if row[1] == "long") if public else (),
        bitfields=_matches(BITFIELD, code) if public else (),
        weak_externs=() if assembly_file else _matches(WEAK_EXTERN, code),
        storage=() if assembly_file else _matches(STORAGE, code),
        includes=tuple(includes),
    )


def _classify_include(tree, component, path, header):
    """(kind, owners) of one #include: who provides the header."""
    relative = path.parent / header
    if relative.is_file():
        owner = tree.owner(relative.resolve().parent)
        if owner == component.name:
            return "own", ()
        if owner:
            return "library", (owner,)
    if (component.directory / header).is_file() or any(
            (root / header).is_file()
            for root in (*component.private_includes, *tree.include_roots(component))):
        return "own", ()
    # api.h declares every stock function; the build generates it.
    if header == "api.h" or any((tree.decomp / root / header).is_file() for root in STOCK_HEADER_ROOTS):
        return "stock", ()
    public_headers = tree.public_headers.by_include if component.layout else tree.headers
    if header in public_headers:
        owners = {"lib/" + owner for owner in public_headers[header]} if component.layout else public_headers[header]
        return ("own", ()) if component.name in owners else ("library", tuple(sorted(owners)))
    if (tree.mods / "include" / header).is_file():
        return "hook-header", ()
    return "unknown", ()


def _relative(tree, path):
    try:
        return path.relative_to(tree.decomp.parent).as_posix()
    except ValueError:
        return str(path)


def evaluate(tree, component, layer, layers=None):
    """Every way a component falls short of a layer. `layers` overrides the
    declared layer of other components (the to-do list's assumptions)."""
    layers = tree.layers if layers is None else layers
    findings = []

    def add(category, message, path="", line=0):
        findings.append(Finding(component.name, category, message, path, line))

    manifest = _relative(tree, component.manifest)
    if layer == "implementation":
        _implementation(tree, component, layers, add, manifest)
    else:
        _camera_neutral(tree, component, layer, layers, add, manifest)
    _weak_calls(tree, component, add, manifest)
    for path, line, message in undeclared_uses(tree, component, headers=layer == "implementation"):
        add("undeclared", message, path, line)
    return findings


def _weak_calls(tree, component, add, manifest):
    """Every name recorded in "weak_calls" is a weak declaration of this
    component, with a reason: the record excuses a real use, never invents one."""
    recorded = component.meta.get("weak_calls")
    if recorded is None:
        return
    if not isinstance(recorded, dict) or any(not isinstance(name, str) or not name
                                             or not isinstance(reason, str) or not reason.strip()
                                             for name, reason in recorded.items()):
        add("manifest", '"weak_calls" maps each optional name to the reason the call cannot be a "libs" entry',
            manifest)
        return
    declared = {_weak_name(text) for scan in tree.scan(component) for _, text in scan.weak_externs}
    for name in sorted(set(recorded) - declared):
        add("manifest", f'"weak_calls" records {name}, which no weak declaration in this component names',
            manifest)


def undeclared_uses(tree, component, headers=True):
    """What a component uses without its manifest saying so: another library's
    header (the build lets any reachable header through), or a name declared
    optional and defined elsewhere, which the link resolves to whoever has it."""
    headers = headers and not component.layout
    declared = set(tree.closure(component, every=True)) | {component.name}
    ancestors = set()
    parent = component.parent
    while parent in tree.components:
        ancestors.add(parent)
        parent = tree.components[parent].parent
    found = []
    for scan in tree.scan(component):
        path = _relative(tree, scan.path)
        for line, header, kind, owners in scan.includes if headers else ():
            if kind == "library" and not declared.intersection(owners):
                # Providers consume their enclosing contract by its real relative
                # path, without linking back to the interface that selects them.
                included = (scan.path.parent / header).resolve()
                contract = any(owner in ancestors and included.is_file() and any(
                    included.is_relative_to(root.resolve())
                    for root in tree.include_roots(tree.components[owner])) for owner in owners)
                if not contract:
                    found.append((path, line, f'"{header}" comes from {", ".join(owners)}, which "libs" does not name'))
        for line, text in scan.weak_externs:
            message = _weak_use(tree, component, declared, text)
            if message:
                found.append((path, line, message))
    return found


def _weak_name(text):
    """The name a weak declaration declares, or None when it has no declarator."""
    head = WEAK_ATTRIBUTE.split(text, 1)[0]
    names = WEAK_NAME.findall(head)
    return names[-1] if names else None


def weak_calls(component):
    """{name: reason} a component's manifest records for a weak call it makes:
    the name cannot be a "libs" entry because the library that answers it
    depends on this one, or nothing in the mods tree defines it."""
    recorded = component.meta.get("weak_calls")
    return recorded if isinstance(recorded, dict) else {}


def _planned_service(tree, name):
    """The service a component's plan row sends it to, or "" when none names one."""
    row = tree.plan["libraries"].get(name[4:], {}) if name.startswith("lib/") else tree.plan["mods"].get(name, {})
    match = re.search(r"\b(?:interface|impl|fact) ([\w-]+)", row.get("to", ""))
    return match.group(1) if match else ""


def _weak_call_owner(tree, component, reason):
    """The service that owns one recorded weak call: the first component its
    reason names, through that component's plan row, else this one's."""
    for match in re.finditer(r"(?<![\w/-])((?:lib/)?[A-Za-z0-9][\w/-]*)(?![\w/-])", reason):
        token = match.group(1).rstrip("/-")
        key = token if token in tree.components else "lib/" + token
        if key not in tree.components:
            continue
        return _planned_service(tree, key) or key.removeprefix("lib/")
    return _planned_service(tree, component.name) or component.name.removeprefix("lib/")


def _weak_use(tree, component, declared, text):
    """Why one weak declaration still hides a dependency, or None when it does
    not: the name is its own, the library that answers it is already reached,
    or its manifest recorded the call with a reason (a library that calls back
    to this one cannot be named without a cycle)."""
    name = _weak_name(text)
    heading = f"{text[:70]}: an optional outside name hides a dependency"
    if name is None:
        return heading + "; declare the library or ask through an interface"
    owners = tree.definers.get(name)
    if name in weak_calls(component):
        return None
    if not owners:
        # Nothing in the mods tree defines it: a body's optional provider, or a name nothing answers.
        return heading + f" (nothing defines {name})"
    if owners & (declared | {component.name}):
        return None
    described = ", ".join(sorted(owners))
    cyclic = [owner for owner in sorted(owners) if component.name in tree.closure(tree.components[owner], every=True)]
    if cyclic:
        return (f"{heading}: {name} is defined by {described}, which depends on {component.name}; a call back "
                f"to it cannot be named in \"libs\" without a cycle. Record it in \"weak_calls\" with its reason, "
                "or ask through an interface both can use")
    return heading + f": {name} is defined by {described}, which \"libs\" does not name"


def _implementation(tree, component, layers, add, manifest):
    """A provider belongs to one interface and depends only on its own
    mechanisms and on other interfaces that do not lead back to it. Its
    enclosing contract is a relative include, never a reverse link to the
    interface that selects the provider."""
    scope = tree.bodies.scope(component.leaf)
    parent = tree.components.get(component.parent) if component.parent else None
    parent_layer = layers.get(parent.name) if parent else None
    if scope and scope[0] == "body":
        add("layout", f"{component.leaf} is one body; a body's difference is a located fact, or a variant named for "
                      "the capability that differs (touch, no-touch)", manifest)
    elif parent_layer == "interface" and scope:
        if scope[0] == "generation" and not parent.layout:
            short = component.name.removeprefix("lib/")
            selected = [library for where, libraries in parent.selected_libs.items()
                        if where.startswith("soc_libs.") and where.count(".") == 1
                        for library in libraries]
            if short not in selected:
                add("selection", f'{parent.name} does not select it through "soc_libs" '
                                 f'({{"{component.leaf}": ["{short}"]}})', manifest)
    elif parent_layer != "implementation" or scope:
        add("layout", "an implementation lives in its interface's folder, in a folder named for a processor generation "
                      f"({', '.join(sorted(tree.bodies.generations))}), host or web; a variant lives inside its "
                      "generation's folder", manifest)

    def interface_owner(item):
        while item is not None and layers.get(item.name) != "interface":
            item = tree.components.get(item.parent) if item.parent else None
        return item

    owner = interface_owner(component)
    entry = tree.plan["interfaces"].get(owner.name.removeprefix("lib/")) if owner else None
    if entry is not None and not entry.get("platform_providers"):
        add("layout", f"{owner.name} is written once and has no provider implementations; what it needs from firmware "
                      "is an operation of another interface", manifest)
    ancestors = set()
    ancestor = component.parent
    while ancestor in tree.components:
        ancestors.add(ancestor)
        ancestor = tree.components[ancestor].parent
    for library in component.all_libs:
        name = "lib/" + library
        dependency = tree.components.get(name)
        layer = layers.get(name)
        if name in ancestors:
            add("dependency", f"{name} encloses this implementation; include its public contract by relative path "
                              "instead of linking back to it", manifest)
        elif dependency is None:
            add("dependency", f"{name} does not exist", manifest)
        elif component.name in tree.closure(dependency, every=True) or (
                owner is not None and owner.name in tree.closure(dependency, every=True)):
            add("dependency", f"{name} links back to this implementation or its enclosing interface; "
                              "dependencies must remain acyclic", manifest)
        elif layer in ("pure", "interface"):
            continue
        elif layer == "implementation" and owner is not None and interface_owner(dependency) == owner:
            continue
        else:
            add("dependency", f"{name} is {_described(layer)}; an implementation uses pure libraries, other "
                              "interfaces, or private implementations of its own interface", manifest)


def _camera_neutral(tree, component, layer, layers, add, manifest):
    allowed = MAY_USE[layer]
    for key in FIRMWARE_KEYS:
        if component.meta.get(key):
            add("manifest", f'"{key}" names one firmware or family', manifest)
    for key in CATALOG_VALUE_KEYS:
        if component.meta.get(key) and layer != "interface":
            add("manifest", f'"{key}" reads a located value; '
                            + ("a feature asks an interface for it" if layer == "feature"
                               else "a pure library takes its inputs as arguments"), manifest)
    if component.meta.get("aliases"):
        add("manifest", '"aliases" binds stock symbols', manifest)
    if layer == "feature":
        for where in component.sections:
            add("manifest", f'"{where}" builds this differently for one family', manifest)
        for directory in tree.family_folders(component):
            add("layout", f"{directory.name}/ is named for one generation or body; a feature is written once",
                _relative(tree, directory))
    for where in component.family_sources:
        # A pure library may hold one processor's fast path; nothing else compiles per family.
        if "target_sources" in where or layer == "interface":
            add("manifest", f'"{where}" compiles sources for one firmware or family', manifest)

    architectures = ARCHITECTURES if component.layout else component.meta.get("architectures")
    missing = [name for name in ARCHITECTURES if name not in (architectures or ("arm32",))]
    if missing:
        add("processor", f'builds for {", ".join(architectures or ("arm32",))} only; {NOUNS[layer]} lists '
                         f'"architectures": {json.dumps(list(ARCHITECTURES))} once it compiles for both', manifest)
    def lib_layer(library):
        return layers.get("lib/" + library)

    checked = dict.fromkeys(component.base_libs)
    if layer == "pure":
        for libs in component.section_libs.values():
            checked.update(dict.fromkeys(libs))
    for library in checked:
        if "lib/" + library not in tree.components:
            add("dependency", f"lib/{library} does not exist", manifest)
        elif lib_layer(library) not in allowed:
            if layer == "feature" and lib_layer(library) is None and "lib/" + library in tree.before["libraries"] \
                    and not tree.old_library("lib/" + library):
                add("dependency", f"lib/{library} serves stock's own menus and retires with them; a feature declares "
                                  "its options and rows (FM_ACTION, FM_MENU) and Focal UI draws them", manifest)
            else:
                add("dependency", f"lib/{library} is {_described(lib_layer(library))}; "
                                  f"{NOUNS[layer]} uses {_listed(allowed)}", manifest)
    if layer == "interface":
        _interface_selection(tree, component, layers, add, manifest)
        _interface_catalog(tree, component, add, manifest)
    else:
        for where in component.selected_libs:
            add("manifest", f'"{where}" selects code for one firmware; an interface does that', manifest)

    linked = {key for key in tree.closure(component) if layers.get(key) in allowed}
    nested = {directory: {key for key in keys if layers.get(key) in allowed}
              for directory, keys in tree.nested_libs(component).items()}
    for scan in tree.scan(component):
        path = _relative(tree, scan.path)
        reachable = linked.union(*(keys for directory, keys in nested.items() if directory in scan.path.parents))
        for hook in scan.hooks:
            if layer != "feature" or hook.custom_thunk:
                add("hook", f"{hook.spelling} patches firmware", path, hook.line)
        for line, text in scan.stock_names:
            add("stock-name", f"{text} is a stock address name", path, line)
        for line, text in scan.placements:
            add("placement", f"{text} places memory for one processor", path, line)
        if layer == "pure":
            for line, text in scan.storage:
                add("storage", f"{text.rstrip('=;').strip()}: a pure library owns no storage; take the buffer as an "
                               "argument and say how big it must be", path, line)
        for line, text in scan.processor_state:
            add("assembly", f"{text.split()[0]} reads or changes processor state", path, line)
        # A pure library may pick a fast path per processor; a feature or interface never does.
        if layer != "pure":
            for line, text in scan.conditions:
                add("processor", f"{text} branches on the processor", path, line)
        for line, text in scan.addresses:
            add("width", f"{text}: an address is a pointer, never a 32-bit number", path, line)
        if layer == "interface":
            for line, text in scan.longs:
                add("width", "long changes width between processors; use a fixed-width type", path, line)
            for line, text in scan.bitfields:
                add("width", f"{text} is a bitfield; an interface uses whole fixed-width fields", path, line)
        for line, header, kind, owners in scan.includes:
            if kind == "stock":
                add("stock-include", f'"{header}" is a stock firmware header', path, line)
            elif kind == "hook-header" and not (layer == "feature" and header in ("fm_hook.h", "x70mod.h")):
                add("stock-include", f'"{header}" belongs to no layer (decomp/mods/include)', path, line)
            elif kind == "library" and not reachable.intersection(owners):
                described = ", ".join(f"{owner} ({_described(layers.get(owner))})" for owner in owners)
                add("include", f'"{header}" comes from {described}', path, line)


def _interface_selection(tree, component, layers, add, manifest):
    """Only top-level SoC selections choose providers; portable dependencies
    use ordinary libs. Several generations may select the same provider."""
    prefix = component.name.removeprefix("lib/") + "/"
    entry = tree.plan["interfaces"].get(component.name.removeprefix("lib/"), {})
    for where, libs in (*component.selected_libs.items(), *component.section_libs.items()):
        key = where.rsplit(".", 1)[-1]
        if not entry.get("platform_providers"):
            add("selection", f'"{where}" selects platform code; this interface is written once and uses '
                             'portable dependencies through "libs"', manifest)
        if "target_libs" in where:
            add("selection", f'"{where}" selects for one firmware; select by processor ("soc_libs") and let the '
                             "generation's implementation hold a body's difference", manifest)
            continue
        if not where.startswith("soc_libs.") or where.count(".") != 1:
            add("selection", f'"{where}" selects code in a family section; select providers through top-level '
                             '"soc_libs" and portable dependencies through "libs"', manifest)
        elif key not in tree.bodies.generations:
            add("selection", f'"{where}" names no processor generation', manifest)
        for library in libs:
            layer = layers.get("lib/" + library)
            if layer in MAY_USE["interface"]:
                add("selection", f"lib/{library} is {_described(layer)}; portable dependencies belong in "
                                 '"libs", while "soc_libs" selects implementations', manifest)
            elif layer != "implementation":
                add("selection", f"lib/{library} is selected and is {_described(layer)}; "
                                 "an interface selects implementations", manifest)
            elif not library.startswith(prefix):
                add("selection", f"lib/{library} is selected from outside this interface's folder", manifest)


def _interface_catalog(tree, component, add, manifest):
    """An interface is in the plan's catalog, which says what its one capability is."""
    catalog = tree.plan["interfaces"]
    if catalog and component.name.removeprefix("lib/") not in catalog:
        add("manifest", "is not in the catalog of interfaces (restructure.json); a new interface is a "
                        "supervisor's decision", manifest)


def _described(layer):
    return NOUNS.get(layer, f"a {layer}") if layer else "without a layer"


def _listed(layers):
    return ", ".join(layer for layer in LAYERS if layer in layers)


def _body_wiring(tree, component, add):
    blocks = (("", component.meta), *component.sections.items())
    for section, block in blocks:
        for key in sorted(block):
            scope = tree.bodies.scope(key)
            if key in BODY_WIRING_KEYS or (scope and scope[0] == "body"):
                where = f"{section}.{key}" if section else key
                add(f'"{where}" belongs in a body wiring package', component.manifest)


def _package_shape(tree, component, add):
    if not component.is_library:
        return
    public = component.directory / "include"
    for root in tree.include_roots(component):
        if not root.resolve().is_relative_to(public):
            add(f'exports "{_relative(tree, root)}" outside its include/ folder', component.manifest)
    sources = dict.fromkeys((*component.base_sources,
                             *(source for paths in component.family_sources.values() for source in paths)))
    for source in sources:
        path = (component.directory / source).resolve()
        if path.is_relative_to(public) or tree.owner(path.parent) != component.name:
            add(f'"{source}" must be a private source in its own package', component.manifest)
    for scan in tree.scan(component):
        for line, header, _, _ in scan.includes:
            relative = scan.path.parent / header
            if not relative.is_file():
                if ".." not in Path(header).parts:
                    continue
                dependencies = tree.closure(component, every=True)
                relative = next((root / header for name in dependencies if name in tree.components
                                 for root in tree.include_roots(tree.components[name])
                                 if (root / header).is_file()), None)
                if relative is None:
                    continue
            owner = tree.owner(relative.resolve().parent)
            if owner and owner.startswith("lib/") and owner != component.name:
                # A platform part, or a variant inside one, consumes its
                # enclosing public contract without a reverse manifest
                # dependency (LAYERS.md).
                parent = tree.components.get(owner)
                if (component.layer == "implementation" and component.name.startswith(owner + "/")
                        and parent is not None and parent.layer in ("interface", "implementation")
                        and relative.resolve().is_relative_to((parent.directory / "include").resolve())):
                    continue
                add(f'"{header}" reaches {owner} by a relative path', scan.path, line)


def _package_tests(tree, component, add):
    if not component.is_library or not (
            component.layer == "pure" or (component.layer == "interface" and component.base_sources)):
        return
    directory = component.directory / "tests"
    manifest = directory / C_TEST_MANIFEST
    paths = component.meta.get("tests")
    if "tests" in component.meta:
        if isinstance(paths, list) and paths and all(
                isinstance(name, str) and not Path(name).is_absolute()
                and (path := (component.directory / name).resolve()).is_relative_to(directory)
                and path.match("test_*.py") and path.is_file() for name in paths):
            return
        add('"tests" must list existing pytest files under tests/', component.manifest)
        return
    if manifest.is_file():
        try:
            data = strict_json.load(manifest)
        except (OSError, ValueError):
            add("cannot read C test manifest", manifest)
            return
        checks = {name: spec for name, spec in data.items() if name != "$inputs"} if isinstance(data, dict) else {}
        if not checks:
            add("C test manifest declares no checks", manifest)
        for name, spec in checks.items():
            sources = spec.get("sources") if isinstance(spec, dict) else None
            if not isinstance(sources, list) or not sources or not all(isinstance(source, str) for source in sources):
                add(f"{name} must list C test sources", manifest)
                continue
            for source in sources:
                # The test runner resolves generated inputs when it runs the tests.
                if not source.startswith("$") and not (directory / source).is_file():
                    add(f'{name} has a missing source "{_relative(tree, (directory / source).resolve())}"', manifest)
        return
    add(f'needs host tests declared in "tests" or tests/{C_TEST_MANIFEST}', component.manifest)


def _package_headers(tree, component, add):
    if component.layer not in CAMERA_NEUTRAL:
        return
    for scan in tree.scan(component):
        for line, header, kind, _ in scan.includes:
            if kind in ("stock", "hook-header"):
                add(f'uses the legacy header "{header}"', scan.path, line)


def _manifest_fields(value, keys, prefix=""):
    if isinstance(value, dict):
        for key, item in value.items():
            where = f"{prefix}.{key}" if prefix else key
            if key in keys:
                yield where, item
            else:
                yield from _manifest_fields(item, keys, where)
    elif isinstance(value, list):
        for index, item in enumerate(value):
            yield from _manifest_fields(item, keys, f"{prefix}[{index}]")


def _stock_declarations(meta, manifest, add):
    for field, _ in _manifest_fields(meta, STOCK_DECLARATIONS):
        add(f'"{field}" belongs in a generated stock package', manifest)


def _stock_package(tree, component, add):
    _stock_declarations(component.meta, component.manifest, add)


def _layout_findings(tree, names, *, unknown=False):
    for name, (path, meta) in sorted(tree.package_manifests.items()):
        if names and name not in names:
            continue
        if not isinstance(meta, dict):
            if unknown:
                yield Finding(name, "package-7", "package rule 7: manifest must be an object", _relative(tree, path))
            continue
        keys = mod_package_layout.unknown_keys(meta, path.name) if unknown else mod_package_layout.selection_keys(meta)
        if keys:
            reason = "unknown manifest keys" if unknown else "legacy selection keys"
            yield Finding(name, "package-7", f"package rule 7: {reason}: {', '.join(keys)}", _relative(tree, path))


PACKAGE_RULES = {
    mod_package_layout.RATCHET: (7, None),
    mod_package.HEADERS: (1, _package_headers),
    "body-wiring": (4, _body_wiring),
    "package-shape": (2, _package_shape),
    STOCK_PACKAGE_RULE: (3, _stock_package),
    "host-tests": (6, _package_tests),
}


def _stock_reference_findings(tree, selected):
    # Package references and generator output have no legacy exceptions.
    if not selected:
        try:
            generated = mod_stock_package.generated_packages(tree.mods, tree.stock_targets)
            for path, reason in mod_stock_package.differences(tree.mods, generated):
                yield Finding(STOCK_PACKAGE_RULE, "package-3",
                              f"package rule 3: {reason}; run python -m decomp.tools.mod_stock_package",
                              _relative(tree, path))
        except (OSError, ValueError, RegistryError) as error:
            yield Finding(STOCK_PACKAGE_RULE, "package-3", f"package rule 3: {error}")

    manifests = [(name, item.manifest, item.meta, item.is_library and item.layer == "implementation")
                 for name, item in tree.components.items() if not selected or name in selected]
    if not selected:
        manifests.extend((path.relative_to(tree.mods).as_posix(), path, meta, False)
                         for path, meta in tree.other_mod_manifests.items())
    for name, manifest, meta, platform in manifests:
        for field, firmware in _manifest_fields(meta, {mod_stock_package.REFERENCE}):
            if not platform:
                reason = "only a platform part may list a stock package"
            elif firmware == mod_stock_package.SELECTED:
                continue
            elif (not isinstance(firmware, str) or not re.fullmatch(r"[a-z0-9]+(?:-[a-z0-9]+)+", firmware)
                  or not mod_stock_package.package_path(tree.mods, firmware).is_file()):
                reason = f"no generated stock package for {firmware!r}"
            else:
                continue
            yield Finding(name, "package-3", f'package rule 3: "{field}": {reason}', _relative(tree, manifest))


def package_findings(tree, rule, names=()):
    """Measure a package rule without applying its list."""
    if rule == mod_package_layout.RATCHET:
        return list(_layout_findings(tree, names))
    number, scan = PACKAGE_RULES[rule]
    findings = []
    for name in sorted(names or tree.components):
        component = tree.components.get(name)
        if component is None:
            continue

        def add(message, path, line=0):
            findings.append(Finding(name, f"package-{number}", f"package rule {number}: {message}",
                                    _relative(tree, path), line))

        scan(tree, component, add)
    if rule == STOCK_PACKAGE_RULE and not names:
        for path, meta in tree.other_mod_manifests.items():
            name = path.relative_to(tree.mods).as_posix()

            def add(message, path):
                findings.append(Finding(name, "package-3", f"package rule 3: {message}", _relative(tree, path)))

            _stock_declarations(meta, path, add)
    return findings


def _ratchet_entries(tree, rule, number):
    path = mod_package.ratchet_file(tree.mods, rule)
    relative = _relative(tree, path)
    try:
        return relative, mod_package.read_ratchet(path), []
    except (OSError, ValueError) as error:
        reason = error.strerror if isinstance(error, OSError) else str(error)
        return relative, frozenset(), [
            Finding(rule, f"package-{number}", f"cannot read package rule {number} ratchet: {reason}", relative)]


def _package_ratchet(tree, rule, names):
    number, _ = PACKAGE_RULES[rule]
    relative, listed, errors = _ratchet_entries(tree, rule, number)
    if errors:
        return errors
    measured = package_findings(tree, rule, names)
    failing = {finding.component for finding in measured}
    findings = [finding for finding in measured if finding.component not in listed]
    for name in sorted((listed & names if names else listed) - failing):
        present = name in tree.components or (rule == STOCK_PACKAGE_RULE and (tree.mods / name).is_file())
        if rule == mod_package_layout.RATCHET:
            present = name in tree.package_manifests
        reason = "now passes" if present else "no longer exists"
        findings.append(Finding(name, f"package-{number}", f"package rule {number}: {reason}; remove the name", relative))
    return findings


def _build_ratchets(tree, names, *, report=False):
    # Static checks validate membership. Ninja measures ELF violations on the
    # processors and configurations actually built.
    for rule in (mod_package.CARD_HEADERS, mod_package.IMPORTS, mod_package.STORAGE):
        path, listed, errors = _ratchet_entries(tree, rule, 1)
        yield from errors
        for name in sorted(listed & names if names else listed):
            item = tree.components.get(name)
            if item is None:
                message = "no longer exists; remove the name"
            elif item.layer is None or (rule == mod_package.STORAGE and item.layer != "pure"):
                message = "no longer subject to this check; remove the name"
            elif report:
                message = f"deferred {rule.removeprefix('package-')}"
            else:
                continue
            yield Finding(name, "package-1", f"package rule 1: {message}", path)


def _public_header_findings(tree, selected):
    for header, owners in sorted(tree.public_headers.by_include.items()):
        if len(owners) < 2:
            continue
        libraries = sorted(owners)
        for owner in libraries:
            component = f"lib/{owner}"
            if not selected or component in selected:
                path = tree.libs / owner / "include" / header
                yield Finding(component, "package-2",
                              f"package rule 2: public header {header!r} has multiple owners: "
                              + ", ".join(libraries), _relative(tree, path))


def hook_debt(tree, names=()):
    """Key each forbidden declaration by owner path and normalized arguments."""
    for name, component in tree.components.items():
        if names and name not in names:
            continue
        layer = component.layer or (None if component.is_library else "feature")
        if layer not in ("pure", "feature"):
            continue
        if name in tree.scans:
            files = ((scan.path, scan.hooks) for scan in tree.scans[name])
        else:
            files = ((path, mod_hook_policy.declarations(path.read_text(errors="replace"),
                                                         assembly=path.suffix in (".S", ".inc")))
                     for path in tree.files(component))
        for file, declarations in files:
            path = _relative(tree, file)
            hooks = [hook for hook in declarations if layer == "pure" or hook.custom_thunk]
            for key, hook in mod_hook_policy.ratchet_keys(path, hooks):
                message = (f"{hook.spelling} declares a hook in a pure library" if layer == "pure"
                           else f"{hook.spelling} needs an implementation library")
                yield key, Finding(name, "hook", message, path, hook.line)


def _hook_ratchet(tree, names):
    ratchet = mod_package.ratchet_file(tree.mods, HOOK_RATCHET)
    path = _relative(tree, ratchet)
    try:
        listed = mod_package.read_ratchet(ratchet) if ratchet.is_file() else frozenset()
    except (OSError, ValueError) as error:
        yield Finding(HOOK_RATCHET, "hook", f"cannot read hook ratchet: {error}", path)
        return
    measured = dict(hook_debt(tree, names))
    yield from (finding for key, finding in measured.items() if key not in listed)
    if names:
        return
    for key in sorted(listed - measured.keys()):
        yield Finding(HOOK_RATCHET, "hook", f"remove obsolete hook ratchet entry for {key}", path)
    if tree.mods == mod.MODS:
        base = subprocess.run(["git", "show", f"origin/main:{path}"], cwd=mod.ROOT, text=True,
                              capture_output=True, check=False)
        if base.returncode == 0:
            for key in sorted(listed - set(base.stdout.splitlines())):
                yield Finding(HOOK_RATCHET, "hook", f"the hook ratchet may only shrink: {key}", path)


def check(tree, names=()):
    """Findings for every component against the layer it declares. A named
    component must declare one."""
    findings = []
    selected = set()
    for name in names:
        key = name if name in tree.components or name.startswith("lib/") else "lib/" + name
        if key not in tree.components:
            findings.append(Finding(name, "manifest", "no mod or library has this name"))
        elif tree.components[key].layer is None:
            findings.append(Finding(key, "manifest", 'declares no "layer"'))
        selected.add(key)
    for name, component in tree.components.items():
        layer = component.layer
        if layer is None or (selected and name not in selected):
            continue
        valid = LAYERS if component.is_library else MOD_LAYERS
        if layer not in valid:
            findings.append(Finding(name, "manifest", f'"layer" must be one of {", ".join(valid)}; it is {layer!r}'))
            continue
        try:
            violations = _held_to(tree, component, evaluate(tree, component, layer))
            findings += [finding for finding in violations
                         if finding.category != "hook" or layer not in ("pure", "feature")]
        except ValueError as error:
            if not component.layout:
                raise
            findings.append(Finding(name, "package-7", f"package rule 7: {error}",
                                    _relative(tree, component.manifest)))
    findings = _layer_exceptions(tree, selected, findings)
    if not selected:
        findings += _before(tree) + _misplaced(tree) + _operation_tables(tree) + _plan(tree)
    findings += _copy_ratchet(tree, selected)
    findings += _weak_call_ratchet(tree, selected)
    for rule in PACKAGE_RULES:
        findings += _package_ratchet(tree, rule, selected)
    findings.extend(_layout_findings(tree, selected, unknown=True))
    findings.extend(_public_header_findings(tree, selected))
    findings.extend(_stock_reference_findings(tree, selected))
    findings.extend(_build_ratchets(tree, selected))
    findings.extend(_hook_ratchet(tree, selected))
    findings.extend(_legacy_hook_findings(tree, selected))
    return findings


def _layer_exceptions(tree, selected, findings):
    """Drop the listed findings and refuse entries that no longer match one."""
    ratchet = mod_package.ratchet_file(tree.mods, LAYER_EXCEPTIONS)
    if not ratchet.is_file():
        return findings
    path = _relative(tree, ratchet)
    try:
        listed = mod_package.read_ratchet(ratchet)
    except ValueError as error:
        return findings + [Finding(LAYER_EXCEPTIONS, "manifest", f"cannot read the layer exceptions: {error}", path)]
    matched, remaining = set(), []
    for finding in findings:
        key = f"{finding.component} {finding.category} {finding.path}: {finding.message}"
        if key in listed:
            matched.add(key)
        else:
            remaining.append(finding)
    for entry in sorted(listed - matched):
        if not selected or entry.split(" ", 1)[0] in selected:
            remaining.append(Finding(LAYER_EXCEPTIONS, "manifest",
                                     f'layer exception "{entry}" matches nothing; remove the line', path))
    return remaining


def _legacy_hook_findings(tree, names):
    """Every file under the mods, or under the named components, that
    hook-rename would still migrate. The detector lists Git's tracked and
    unignored files, so a tree outside a Git checkout has none to list."""
    root = tree.decomp.parent.resolve()
    if not (root / ".git").exists():
        return
    directories = [tree.components[name].directory for name in sorted(names) if name in tree.components]
    scopes = [directory.resolve().relative_to(root).as_posix()
              for directory in directories or [tree.mods]
              if directory.resolve().is_relative_to(root)]
    if not scopes:
        return
    for path in hook_rename.legacy_paths(root, scopes):
        yield Finding(tree.owner(root / path) or path, "legacy-hook",
                      "uses a legacy hook name; run mise run hook-rename", path)


def committed_findings(tree, files):
    """The findings a commit of these repository files must fix: those in a
    file it touches, and every finding of a mod or library whose manifest it
    touches (PROJECT.md rule 2)."""
    committed = {os.path.normpath(name) for name in files}
    manifests = {name: _relative(tree, component.manifest) for name, component in tree.components.items()}
    failing = []
    for finding in check(tree):
        path = os.path.normpath(finding.path or manifests.get(finding.component, ""))
        if (path and (path in committed or any(name.startswith(path + "/") for name in committed))) \
                or manifests.get(finding.component) in committed:
            failing.append(finding)
    return failing


def _held_to(tree, component, findings):
    """The findings a declared component fails on. A feature that still uses a
    library from before the rules is held to what its own code controls: no
    patch, stock name or header, assembly, firmware key or per-family copy, and
    no library that retires. Using the old library, the placement its interface
    requires and the second processor width are owed once that library
    declares a layer; `todo NAME` lists them. An implementation that uses an
    old library owes only that dependency."""
    if component.layer == "implementation":
        def old_dependency(finding):
            name = finding.message.split(" is ", 1)[0]
            return (finding.category == "dependency" and finding.message.startswith(f"{name} is without a layer;")
                    and tree.old_library(name))
        return [finding for finding in findings if not old_dependency(finding)]
    old = {"lib/" + library for library in component.base_libs if tree.old_library("lib/" + library)}
    if component.layer != "feature" or not old:
        return findings

    def owed(finding):
        if finding.category in OWED_WITH_OLD_LIBRARIES:
            return True
        if finding.category in ("dependency", "include", "undeclared"):
            return any(name in finding.message for name in old) or "without a layer" in finding.message
        return finding.category == "stock-include" and "belongs to no layer" in finding.message
    return [finding for finding in findings if not owed(finding)]


def _before(tree):
    """New work declares a layer: a mod or library without one is on the list
    of those from before the rule, and the list holds no stale name."""
    findings = []
    path = _relative(tree, tree.mods / BEFORE)
    if not (tree.mods / BEFORE).is_file():
        return findings
    listed = tree.before["mods"] | tree.before["libraries"]
    for name, component in tree.components.items():
        if component.layer is None and name not in listed:
            findings.append(Finding(name, "manifest", (
                'is a new library and declares no "layer": pure, feature (policy several mods share), an interface of '
                "the catalog, or an implementation in its interface's folder (LAYERS.md)" if component.is_library else
                'is a new mod and declares no "layer": a mod is a feature, with its firmware code in the '
                "implementation of an interface (LAYERS.md)"), path))
    for name in sorted(listed):
        component = tree.components.get(name)
        if component is None or component.layer is not None:
            findings.append(Finding(name, "manifest", "is listed as having no layer and "
                                    + ("no longer exists" if component is None else "declares one now")
                                    + "; remove the name", path))
    return findings


def belongs_in_an_interface(tree, component):
    """Why a top-level library belongs in an interface's folder under a
    generation's name, or None: its name carries one generation, body or
    architecture, or it is firmware-specific and one generation's builds
    alone link it."""
    if not component.is_library or component.parent or component.layer in CAMERA_NEUTRAL:
        return None
    if tree.bodies.named_for_one(component.leaf):
        return "is named for one generation or body"
    generations = {tree.bodies.firmwares[firmware] for firmware in tree.linked.get(component.name, ())}
    if len(generations) == 1 and len(tree.target_generations) > 1 and firmware_evidence(tree, component):
        return f"is firmware-specific and only {next(iter(generations))} builds link it"
    return None


def operation_tables(tree):
    """Map candidate service tables to their first definition (path, line).
    A function can group callbacks for one operation. Check such a local
    definition only if the function returns the table to other code."""
    layers = {name: component.layer for name, component in tree.components.items()}

    def interface_of(component):
        while component is not None and layers.get(component.name) != "interface":
            component = tree.components.get(component.parent) if component.parent else None
        return component

    families = {}
    for component in tree.components.values():
        if component.layer in ("interface", "implementation"):
            owner = interface_of(component)
            if owner is not None:
                families.setdefault(owner.name, []).extend(tree.files(component))
    found = {}
    for owner, paths in sorted(families.items()):
        code = {path: mod.strip_comments(path.read_text(errors="replace"), assembly=path.suffix == ".S")
                for path in paths}
        tables = {match.group(1) for path, text in code.items() if path.suffix == ".h"
                  for match in STRUCT_BODY.finditer(text) if len(FUNCTION_POINTER.findall(match.group(2))) >= 2}
        for path, text in code.items():
            if path.suffix != ".c":
                continue
            candidates = [(name, match) for name in sorted(tables)
                          for match in re.finditer(STRUCT_DEFINITION.format(name), text)]
            candidates.extend((match.group(1), match) for match in FUNCTION_ARRAY.finditer(text))
            if not candidates:
                continue
            spans = list(cdefs.spans(text))
            for name, match in candidates:
                end = next((end for _, _, start, end in spans if start < match.start() < end), None)
                if end and not re.search(rf"\breturn\s*\(?\s*&?\s*{match.group(1)}\s*\)?\s*;", text[match.end():end]):
                    continue
                found.setdefault((owner, name), (path, text.count("\n", 0, match.start()) + 1))
    return found


def _operation_tables(tree):
    return [
        Finding(owner, "binding", f"{name} is a table of operations. Define the service's functions by name "
                "and link the implementation directly (LAYERS.md).", _relative(tree, where), line)
        for (owner, name), (where, line) in sorted(operation_tables(tree).items())
    ]


def _misplaced(tree):
    """No new top-level library is one generation's alone, and the list of
    those from before the rule holds no stale name."""
    findings = []
    listed = {"lib/" + name for name in tree.misplaced}
    path = _relative(tree, tree.mods / MISPLACED)
    for name, component in tree.components.items():
        reason = belongs_in_an_interface(tree, component)
        if reason and name not in listed:
            findings.append(Finding(name, "layout", f"{reason}; it belongs in its interface's folder under that "
                                                    "generation's name", path))
    for name in sorted(listed):
        component = tree.components.get(name)
        if component is None or not belongs_in_an_interface(tree, component):
            findings.append(Finding(name, "layout", "is listed as a misplaced library and no longer is one; "
                                                    "remove the name", path))
    return findings


def component_copies(tree, component):
    """{copy: (category, path)} of one mod's per-family copies: a folder named
    for one generation, body or architecture, or a source only one family compiles."""
    found = {}
    for folder in tree.family_folders(component):
        found[folder.name] = ("layout", folder)
    for source in component.rewritten_sources:
        found[source] = ("manifest", Path(os.path.normpath(component.directory / source)))
    return found


def per_family_copies(tree):
    """{name: (category, path)} of every per-family copy the mods without a
    layer hold today: the copies the ratchet holds."""
    found = {}
    for name, component in tree.components.items():
        if not component.is_library and component.layer is None:
            found.update((f"{name}/{copy}", item) for copy, item in component_copies(tree, component).items())
    return found


def _copy_ratchet(tree, selected=()):
    """Rule 1 of PROJECT.md: an existing mod may not gain another per-family
    copy once every service its plan row names is declared. The copies that
    existed when the rule began are listed, and the list only shrinks."""
    path = mod_package.ratchet_file(tree.mods, COPIES)
    relative = _relative(tree, path)
    try:
        listed = mod_package.read_ratchet(path)
    except (OSError, ValueError) as error:
        reason = error.strerror if isinstance(error, OSError) else str(error)
        return [Finding(COPIES, "manifest", f"cannot read the per-family copy ratchet: {reason}", relative)]
    present = per_family_copies(tree)
    findings = []
    for name, component in tree.components.items():
        if component.is_library or component.layer is not None or (selected and name not in selected):
            continue
        needed = (tree.plan["mods"].get(name) or {}).get("interfaces") or ()
        if not needed or any(tree.layers.get("lib/" + interface) != "interface" for interface in needed):
            continue
        for copy, (category, item_path) in sorted(component_copies(tree, component).items()):
            if f"{name}/{copy}" in listed:
                continue
            where = f"{copy}/" if category == "layout" else f'"{copy}"'
            findings.append(Finding(name, category, (
                f"{where} is a per-family copy and the services this mod needs are declared; "
                "convert the mod to a feature instead (PROJECT.md rule 1)"), _relative(tree, item_path)))
    for entry in sorted(listed):
        owner = next((name for name in tree.components if entry == name or entry.startswith(name + "/")), None)
        if selected and owner not in selected:
            continue
        component = tree.components.get(owner) if owner else None
        if component is None:
            reason = "names a mod that no longer exists"
        elif component.layer is not None:
            reason = "is in a mod that declares a layer"
        elif entry not in present:
            reason = "is no longer a per-family copy"
        else:
            continue
        findings.append(Finding(owner or entry, "manifest",
                                f'per-family copy ratchet: "{entry}" {reason}; remove the name', relative))
    return findings


def _weak_call_ratchet(tree, selected=()):
    """No new "weak_calls" entry: a weak call hides a dependency, so a new one
    goes through a declared library or interface instead. The entries that
    existed when the rule began are listed, and the list only shrinks."""
    path = mod_package.ratchet_file(tree.mods, WEAK_CALLS)
    relative = _relative(tree, path)
    try:
        listed = mod_package.read_ratchet(path)
    except (OSError, ValueError) as error:
        reason = error.strerror if isinstance(error, OSError) else str(error)
        return [Finding(WEAK_CALLS, "manifest", f"cannot read the weak-call ratchet: {reason}", relative)]
    present = {f"{name} {call}" for name, component in tree.components.items() for call in weak_calls(component)}
    findings = []
    for entry in sorted(present - listed):
        name, call = entry.split(" ", 1)
        if selected and name not in selected:
            continue
        findings.append(Finding(name, "manifest", (
            f'"weak_calls" records {call}, a new hidden dependency; name the library that defines it in "libs" '
            "or reach it through an interface (LAYERS.md, weak-calls)"),
            _relative(tree, tree.components[name].manifest)))
    for entry in sorted(listed - present):
        name = entry.split(" ", 1)[0]
        if selected and name not in selected:
            continue
        findings.append(Finding(name, "manifest",
                                f'weak-call ratchet: "{entry}" is no longer recorded; remove the line', relative))
    return findings


def destination_kind(to):
    return to.split(":")[0].split(" ")[0]


def _plan(tree):
    """Every row of the plan names something that exists and is still to do,
    with a destination the plan's own interfaces can hold."""
    findings = []
    path = _relative(tree, tree.mods / PLAN)
    interfaces = tree.plan["interfaces"]

    def add(name, message):
        findings.append(Finding(name, "manifest", message, path))

    def sent_to(name, text):
        for interface in dict.fromkeys(filter(None, (part for match in SENT_TO.findall(text) for part in match))):
            if interface not in interfaces:
                add(name, f"sends code to {interface}, which the plan does not list as an interface")

    for interface, entry in interfaces.items():
        name = "lib/" + interface
        unknown = sorted(set(entry) - CATALOG_FIELDS)
        if unknown:
            add(name, f"has catalog fields the plan does not define: {', '.join(unknown)}")
        if entry.get("group") not in GROUPS:
            add(name, f"is in group {entry.get('group')!r}; the groups are {', '.join(GROUPS)}")
        if "platform_providers" in entry and type(entry["platform_providers"]) is not bool:
            add(name, "platform_providers must be a boolean")
        if not entry.get("capability"):
            add(name, "has no capability: the one thing the interface is")
        if not entry.get("operations"):
            add(name, "lists no operations; an interface is designed from what its callers ask of it")
        for field in CATALOG_LISTS:
            value = entry.get(field, [])
            if not isinstance(value, list) or not all(isinstance(item, str) and item for item in value):
                add(name, f"{field} must be a list of sentences")

    for group, entry in tree.plan["groups"].items():
        name = "group " + group
        if set(entry) != GROUP_FIELDS or not entry["what"] or not entry["to"]:
            add(name, f"a group says what is copied, the libraries that hold a copy and what replaces them "
                      f"({', '.join(sorted(GROUP_FIELDS))})")
            continue
        gone = [library for library in entry["libraries"] if "lib/" + library not in tree.components]
        if gone:
            add(name, f"names {', '.join('lib/' + library for library in gone)}, which no longer "
                      f"{'exists' if len(gone) == 1 else 'exist'}; remove the group when one copy remains")
    for library, row in tree.plan["libraries"].items():
        name = "lib/" + library
        match = DESTINATION.match(row["to"])
        component = tree.components.get(name)
        unknown = sorted(set(row) - ROW_FIELDS)
        if unknown:
            add(name, f"has row fields the plan does not define: {', '.join(unknown)}")
        if row.get("review", REVIEWS[0]) not in REVIEWS:
            add(name, f"review must be one of {', '.join(REVIEWS)}")
        if any(type(row.get(field, 0)) is not int or row.get(field, 0) < 0 for field in ("pure_lines", "platform_lines")):
            add(name, "pure_lines and platform_lines are counts of source lines")
        if component is None:
            add(name, "is planned and no longer exists; remove its row")
        elif match is None:
            add(name, f"has no valid destination: {row['to']!r}")
        elif component.layer and DONE_IN_PLACE.get(destination_kind(row["to"])) == component.layer:
            add(name, f"declares {component.layer}, as planned; remove its row")
        if match:
            for interface in filter(None, (match["interface"], match["implementation"], match["fact"])):
                if interface not in interfaces:
                    add(name, f"is planned for {interface}, which the plan does not list as an interface")
            if match["merge"] and match["merge"] not in tree.plan["libraries"] \
                    and "lib/" + match["merge"] not in tree.components:
                add(name, f"merges into lib/{match['merge']}, which does not exist")
            if row["to"].startswith("split:"):
                sent_to(name, row["to"])
    for mod_name, row in tree.plan["mods"].items():
        component = tree.components.get(mod_name)
        if component is None or component.is_library:
            add(mod_name, "is planned and no longer exists; remove its row")
        elif component.layer == "feature":
            add(mod_name, "declares feature, as planned; remove its row")
        for interface in row["interfaces"]:
            if interface not in interfaces:
                add(mod_name, f"needs {interface}, which the plan does not list as an interface")
        sent_to(mod_name, row["moves"])
    return findings


def firmware_evidence(tree, component):
    """Why an undeclared library is firmware-specific already, or ()."""
    reasons = [f'"{key}"' for key in (*FIRMWARE_KEYS, "aliases") if component.meta.get(key)]
    if component.name in tree.selectors:
        reasons.append("selected per firmware by " + ", ".join(sorted(tree.selectors[component.name])))
    scans = tree.scan(component)
    if any(scan.hooks for scan in scans):
        reasons.append("firmware patches")
    if any(scan.stock_names for scan in scans):
        reasons.append("stock address names")
    if any(kind == "stock" for scan in scans for _, _, kind, _ in scan.includes):
        reasons.append("stock headers")
    return tuple(reasons)


def one_body_reason(tree, component):
    """Why an undeclared library serves a single body, or None. What each
    body's build links decides, so renaming a folder changes nothing."""
    if component.layer is not None:
        return None
    scope = tree.bodies.scope(component.leaf)
    if scope and scope[0] == "body":
        return f"named for one {scope[1]} body"
    linked = tree.linked.get(component.name, ())
    bodies = {firmware.rsplit("-", 1)[0] for firmware in linked}
    if len(bodies) == 1 and firmware_evidence(tree, component):
        generation = tree.bodies.firmwares[next(iter(linked))]
        siblings = {firmware.rsplit("-", 1)[0] for firmware in tree.targets
                    if tree.bodies.firmwares[firmware] == generation}
        if len(siblings) > 1:
            return f"only the {next(iter(bodies))} build links it, of {len(siblings)} {generation} bodies"
    return None


def repeated_selections(tree):
    """Libraries a selection table lists for several bodies of one generation:
    a choice by processor, spelled body by body."""
    rows = []
    for name, component in tree.components.items():
        if component.layer == "implementation":
            continue
        for prefix, block in (("", component.meta), *((where + ".", block)
                                                      for where, block in component.sections.items())):
            groups = {}
            for firmware, libs in (block.get("target_libs") or {}).items():
                generation = tree.bodies.firmwares.get(firmware)
                for library in libs if generation else ():
                    groups.setdefault((generation, library), []).append(firmware)
            for (generation, library), firmwares in sorted(groups.items()):
                if len(firmwares) > 1:
                    rows.append(dict(name=name, where=prefix + "target_libs", generation=generation,
                                     firmwares=sorted(firmwares), library=library))
    return rows


def lifts(tree, threshold=0.85, minimum=30):
    """Files of the same name in sibling generation or body folders that are
    nearly the same: candidates to move up into the folder they share."""
    siblings = {}
    for component in tree.components.values():
        if component.parent and tree.bodies.scope(component.leaf):
            siblings.setdefault(component.parent, []).append(component)
    rows = []
    for parent, group in sorted(siblings.items()):
        texts = {}
        for component in group:
            for path in tree.files(component):
                # A generator writes whole files; its outputs are alike by design.
                if ".generated." in path.name:
                    continue
                relative = path.relative_to(component.directory).as_posix()
                lines = [line.strip() for line in path.read_text(errors="replace").splitlines() if line.strip()]
                if len(lines) >= minimum:
                    texts.setdefault(relative, []).append((component.leaf, lines))
        for relative, copies in sorted(texts.items()):
            # Folders whose copies are alike form one group, however many pairs agree.
            group_of = {folder: folder for folder, _ in copies}
            lowest = {}

            def find(folder):
                while group_of[folder] != folder:
                    folder = group_of[folder]
                return folder

            for index, (first, first_lines) in enumerate(copies):
                for second, second_lines in copies[index + 1:]:
                    matcher = SequenceMatcher(None, first_lines, second_lines, autojunk=False)
                    if matcher.real_quick_ratio() < threshold or matcher.quick_ratio() < threshold:
                        continue
                    ratio = matcher.ratio()
                    if ratio >= threshold:
                        root, other = find(first), find(second)
                        group_of[other] = root
                        lowest[root] = min(ratio, lowest.get(root, 1), lowest.pop(other, 1) if other != root else 1)
            lengths = dict((folder, len(lines)) for folder, lines in copies)
            for root, ratio in lowest.items():
                folders = sorted(folder for folder in group_of if find(folder) == root)
                rows.append(dict(parent=parent, file=relative, folders=folders, same=round(ratio * 100),
                                 lines=min(lengths[folder] for folder in folders)))
    rows.sort(key=lambda row: (-row["lines"] * (len(row["folders"]) - 1), row["parent"], row["file"]))
    return rows


def pure_ready(tree):
    """Undeclared libraries that satisfy the pure rules once labeled together."""
    layers = dict(tree.layers)
    candidates = {name for name, component in tree.components.items()
                  if component.is_library and component.layer is None}
    for name in candidates:
        layers[name] = "pure"
    changed = True
    while changed:
        changed = False
        for name in sorted(candidates):
            if evaluate(tree, tree.components[name], "pure", layers):
                candidates.discard(name)
                layers[name] = None
                changed = True
    return candidates


def target_bindings(tree, feature, firmware):
    """Trace manifest-selected providers and report the dependency where selection stops."""
    generation = tree.bodies.firmwares[firmware]
    pending = [feature.name]
    seen = set()
    providers, missing, blocked = {}, set(), {}
    while pending:
        name = pending.pop()
        if name in seen:
            continue
        seen.add(name)
        component = tree.components.get(name)
        if component is None:
            blocked[name] = "library does not exist"
            continue
        meta = component.meta
        if (isinstance(meta.get("targets"), list) and firmware not in meta["targets"]
                or firmware in (meta.get("unported") or {})):
            blocked[name] = "manifest excludes this firmware"
            continue
        entry = tree.plan["interfaces"].get(component.leaf, {})
        needs_provider = component.layer == "interface" and entry.get("platform_providers")
        try:
            dependencies = tree.libs_for(component, firmware)
        except mod_library_dependencies.MissingSelection as error:
            if needs_provider:
                missing.add(name)
            else:
                blocked[name] = str(error)
            continue
        except mod_library_dependencies.SelectionError as error:
            blocked[name] = str(error)
            continue
        keys = ["lib/" + lib for lib in dependencies]
        if needs_provider:
            selected = [key for key in keys if key.startswith(name + "/")
                        and tree.layers.get(key) == "implementation"]
            if selected:
                providers[name] = selected
            else:
                missing.add(name)
        pending.extend(keys)
    return dict(generation=generation, providers=providers, missing=sorted(missing), blocked=blocked)


def coverage(tree):
    """Provider bindings for each firmware with a mod target. Execution evidence lives in the scorecard."""
    return [dict(name=name, targets={firmware: target_bindings(tree, tree.components[name], firmware)
                                     for firmware in tree.targets})
            for name in tree.shipped if tree.components[name].layer == "feature"]


def todo(tree):
    """The whole to-do list as plain data: the plan's rows that are still
    open, measured against the tree."""
    components = tree.components
    users = {}
    for name in tree.shipped:
        for key in tree.closure(components[name], every=True):
            users.setdefault(key, set()).add(name)
    evidence = {name: firmware_evidence(tree, component) for name, component in components.items()
                if component.is_library and component.layer is None}
    declared_interfaces = {name for name, component in components.items() if component.layer == "interface"}

    rows = {kind: [] for kind in ("label", "relocate", "consolidate", "split", "decide")}
    by_interface = {name: Counter() for name in tree.plan["interfaces"]}
    lines_by_interface = Counter()
    audit = []
    for library, planned in tree.plan["libraries"].items():
        name = "lib/" + library
        component = components.get(name)
        if component is None or component.layer is not None:
            continue
        kind = destination_kind(planned["to"])
        match = DESTINATION.match(planned["to"])
        interface = match and (match["interface"] or match["implementation"] or match["fact"])
        row = dict(name=name, to=planned["to"], why=planned["why"], confidence=planned["confidence"],
                   lines=tree.lines[name], users=sorted(users.get(name, ())),
                   review=planned.get("review", ""), owns=planned.get("storage", ""),
                   pure_lines=planned.get("pure_lines", 0), platform_lines=planned.get("platform_lines", 0))
        if interface in by_interface:
            generation = planned["to"].split("/")[1].split(":")[0].split("/")[0] if kind in ("impl", "fact") else ""
            by_interface[interface][f"{kind} {generation}".strip()] += 1
            lines_by_interface[interface] += row["lines"]
        if kind in ("pure", "feature-lib"):
            layer = DONE_IN_PLACE[kind]
            row["short"] = sorted({finding.category for finding in evaluate(tree, component, layer)
                                   if finding.category != "dependency"})
            rows["label"].append(row)
            if kind == "pure" and evidence.get(name):
                audit.append(dict(name=name, reason="planned pure, with " + ", ".join(evidence[name])))
        elif kind in ("impl", "interface", "program"):
            rows["relocate"].append(row)
        elif kind in ("fact", "merge-into"):
            rows["consolidate"].append(row)
        elif kind == "split":
            rows["split"].append(row)
        elif kind == "unsure":
            rows["decide"].append(row)
    for name, component in components.items():
        if component.is_library and component.layer is None and name.removeprefix("lib/") not in tree.plan["libraries"]:
            rows["decide"].append(dict(name=name, to="unplanned", why="No row of the plan names it.", confidence="low",
                                       lines=tree.lines[name], users=sorted(users.get(name, ()))))
    for group in rows.values():
        group.sort(key=lambda row: (-len(row["users"]), -row["lines"], row["name"]))

    mods = []
    for name in tree.shipped:
        component = components[name]
        if component.layer is not None:
            continue
        planned = tree.plan["mods"].get(name, dict(interfaces=[], moves="", delete="", blockers="unplanned"))
        if planned.get("retire"):
            continue
        counts = Counter(finding.category for finding in evaluate(tree, component, "feature"))
        row = dict(name=name, lines=tree.lines[name], rewritten_lines=component.rewritten_lines,
                   one_firmware_lines=component.one_firmware_lines,
                   rewritten=sorted({where.split(".target_sources")[0] for where, names
                                     in component.family_sources.items()
                                     if set(names) - set(component.base_sources)}),
                   findings={category: counts[category] for category in FINDING_ORDER if counts[category]},
                   interfaces=["lib/" + interface for interface in planned["interfaces"]],
                   moves=planned["moves"], delete=planned["delete"], blockers=planned["blockers"])
        row["waiting"] = [key for key in row["interfaces"] if key not in declared_interfaces]
        row["summary"] = _mod_summary(row)
        mods.append(row)
    mods.sort(key=lambda row: (len(row["waiting"]), sum(count for category, count in row["findings"].items()
                                                         if category in OWN_FINDINGS)
                               + row["rewritten_lines"] // 50, row["name"]))
    interfaces = []
    for name, entry in tree.plan["interfaces"].items():
        needing = sorted(row["name"] for row in mods if "lib/" + name in row["interfaces"])
        if by_interface[name] or needing or "lib/" + name not in declared_interfaces:
            interfaces.append(dict(name="lib/" + name, group=entry["group"], capability=entry["capability"],
                                   declared="lib/" + name in declared_interfaces,
                                   platform_providers=entry.get("platform_providers", False),
                                   operations=len(entry["operations"]), provisional=len(entry.get("provisional", ())),
                                   libraries=dict(sorted(by_interface[name].items())),
                                   lines=lines_by_interface[name], mods=needing))
    interfaces.sort(key=lambda row: (GROUPS.index(row["group"]), -len(row["mods"]), row["name"]))
    undeclared = []
    for name, component in components.items():
        if component.is_library and component.layer is None and name in users:
            uses = undeclared_uses(tree, component)
            if uses:
                optional = sum(1 for _, _, message in uses if "optional outside name" in message)
                undeclared.append(dict(name=name, headers=len(uses) - optional, optional_names=optional,
                                       lines=tree.lines[name], users=sorted(users[name])))
    undeclared.sort(key=lambda row: (-(row["headers"] + row["optional_names"]), row["name"]))
    one_body = [tree.lines[name] for name, component in components.items()
                if component.is_library and one_body_reason(tree, component)]
    by_kind = Counter()
    storage = []
    for name, component in components.items():
        if not component.is_library:
            continue
        row = tree.plan["libraries"].get(name.removeprefix("lib/"), {})
        planned = row.get("to", "")
        kind = component.layer or (destination_kind(planned) if planned else "unplanned")
        if component.layer is None and all(type(row.get(field)) is int for field in ("pure_lines", "platform_lines")):
            # A library read part by part: its pure and platform shares are the reader's estimates.
            by_kind["pure"] += row["pure_lines"]
            by_kind["platform-specific"] += row["platform_lines"]
            by_kind["glue, policy and parts that retire"] += max(0, tree.lines[name] - row["pure_lines"] - row["platform_lines"])
        else:
            by_kind[LINE_KINDS.get(kind, kind)] += tree.lines[name]
        buffers = sum(len(scan.storage) for scan in tree.scan(component)) \
            if component.layer is None and (planned == "pure" or "-> pure" in planned) else 0
        if component.layer is None and (buffers or row.get("storage")):
            storage.append(dict(name=name, buffers=buffers, owns=row.get("storage", ""), lines=tree.lines[name],
                                users=sorted(users.get(name, ()))))
    storage.sort(key=lambda row: (-len(row["users"]), -row["buffers"], row["name"]))
    declared = Counter(component.layer or "undeclared" for component in components.values() if component.is_library)
    shipped = Counter(components[name].layer or "undeclared" for name in tree.shipped)
    reached = {key for name in tree.shipped for key in tree.closure(components[name], every=True)
               if key in components} | set(tree.shipped)
    weak = []
    for name, component in components.items():
        for call, reason in sorted(weak_calls(component).items()):
            weak.append(dict(name=name, call=call, reason=reason,
                             owner=_weak_call_owner(tree, component, reason),
                             users=sorted(users.get(name, ()))))
    weak.sort(key=lambda row: (-len(row["users"]), row["name"], row["call"]))
    return dict(
        summary=dict(shipped_mods=dict(shipped), libraries=dict(declared),
                     lines=sum(tree.lines[name] for name in reached),
                     rewritten_lines=sum(components[name].rewritten_lines for name in tree.shipped),
                     rewritten_mods=sum(1 for name in tree.shipped if components[name].rewritten_lines),
                     one_body_lines=sum(one_body) + sum(components[name].one_firmware_lines for name in tree.shipped),
                     one_body_libraries=len(one_body),
                     firmware_specific_libraries=sum(map(bool, evidence.values())),
                     library_lines=dict(by_kind.most_common())),
        interfaces=interfaces,
        label=rows["label"], relocate=rows["relocate"], consolidate=rows["consolidate"], split=rows["split"],
        decide=rows["decide"], audit=audit, undeclared=undeclared, storage=storage,
        groups=[dict(name=name, what=entry.get("what", ""), to=entry.get("to", ""),
                     libraries=["lib/" + library for library in entry.get("libraries", ())],
                     users=sorted({user for library in entry.get("libraries", ()) for user in users.get("lib/" + library, ())}))
                for name, entry in tree.plan["groups"].items()],
        selections=repeated_selections(tree),
        lifts=lifts(tree),
        features=coverage(tree),
        weak_calls=weak,
        mods=mods,
    )


def totals(report):
    """The counts a snapshot records: open items by kind and lines by where they go."""
    summary = report["summary"]
    kinds = ("interfaces", "label", "relocate", "consolidate", "split", "decide", "undeclared", "weak_calls",
             "storage", "groups", "mods")
    return dict(open={kind: len(report[kind]) for kind in kinds}, library_lines=dict(summary["library_lines"]),
                lines=summary["lines"], rewritten_lines=summary["rewritten_lines"],
                one_body_lines=summary["one_body_lines"],
                features=summary["shipped_mods"].get("feature", 0), shipped_mods=sum(summary["shipped_mods"].values()))


def snapshot(tree, *, date=None, commit=None):
    """Append today's totals to the progress record and return the entry."""
    if commit is None:
        commit = subprocess.run(["git", "rev-parse", "--short=11", "HEAD"], cwd=tree.mods, capture_output=True,
                                text=True, check=False).stdout.strip()
    entry = dict(date=date or datetime.date.today().isoformat(), commit=commit, **totals(todo(tree)))
    path = tree.mods / PROGRESS
    with path.open("a") as stream:
        stream.write(json.dumps(entry, sort_keys=True) + "\n")
    return entry


def _mod_summary(row):
    """One line on what separates a shipped mod from a feature."""
    parts = []
    if row["interfaces"]:
        names = ", ".join(key.removeprefix("lib/") + ("" if key not in row["waiting"] else "*") for key in row["interfaces"])
        parts.append(f"needs {names}")
    if row["rewritten_lines"]:
        parts.append(f"{_plural(row['rewritten_lines'], 'line')} rewritten for {', '.join(row['rewritten'])}")
    parts += [_plural(count, FINDING_NOUNS[category]) for category, count in row["findings"].items()
              if category in OWN_FINDINGS]
    if row["blockers"] and row["blockers"] != "none":
        parts.append(f"blocked by: {row['blockers']}")
    return "; ".join(parts) if parts else "ready: label it a feature"


def _plural(count, noun):
    """A count with its noun; a (one, several) pair spells an irregular plural."""
    one, several = noun if isinstance(noun, tuple) else (noun, noun + "s")
    return f"{count:,} {one if count == 1 else several}"


def _counts(counter):
    return ", ".join(f"{count} {layer}" for layer, count in sorted(counter.items(), key=lambda item: -item[1]))


def render(tree, report, limit):
    summary, out = report["summary"], []
    out.append(f"Shipped mods: {_counts(summary['shipped_mods'])}")
    out.append(f"Libraries: {_counts(summary['libraries'])}; "
               f"{summary['firmware_specific_libraries']} undeclared ones are firmware-specific by evidence")
    out.append(f"Lines in the shipped mods and their libraries: {summary['lines']:,}; "
               f"{summary['one_body_lines']:,} serve one body or firmware; "
               f"{summary['rewritten_lines']:,} are mod code rewritten per family "
               f"({_plural(summary['rewritten_mods'], 'mod')})")

    out.append("Library lines by where they are or are planned to go: "
               + ", ".join(f"{kind} {count:,}" for kind, count in summary["library_lines"].items()))
    if tree.progress:
        first, now = tree.progress[0], totals(report)

        def moved(key):
            change = now["library_lines"].get(key, 0) - first["library_lines"].get(key, 0)
            return f"{key} {change:+,}"
        out.append(f"Since {first['date']} ({_plural(len(tree.progress), 'snapshot')}): "
                   f"{moved('pure')}, {moved('platform-specific')}, "
                   f"mod code rewritten per family {now['rewritten_lines'] - first['rewritten_lines']:+,}, "
                   f"open items {sum(now['open'].values()) - sum(first['open'].values()):+,}")

    def section(title, rows):
        out.append("")
        out.append(f"{title} ({len(rows)})")
        out.extend(rows[:limit] if limit else rows)
        if limit and len(rows) > limit:
            out.append(f"  ... {len(rows) - limit} more (--all)")

    def planned(row):
        return f"  {row['name']:<40} {row['to']}  [{row['lines']:,} lines, {_plural(len(row['users']), 'mod')}]"

    section("Interfaces of the plan (* in a mod's line: not declared yet)",
            [f"  {row['group']:<9} {row['name']:<22} {'declared' if row['declared'] else 'to design':<10} "
             f"{row['lines']:>7,} lines to bring in: " + (", ".join(f"{count} {kind}" for kind, count in row["libraries"].items())
                                                         or "none") + f"; {_plural(len(row['mods']), 'mod')} need it"
             for row in report["interfaces"]])
    section("Label in place: planned pure or shared feature code",
            [planned(row) + (f"; lacks: {', '.join(row['short'])}" if row["short"] else "") for row in report["label"]])
    section("Relocate: planned into an interface's folder", [planned(row) for row in report["relocate"]])
    section("Consolidate: planned to become a located fact or merge into another library",
            [planned(row) for row in report["consolidate"]])
    section("Split: planned across layers", [planned(row) for row in report["split"]])
    section("Decide: no destination yet", [planned(row) for row in report["decide"]])
    section("Undeclared uses: a library reaches another without its manifest saying so",
            [f"  {row['name']:<40} {_plural(row['headers'], 'header')} of undeclared libraries, "
             f"{_plural(row['optional_names'], 'optional outside name')}" for row in report["undeclared"]])
    section("Recorded weak calls: a hidden dependency to become a service call",
            [f"  {row['name']:<40} {row['call']} -> {row['owner']}  "
             f"({row['reason'] if len(row['reason']) <= 120 else row['reason'][:117] + '...'})"
             for row in report["weak_calls"]])
    section("Written more than once: one copy to keep",
            [f"  {row['name']:<20} {row['what']} In {', '.join(row['libraries'])}. To: {row['to']} "
             f"[{_plural(len(row['users']), 'mod')}]" for row in report["groups"]])
    section("Take the pure logic out first: it would land in a platform folder",
            [f"  {row['name']:<40} about {row['pure_lines']:,} pure lines of {row['lines']:,} "
             f"[{_plural(len(row['users']), 'mod')}]"
             for kind in ("relocate", "split", "consolidate") for row in report[kind] if row["review"] == "more-pure"])
    section("Owns storage: buffers and tables to be passed in, lent for a call or asked from memory",
            [f"  {row['name']:<40} "
             + (row["owns"] or _plural(row["buffers"], ("writable array of its own", "writable arrays of its own")))
             + f" [{_plural(len(row['users']), 'mod')}]" for row in report["storage"]])
    section("Review the plan: evidence disagrees", [f"  {row['name']:<40} {row['reason']}" for row in report["audit"]])
    section("Select by processor: one library listed body by body",
            [f"  {row['name']:<34} lib/{row['library']} for {_plural(len(row['firmwares']), ('body', 'bodies'))} "
             f"of {row['generation']}" for row in report["selections"]])
    section("Lift: nearly identical files in sibling generation or body folders",
            [f"  {row['parent']}: {row['file']} ({row['lines']:,} lines) is at least {row['same']}% the same in "
             f"{', '.join(row['folders'])}" for row in report["lifts"]])
    bindings = []
    for row in report["features"]:
        for firmware, target in row["targets"].items():
            choices = [f"{interface} -> {', '.join(libs)}" for interface, libs in target["providers"].items()]
            choices.extend(f"{interface} needs a provider" for interface in target["missing"])
            choices.extend(f"{library} ({reason})" for library, reason in target["blocked"].items())
            bindings.append(f"  {row['name']} on {firmware}: " + (", ".join(choices) or "shared code"))
    section("Feature provider selection by firmware", bindings)
    section("Shipped mods without a layer, fewest missing interfaces first",
            [f"  {row['name']:<28} {row['summary']}" for row in report["mods"]])
    return "\n".join(out)


def render_component(tree, name):
    component = tree.components.get(name) or tree.components.get("lib/" + name)
    if component is None:
        raise SystemExit(f"no mod or library named {name}")
    layer = component.layer
    target = layer or ("pure" if component.is_library else "feature")
    out = [f"{component.name}: {'declares ' + layer if layer else 'no layer; measured as a ' + target}; "
           f"{tree.lines[component.name]:,} lines"]
    if component.rewritten_lines:
        out.append(f"  {_plural(component.rewritten_lines, 'line')} rewritten per family: "
                   f"{', '.join(component.rewritten_sources)}")
    findings = evaluate(tree, component, target)
    for category in FINDING_ORDER:
        rows = [finding for finding in findings if finding.category == category]
        if rows:
            out.append(f"  {_plural(len(rows), FINDING_NOUNS[category])}:")
            out.extend(f"    {str(finding).split(': ', 1)[1]}" for finding in rows)
    if not findings:
        out.append(f"  satisfies the {target} rules")
    return "\n".join(out)


def render_interface(tree, name):
    """One interface of the plan: what it is, who needs it and every row planned into it."""
    name = name.removeprefix("lib/")
    entry = tree.plan["interfaces"].get(name)
    if entry is None:
        raise SystemExit(f"the plan has no interface named {name}; it has: {', '.join(tree.plan['interfaces'])}")
    needing = sorted(mod_name for mod_name, row in tree.plan["mods"].items() if name in row["interfaces"])
    out = [f"lib/{name} ({entry['group']}{', written once' if not entry.get('platform_providers') else ''}): {entry['capability']}"]
    for field, title in (("operations", "A caller can"), ("not", "Not in it"),
                         ("queries", "Only some generations can, so a caller asks"),
                         ("provisional", "Provisional: taken from one generation's code, to change as others arrive")):
        if entry.get(field):
            out.append(f"  {title}:")
            out.extend(f"    - {item}" for item in entry[field])
    groups, generations = {}, {}
    for library, row in tree.plan["libraries"].items():
        match = DESTINATION.match(row["to"])
        if match and name in (match["interface"], match["implementation"], match["fact"]):
            head = row["to"].split(":")[0]
            groups.setdefault(head, []).append((library, row))
        elif row["to"].startswith("split:") and re.search(rf"(?:interface|impl|fact) {re.escape(name)}(?![\w-])", row["to"]):
            groups.setdefault("split", []).append((library, row))
        for generation in re.findall(rf"(?:impl|fact) {re.escape(name)}/([a-z0-9]+)", row["to"]):
            if tree.bodies.scope(generation):
                generations[generation] = generations.get(generation, 0) + 1
    if entry.get("platform_providers"):
        out.append("  Code to bring in, by generation: "
                   + (", ".join(f"{generation} ({_plural(count, 'row')})" for generation, count in sorted(generations.items()))
                      or "none yet"))
    out.append(f"  Needed by {_plural(len(needing), 'shipped mod')}: {', '.join(needing)}")
    for head in sorted(groups):
        out.append(f"  {head} ({len(groups[head])})")
        for library, row in groups[head]:
            detail = row["to"].split(": ", 1)[1] if ": " in row["to"] else row["why"]
            out.append(f"    lib/{library:<38} {detail}")
    return "\n".join(out)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("command", nargs="?", choices=("todo", "check", "measure", "plan", "snapshot"), default="todo")
    parser.add_argument("name", nargs="*", help="todo: one mod, or lib/NAME, in detail; "
                        "check: only these, each of which must declare a layer")
    parser.add_argument("--all", action="store_true", help="todo: print every row")
    parser.add_argument("--json", action="store_true", help="todo: print the list as JSON")
    args = parser.parse_args(argv)
    sparse.require_whole("The mod layer check", mod.ROOT, READS)
    tree = Tree()
    if args.command == "check":
        findings = check(tree, args.name)
        for finding in findings:
            print(finding)
        declared = sum(1 for component in tree.components.values() if component.layer)
        print(f"{declared} declared layers, {_plural(len(findings), 'finding')}")
        return 1 if findings else 0
    if args.command == "measure":
        if args.name:
            parser.error("measure reports the whole tree")
        for rule in PACKAGE_RULES:
            for finding in package_findings(tree, rule):
                print(finding)
        for finding in _layout_findings(tree, set(), unknown=True):
            print(finding)
        for finding in _stock_reference_findings(tree, set()):
            print(finding)
        for finding in _build_ratchets(tree, set(), report=True):
            print(finding)
        return 0
    if args.command == "snapshot":
        entry = snapshot(tree)
        print(f"recorded {entry['date']} at {entry['commit']}: {sum(entry['open'].values()):,} open items, "
              + ", ".join(f"{kind} {count:,}" for kind, count in entry["library_lines"].items()))
        return 0
    if args.command == "plan":
        if args.name:
            print("\n\n".join(render_interface(tree, name) for name in args.name))
        else:
            for name, entry in sorted(tree.plan["interfaces"].items(),
                                      key=lambda item: (GROUPS.index(item[1]["group"]), item[0])):
                print(f"{entry['group']:<9} {name:<18} {entry['capability']}"
                      + (" Written once." if not entry.get("platform_providers") else ""))
    elif args.name:
        print("\n\n".join(render_component(tree, name) for name in args.name))
    elif args.json:
        json.dump(todo(tree), sys.stdout, indent=2)
        print()
    else:
        print(render(tree, todo(tree), 0 if args.all else 12))
    return 0


if __name__ == "__main__":
    sys.exit(main())
