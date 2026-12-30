"""Manifest schema, sources and public dependencies of mod packages."""

from collections import defaultdict, deque
from functools import cached_property
import json
from pathlib import Path
import re

from tools import stock_facts
from decomp.tools import hook_rename, mod_package
from decomp.tools.mod_source_files import EXCLUDED_DIRECTORIES, record_directory

RATCHET = "build-layout"
MANIFESTS = ("lib.json", "mod.json")

COMMON_KEYS = frozenset("""
    allow_raw assets cold_text_sources configurable data_text_sources description flags layer layout_fields owns_stock prefix
    firmware_target_fields stock_fallbacks stock_package symbols target_fields tests translated_text weak_calls
""".split())
MOD_KEYS = COMMON_KEYS | frozenset("""
    audit boot_events build candidate_regions card_files delivery_instructions diagnostic_entry diagnostic_firmware diagnostic_limits
    emulator_only entry entrypoints facts feature full_boot_audit name note options
    physical_acceptance recovery_diagnostic requires_mods runtime_teardown state state_tag
    status unported
""".split())
LIBRARY_KEYS = COMMON_KEYS | frozenset("""
    debug_only aliases audit boot_files compile_flags declaration_tables events local_symbols long_computations
    private_include_dirs
    public_generated release_files replaces_stock requires_provider
""".split())
SELECTION_KEYS = frozenset("""
    aarch64 architecture_flags architectures arm_o2 boot_event_targets builder debug_sources extension
    generated_source_directory include include_dirs libs soc_libs soc_sources sources target_libs
    target_requires_mods target_sources targets wired_socs xp4 xp4_targets xpp xpp_targets
""".split())

AARCH64_KEYS = frozenset({"sources", "debug_sources", "libs", "include"})
AARCH64_LIBRARY_KEYS = AARCH64_KEYS | {"target_fields"}
AARCH64_MOD_KEYS = AARCH64_KEYS | {"requires_mods", "feature"}
A7_MOD_KEYS = frozenset("""
    arm_fast_path arm_o2 asset_generators audit bitmap_assets cold_text_sources data_text_sources include libs sources
""".split())
A7_SECTION_KEYS = A7_MOD_KEYS
A7_MOD_KEYS = A7_SECTION_KEYS | {"extension", "requires_mods", "target_sources"}
A7_LIBRARY_KEYS = A7_SECTION_KEYS | frozenset("""
    assets compile_flags flags include_dirs target_fields target_libs target_sources
""".split())
EXTENSION_KEYS = frozenset({"architecture_flags", "boot", "flags", "libs", "name", "safe", "sources", "targets"})


def manifests(root, *, inputs=None):
    """Find package manifests, including standalone ports and test packages."""
    excluded = (EXCLUDED_DIRECTORIES - {"tests"}) | {"preview", "upstream"}
    for parent, dirs, files in root.walk():
        dirs[:] = sorted(name for name in dirs if name not in excluded and not name.startswith("out-"))
        found = [parent / name for name in MANIFESTS if name in files]
        record_directory(inputs, parent, found, root=root)
        yield from found


def component_name(path, root):
    return path.parent.relative_to(root).as_posix()


def selection_keys(meta):
    return sorted(SELECTION_KEYS & meta.keys())


def unknown_keys(meta, filename):
    library = filename == "lib.json"
    unknown = set(meta) - (SELECTION_KEYS | (LIBRARY_KEYS if library else MOD_KEYS))
    if not library and "soc_sources" in meta:
        unknown.add("soc_sources")
    if library and "soc_sources" in meta:
        # The shared list is the top-level "sources": a family section that
        # replaced it would copy it again for one generation.
        for field in ("xpp", "xp4", "aarch64"):
            if isinstance(section := meta.get(field), dict) and "sources" in section:
                unknown.add(f"{field}.sources")
        for field in ("xpp_targets", "xp4_targets"):
            for target, override in (meta.get(field) or {}).items():
                if isinstance(override, dict) and "sources" in override:
                    unknown.add(f"{field}.{target}.sources")
    a7 = A7_LIBRARY_KEYS if library else A7_MOD_KEYS | {"extension", "requires_mods"}
    aarch64 = AARCH64_LIBRARY_KEYS if library else AARCH64_MOD_KEYS
    sections = {"aarch64": aarch64, "xpp": a7, "xp4": a7, "extension": EXTENSION_KEYS}
    for field, allowed in sections.items():
        if isinstance(section := meta.get(field), dict):
            unknown.update(f"{field}.{key}" for key in section.keys() - allowed)
    for field in ("xpp_targets", "xp4_targets"):
        if isinstance(overrides := meta.get(field), dict):
            allowed = A7_SECTION_KEYS | {"compile_flags"} if library else A7_MOD_KEYS
            for target, override in overrides.items():
                if isinstance(override, dict):
                    unknown.update(f"{field}.{target}.{key}" for key in override.keys() - allowed)
    return sorted(unknown)


def private_include_dirs(directory, meta):
    """Resolve a library's compiler-only include directories."""
    names = meta.get("private_include_dirs", [])
    if not isinstance(names, list):
        raise ValueError(f"{directory}: private_include_dirs must list relative library directories")
    directory = directory.resolve()
    paths = []
    for name in names:
        if not isinstance(name, str) or not name or Path(name).is_absolute():
            raise ValueError(f"{directory}: private_include_dirs must list relative library directories")
        path = (directory / name).resolve()
        if path == directory or not path.is_relative_to(directory) or not path.is_dir():
            raise ValueError(f"{directory}: private include directory must exist inside the library: {name}")
        paths.append(path)
    return tuple(paths)


def read_manifest(path, root):
    """Read a package manifest, admitting legacy selection by its path in the ratchet."""
    path, root = path.resolve(), root.resolve()
    meta = json.loads(path.read_text())
    if not isinstance(meta, dict):
        raise ValueError(f"{path}: manifest must be an object")
    if unknown := unknown_keys(meta, path.name):
        raise ValueError(f"{path}: unknown manifest keys: {', '.join(unknown)}")
    if "boot_event_targets" in meta:
        targets, sources = meta["boot_event_targets"], meta.get("target_sources")
        if (path.name != "mod.json" or not isinstance(sources, dict) or not isinstance(targets, list)
                or not targets or any(not isinstance(t, str) or not sources.get(t) for t in targets)
                or len(set(targets)) != len(targets)):
            raise ValueError(f"{path}: boot_event_targets must list unique mod targets with target_sources")
    if "debug_only" in meta and not isinstance(meta["debug_only"], bool):
        raise ValueError(f"{path}: debug_only must be a boolean")
    if "requires_provider" in meta and (meta["requires_provider"] is not True or meta.get("layer") != "interface"):
        raise ValueError(f"{path}: requires_provider is true or absent, and only an interface has providers")
    sections = [meta, *(meta[key] for key in ("xpp", "xp4", "aarch64") if isinstance(meta.get(key), dict))]
    for key in ("xpp_targets", "xp4_targets"):
        if isinstance(overrides := meta.get(key), dict):
            sections.extend(section for section in overrides.values() if isinstance(section, dict))
    flag_strings = []
    if isinstance(architecture_flags := meta.get("architecture_flags"), dict):
        flag_strings.extend(flag for flag in architecture_flags.values() if isinstance(flag, str))
    for section in sections:
        if isinstance(flags := section.get("flags"), str):
            flag_strings.append(flags)
        if isinstance(flags := section.get("compile_flags"), list):
            flag_strings.append(" ".join(map(str, flags)))
    if any(re.search(r"(?:^|\s)-I\s*\./", flags) for flags in flag_strings):
        raise ValueError(f"{path}: use private_include_dirs for package-local includes instead of -I./")
    if path.name == "lib.json":
        private_include_dirs(path.parent, meta)
    if legacy := selection_keys(meta):
        listed = path.is_relative_to(root) and component_name(path, root) in mod_package.read_exceptions(root, RATCHET)
        if not listed:
            raise ValueError(f"{path}: package rule 7 forbids selection keys: {', '.join(legacy)}")
    return meta


SOURCE_SUFFIXES = {".c", ".S"}
ARCHITECTURES = {"arm32", "aarch64"}
FRAMEWORK_DIRECTORY = Path(__file__).resolve().parents[1] / "mods"
INCLUDE = re.compile(r'^[ \t]*#[ \t]*include[ \t]*(?:"([^"\n]+)"|<([^>\n]+)>)', re.M)
COMMENTS_OR_LITERALS = re.compile(r"""/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*'""", re.S)


def package_files(directory, *, inputs=None):
    """Walk owned files, stopping at another package and at build/test directories."""
    for parent, dirs, files in directory.walk():
        if parent != directory and any(name in files for name in MANIFESTS):
            dirs.clear()
            continue
        dirs[:] = sorted(name for name in dirs if name not in EXCLUDED_DIRECTORIES
                         and name not in {"arch", "preview"} and not name.startswith("out-"))
        found = [path for name in sorted(files) if (path := parent / name).is_file()]
        record_directory(inputs, parent, found, root=directory)
        yield from found


EXTENSION_DIRECTORY = "extension"


def portable_sources(directory):
    """The package's resident units; extension/ holds its extension's."""
    extension = directory / EXTENSION_DIRECTORY
    return sorted(path for path in package_files(directory)
                  if path.suffix in SOURCE_SUFFIXES and not path.is_relative_to(extension))


def extension_sources(directory, architecture="arm32"):
    """The units of a library's loadable extension: its extension/ folder's,
    selected like a package's (lib/extension/DESIGN.md, "Library extensions")."""
    extension = directory / EXTENSION_DIRECTORY
    if not extension.is_dir() or (extension / "lib.json").exists() or (extension / "mod.json").exists():
        return []
    return sources(extension, architecture)


def sources(directory, architecture, *, base=None):
    """Select portable units and overlay the requested CPU's units by stem."""
    if architecture not in ARCHITECTURES:
        raise ValueError(f"Unknown compiler architecture: {architecture}")
    portable = portable_sources(directory) if base is None else list(base)
    platform = sorted(path for path in package_files(directory / "arch" / architecture)
                      if path.suffix in SOURCE_SUFFIXES)
    positions = defaultdict(list)
    for index, path in enumerate(portable):
        positions[path.stem].append(index)
    replaced = set()
    for path in platform:
        if path in portable:
            continue
        matches = positions[path.stem]
        if len(matches) > 1 or path.stem in replaced:
            raise ValueError(f"{directory}: ambiguous {architecture} source replacement for {path.stem}")
        if matches:
            portable[matches[0]] = path
            replaced.add(path.stem)
        else:
            portable.append(path)
    return [path for path in portable if _source_on_architecture(path.relative_to(directory), architecture)]


def _source_on_architecture(relative, architecture):
    parts = relative.parts
    return len(parts) < 3 or parts[0] != "arch" or parts[1] == architecture


def selected_sources(directory, architecture, meta, section=None):
    """Keep explicit selections while the remaining source lists are retired."""
    if section is not None and "sources" in section:
        return [directory / name for name in section["sources"]]
    selected = meta.get("sources")
    if selected is None:
        return sources(directory, architecture)
    base = [directory / name for name in selected]
    # Explicit lists can still preserve the original link order as files move
    # to their CPU directories. Keep an opposite-CPU item as a replacement
    # slot until the selected overlay has been applied.
    if (directory / "arch").is_dir():
        return sources(directory, architecture, base=base)
    return base


def soc_source_names(meta, generation):
    """The source names a library's "soc_sources" adds for one processor generation.

    "soc_sources" maps each processor generation to the files that touch the
    camera there; they follow the shared "sources" every generation compiles,
    so a shared file is listed once. A library with the map and no entry for
    the generation does not build there."""
    mapping = meta.get("soc_sources")
    if mapping is None:
        return []
    if not isinstance(mapping, dict) or not mapping:
        raise ValueError("soc_sources must be a nonempty processor-to-sources map")
    for name, names in mapping.items():
        if (not isinstance(name, str) or not name or not isinstance(names, list)
                or any(not isinstance(item, str) or not item for item in names)
                or len(set(names)) != len(names)):
            raise ValueError(f"soc_sources[{name!r}] must be a list of unique source names")
    if generation not in mapping:
        raise ValueError(f"soc_sources selects no sources for {generation}")
    return list(mapping[generation])


def soc_sources(directory, meta, generation, *, selected=()):
    """Paths of the generation's "soc_sources", without the ones already selected."""
    chosen = {Path(path).resolve() for path in selected}
    paths = []
    for name in soc_source_names(meta, generation):
        path = directory / name
        if path.suffix not in (".c", ".S") or not path.is_file():
            raise ValueError(f"{directory}: SoC source {name} is missing or not .c/.S")
        if path.resolve() not in chosen:
            paths.append(path)
    return paths


def admitted_sources(directory, architecture, meta, section=None):
    sources = selected_sources(directory, architecture, meta, section)
    hook_rename.require_migrated_sources(directory, sources, FRAMEWORK_DIRECTORY)
    return sources


def includes(path):
    """Yield literal preprocessor includes, including continued directives."""
    text = path.read_text(errors="replace").replace("\\\n", "")
    code = COMMENTS_OR_LITERALS.sub(
        lambda match: re.sub(r"[^\n]", " ", match[0]) if match[0].startswith("/") else match[0], text)
    for quoted, angled in INCLUDE.findall(code):
        yield quoted or angled, bool(quoted)


def public_files(directory, *, inputs=None):
    """List exported files, excluding a provider's private target bindings."""
    for path in package_files(directory, inputs=inputs):
        if path.relative_to(directory).parts[0] != "target":
            yield path


class PublicHeaders:
    def __init__(self, libraries, *, inputs=None):
        self.libraries = libraries
        self.inputs = inputs

    @cached_property
    def by_include(self):
        owners = defaultdict(set)
        for manifest in manifests(self.libraries, inputs=self.inputs):
            if manifest.name != "lib.json":
                continue
            name = manifest.parent.relative_to(self.libraries).as_posix()
            root = manifest.parent / "include"
            for header in public_files(root, inputs=self.inputs):
                owners[header.relative_to(root).as_posix()].add(name)
        return owners

    @cached_property
    def generated(self):
        """Each library's checked-in generated directory. Its headers are not public
        and include others that only that library's build generates."""
        directories = {}
        for manifest in manifests(self.libraries, inputs=self.inputs):
            if self.inputs is not None:
                self.inputs.add(manifest)
            relative = json.loads(manifest.read_text()).get("generated_source_directory")
            if manifest.name == "lib.json" and relative:
                name = manifest.parent.relative_to(self.libraries).as_posix()
                directories[(manifest.parent / relative).resolve()] = name
        return directories

    def dependencies(self, directory, units, architecture, *, stock=False, private_includes=()):
        """Read the includes in selected units and package headers to find direct libraries."""
        public = directory / "include"
        platform = directory / "arch" / architecture
        own = {path.resolve() for root in (directory, platform)
               for path in package_files(root, inputs=self.inputs)}
        stock_roots = stock_facts.include_roots()
        pending = deque([*units, *(path for path in public_files(public) if path.suffix == ".h")])
        seen, dependencies = set(), {}
        while pending:
            path = pending.popleft().resolve()
            if path in seen:
                continue
            seen.add(path)
            if self.inputs is not None:
                self.inputs.add(path)
            for header, quoted in includes(path):
                local_roots = (directory, *private_includes, public)
                if quoted:
                    local_roots = (path.parent, *local_roots)
                if quoted and header.endswith(".c") and (path.parent / header).is_file():
                    # Another package's source, compiled into this unit with the headers beside it.
                    own.update(file.resolve() for file in package_files(
                        (path.parent / header).resolve().parent, inputs=self.inputs))
                local = next((candidate for root in local_roots
                              if (candidate := (root / header).resolve()) in own), None)
                if local is not None:
                    pending.append(local)
                    continue
                if quoted and (owner := self.generated.get((path.parent / header).resolve().parent)):
                    dependencies[owner] = None
                    continue
                if stock and (header == "api.h" or
                              any((root / header).is_file() for root in stock_roots)):
                    continue
                owners = self.by_include.get(header, ())
                if len(owners) > 1:
                    raise ValueError(f"{path}: public header {header!r} has multiple owners: "
                                     + ", ".join(sorted(owners)))
                dependencies.update(dict.fromkeys(owners))
        return list(dependencies)
