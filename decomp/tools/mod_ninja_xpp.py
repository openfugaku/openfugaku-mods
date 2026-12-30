"""Ninja producers for checked Cortex-A7 SD card builds: X-Processor Pro boot and runtime images and
X-Processor 4 boot images (the body of the target's "backend", decomp/tools/mod_sd_card_a7.py)."""
from __future__ import annotations

from dataclasses import asdict, dataclass, replace
from hashlib import sha256
from itertools import groupby
import json
import os
from pathlib import Path
import re
import shlex
import subprocess

from tools import stock_facts
from decomp.tools import (
    mod_library_dependencies, mod_menu_manifest_xpp, mod_ninja_assets, mod_ninja_extension,
    mod_ninja_target_headers, mod_package, mod_package_layout, mod_region_room, mod_sd_card_a7,
    mod_stock_package,
    mod_xp4, mod_xpp, modassets,
)
from decomp.tools.mod import ModError, TargetInputError
from decomp.tools.mod_pinned_firmware import pinned_firmware
from decomp.tools.ninja_artifacts import read_result
from decomp.tools.ninja_graph import Graph, NinjaWorkspace, PYTHON, write_if_changed
from tools import firmware_registry as registry

ROOT = registry.ROOT
TARGET = "xt20-211"
TOOLS = Path(__file__).resolve().parent
STEPS = TOOLS / "mod_ninja_xpp_steps.py"
RUNTIME = ROOT / "tools/sd_boot/xpp_runtime.py"


@dataclass(frozen=True)
class Request:
    specs: tuple[str | Path, ...]
    region: str | tuple[int, int] | None = None
    mode: str = "image"
    nonce: int | None = None
    target: str = TARGET
    layout_strict: bool = True
    library_root: Path | None = None
    defines: tuple[str, ...] = ()
    # A selection's configurable values, ((owner, ((FM_NAME, value), ...)), ...) as mod.configure takes.
    options: tuple[tuple[str, tuple[tuple[str, int], ...]], ...] = ()
    bare_image: bool = False    # an image build without the target's required_mods (test fixtures)
    # Release and availability consumers can build and report the available subset.
    require_all: bool = False
    # Compile the selected sources of an image build without linking or
    # verifying, for a target whose body has no verified boot event delivery.
    # build() then returns the compiled objects instead of a generation
    # directory.
    compile_only: bool = False
    thumb: bool = False
    arm_size_policy: bool = False
    device_selector: int | None = None
    stock_card: Path | None = None
    # Emulator-only runtime hook profile name from the target's runtime.hook_profiles.
    hook_profile: str | None = None


@dataclass(frozen=True)
class SourceUnit:
    owner: str
    spec_file: Path
    sources: tuple[tuple[str, Path], ...]
    includes: tuple[Path, ...]
    libraries: tuple[str, ...]
    compile_flags: tuple[str, ...] = ()
    arm_fast_path: bool = False
    arm_o2: bool = False
    cold_text_sources: tuple[str, ...] = ()
    data_text_sources: tuple[str, ...] = ()


@dataclass(frozen=True)
class Compilation:
    source: str
    relative: str
    argv: tuple[str, ...]
    output_name: str


@dataclass(frozen=True)
class ObjectInputs:
    owner: str
    object: str
    facts: str
    relative: str = ""


@dataclass(frozen=True)
class CompileCommand:
    """One source's compiler invocation, before its output arguments."""

    source: Path
    cwd: Path
    argv: tuple[str, ...]


@dataclass(frozen=True)
class LinkPlan:
    target: str
    region: str | None
    ld: str
    specs: tuple[str, ...]
    # The libraries of each mod in `specs`: a layered mod's manifest lists none.
    spec_libraries: tuple[tuple[str, ...], ...]
    libraries: tuple[tuple[str, tuple[str, ...]], ...]
    events: tuple[dict, ...]
    flags: tuple[str, ...]
    objects: tuple[ObjectInputs, ...]
    mode: str
    nonce: int | None
    unavailable: tuple[tuple[str, tuple[dict, ...]], ...] = ()
    runtime_archive: str | None = None
    thumb: bool = False
    packages: tuple[dict, ...] = ()
    extension_objects: tuple[ObjectInputs, ...] = ()
    extension_imports: str | None = None
    extension_libraries: tuple[str, ...] = ()
    device_selector: int | None = None
    hook_profile: dict | None = None
    cold_objects: tuple[str, ...] = ()
    data_text_objects: tuple[str, ...] = ()
    menu_declarations: str | None = None    # the asset report whose metadata holds the declared menu tree


def read(path):
    return json.loads(Path(path).read_text())


class UnitsRefused(ValueError):
    """Mods or libraries (`lib-NAME`) the target refuses, all found in one pass: {owner: message}.
    `kind` is the availability reason kind: "compile" for sources that do not compile for the
    target, "resource" for asset generators without evidence for it."""

    def __init__(self, kind, owners):
        self.kind, self.owners = kind, dict(owners)
        super().__init__("; ".join(f"{owner}: {message}" for owner, message in self.owners.items()))


def compile_refusals(output, objects):
    """{owner: first compiler error} for the compile edges a keep-going Ninja run reports as
    FAILED. Every output of one compilation (its object, facts and stock-word header) shares
    the object's directory."""
    owners = {str(Path(item.object).parent) + os.sep: item.owner for item in objects}
    refused, current = {}, None
    for line in output.splitlines():
        if line.startswith("FAILED:"):
            current = next((owner for directory, owner in owners.items() if directory in line), None)
            if current is not None:
                refused.setdefault(current, None)
        elif current is not None:
            # The compiler's own error line wins over its step wrapper's summary.
            if ("error:" in line or "Error: " in line) and (
                    refused[current] is None or refused[current].startswith("XPP Ninja ")):
                refused[current] = line.strip()
            elif refused[current] is None and line.startswith("XPP Ninja "):
                refused[current] = line.strip()
    return {owner: message or "does not compile for the target" for owner, message in refused.items()}


def declaration_refusals(output, units):
    """{owner: message} for what the declaration step (lib/actions/generate.py) finds that the target
    has no part for: a declared row beside a stock row it lacks, named as SOURCE:LINE: MESSAGE, or
    artwork for an action whose source declares nothing there. Such a source does not compile for
    the target either, but the step runs before the compiler."""
    directories = sorted(((str(unit.spec_file.parent.resolve()) + os.sep, unit.owner) for unit in units),
                         key=lambda item: len(item[0]), reverse=True)
    refused = {}
    for source, message in re.findall(
            r"^(?:menu declarations: )?(\S+):\d+: (.+ is missing required stock occurrence \S+)$", output, re.M):
        owner = next((owner for directory, owner in directories if source.startswith(directory)), None)
        if owner is not None:
            refused.setdefault(owner, message)
    for action in re.findall(r"^action artwork: orphan action artwork: (\S+)$", output, re.M):
        for unit in units:
            manifest = unit.spec_file.parent / "assets.json"
            names = read(manifest) if manifest.is_file() else {}
            if any(name.split(".")[0] == action for kind in ("actions", "icons") for name in names.get(kind) or ()):
                refused.setdefault(unit.owner, f"action {action} is not declared for the target")
    return refused


def describe(value):
    return json.dumps(value, sort_keys=True, separators=(",", ":")) + "\n"


def identity(value):
    return sha256(describe(value).encode()).hexdigest()[:24]


def configured_defines(mod, meta, owner, options):
    """The owner's compile defines with the selection's configurable values laid over their defaults.
    Each value must be one the owner's manifest declares."""
    defines = mod.defines(meta, owner)
    declared = mod.configurable(meta, owner)
    for name, value in dict(options).get(owner, ()):
        if name not in declared or type(value) is not int or value not in declared[name]["values"]:
            raise mod.ModError(f"{owner}: {name}={value!r} is not a declared configurable value")
        defines[name] = value
    return defines


def define_flags(defines):
    """Convert validated macro names into separate compile arguments."""
    if (not isinstance(defines, (tuple, list)) or
            any(not isinstance(name, str) or not re.fullmatch(r"[A-Z][A-Z0-9_]*", name)
                for name in defines) or len(set(defines)) != len(defines)):
        raise ValueError("XPP compiler defines must be unique uppercase macro names")
    return tuple(f"-D{name}" for name in defines)


def card_target_flags(target, *, runtime):
    """Keep target-defined card options out of runtime builds."""
    if runtime:
        return ()
    options = target.get("card_compile_options", [])
    if options not in ([], ["-Os"]):
        raise ValueError("card_compile_options supports only the -Os size option")
    return (*define_flags(target.get("card_compile_defines", ())), *options)


def write(path, value):
    write_if_changed(path, describe(value))


def edge(graph, step, output, *arguments, inputs=(), implicit=(), order=(), extra=(), depfile=None):
    command = shlex.join([str(PYTHON), "-m", "decomp.tools.mod_ninja_xpp_steps", step,
                          str(output), *map(str, arguments)])
    variables = {"action": command}
    rule = "xpp_image"
    if depfile is not None:
        rule = "xpp_compile"
        variables["compile_depfile"] = str(depfile)
    graph.edge([output], rule, inputs,
               implicit=[STEPS, PYTHON, TOOLS / "mod_ninja_xpp.py", TOOLS / "mod_sd_card_a7.py",
                         TOOLS / "ninja_graph.py", *implicit],
               order=order, implicit_outputs=extra, variables=variables)


def action_graph():
    graph = Graph(ROOT)
    graph.rule("xpp_image", "$action", audit=True)
    graph.rule("xpp_compile", "$action", depfile="$compile_depfile", audit=True)
    return graph


def update(run, *targets, jobs=None, keep_going=False):
    """Keep complete compiler diagnostics for callers that classify refusals."""
    try:
        result = run.build(*targets, jobs=jobs, capture_output=True, keep_going=keep_going)
    except subprocess.CalledProcessError as error:
        if error.stdout:
            print(error.stdout, end="")
        raise
    if result.stdout:
        print(result.stdout, end="")
    return result


def include_names(roots):
    names = set()
    for root in roots:
        for parent, directories, files in os.walk(root):
            directories[:] = [d for d in directories if d not in {"out", "gen", "tests", ".git", "__pycache__"}]
            names.update(str(path) for name in files if (path := Path(parent) / name).suffix in (".h", ".inc", ".def"))
    return sorted(names)


def unit_compilations(sources, flags, compiler, start):
    """The exact compile command of each source in one unit, numbered from `start`."""
    return tuple(
        Compilation(str(source), relative,
                    (str(compiler), *flags,
                     *(("-marm",) if "-DXPP_THUMB_MODS=1" in flags and source.suffix == ".S" else ())),
                    f"{start + offset}-{source.stem}.o")
        for offset, (relative, source) in enumerate(sources))


def compilations(units, compiler):
    """The exact compile command of every source in these units."""
    commands, start = [], 0
    for _owner, sources, flags, _earlier, _prerequisites, _order in units:
        unit = unit_compilations(sources, flags, compiler, start)
        commands.extend(unit)
        start += len(unit)
    return tuple(commands)


def compile_argv(compilation, stock_words=None):
    """The compiler arguments `compile_source` runs for one compilation."""
    words = () if stock_words is None else ("-include", str(stock_words))
    return (*compilation.argv, *words)


def compile_units(run, shared, compiler, verified_tools, units, stock=None, *, cache=None):
    """Register the compile edges of the units. With `stock` (image, target, and optional
    stock-address file), each source first gets its stock-word header: the words its FM_STOCK_WORD uses
    name in the target's own image, found by preprocessing that source."""
    from decomp.tools import mod_ninja

    cache_args = (cache,) if cache is not None else ()
    objects = []
    inventories = {}
    start = 0
    for owner, sources, flags, earlier, prerequisites, order in units:
        if earlier not in inventories:
            inventory = shared / "include-names" / (identity(list(map(str, earlier))) + ".json")
            write(inventory, include_names(earlier))
            inventories[earlier] = inventory
        for compilation in unit_compilations(sources, flags, compiler, start):
            start += 1
            source = Path(compilation.source)
            # GNU as records the output basename as STT_FILE for .S units.
            # Keep the qualified compiler's ordinal spelling in every profile.
            output_name = compilation.output_name
            key = identity(asdict(compilation))
            obj = shared / "objects" / key / output_name
            facts = obj.with_suffix(".facts.json")
            recipe = obj.with_suffix(".json")
            graph = action_graph()
            words = ()
            if stock is not None and order is not None:
                header = obj.with_name("stock-words.h")
                write(recipe, dict(asdict(compilation), stock_words=str(header), target=str(stock[1])))
                edge(graph, "stock-words", header, recipe, stock[0], inputs=[source, recipe, *stock],
                     implicit=[verified_tools, inventories[earlier], *prerequisites], order=order,
                     depfile=header.with_suffix(".h.d"))
                words = (header,)
            else:
                write(recipe, asdict(compilation))
            edge(graph, "compile", obj, facts, recipe, *cache_args, inputs=[source, recipe],
                 implicit=[verified_tools, inventories[earlier], Path(mod_ninja.__file__), *words, *prerequisites], order=order,
                 extra=[facts, obj.with_suffix(".source-inputs")], depfile=obj.with_suffix(".o.d"))
            run.register(f"xpp-object-{key}", graph)
            objects.append(ObjectInputs(owner, str(obj), str(facts), compilation.relative))
    return tuple(objects)


def prepare_compile_commands(run, shared, compiler, verified_tools, units, stock=None, *, cache=None, jobs=None):
    """Materialize the compile edges' header inputs, without compiling objects."""
    objects = compile_units(run, shared, compiler, verified_tools, units, stock, cache=cache)
    inputs = [path for _owner, _sources, _flags, _roots, prerequisites, order in units
              for path in (*prerequisites, *(order or ()))]
    commands = []
    for compilation, obj in zip(compilations(units, compiler), objects, strict=True):
        directory = Path(obj.object).parent
        recipe = read(Path(obj.object).with_suffix(".json"))
        words = Path(recipe["stock_words"]) if "stock_words" in recipe else None
        if words is not None:
            inputs.append(words)
        commands.append(CompileCommand(Path(compilation.source), directory, compile_argv(compilation, words)))
    if inputs:
        update(run, *dict.fromkeys(inputs), jobs=jobs)
    return tuple(commands)


def include_flags(roots):
    return tuple(arg for path in roots for arg in ("-I", str(path.resolve())))


def include_fallback_flags(roots):
    return tuple(arg for path in roots for arg in ("-idirafter", str(path.resolve())))


def target_header_gen_views(shared, generated):
    """Include roots whose `gen/` names a library's generated target headers.

    A library source includes `gen/<library>_target.generated.h`, while the
    producer writes that file straight into its generated directory. A `gen`
    alias beside the directory gives the checked include spelling the same
    root every other backend exposes."""
    from decomp.tools.build_io import symlink
    views = {}
    for owner, bundle in generated.items():
        root = shared / "target-header-gen" / identity([str(bundle.directory)])
        root.mkdir(parents=True, exist_ok=True)
        symlink(bundle.directory, root / "gen")
        views[owner] = root
    return views


def library_target_headers(run, shared, library_units, target, body):
    """Generate each library's target constants (`gen/<library>_target.generated.h`) with the
    checked producer every other backend uses; return the generated headers and their `gen` views."""
    from decomp.tools import mod_ninja
    generated = {}
    target_fields = {**mod_ninja.boot_patch_target_fields(target), **mod_ninja.flash_target_fields(target)}
    checked = shared / "target-fields.json"
    write(checked, dict(target=target, target_fields=target_fields))
    target_items = [
        dict(name=unit.owner, library=unit.owner.removeprefix("lib-"),
             directory=unit.spec_file.parent, meta=read(unit.spec_file))
        for unit in library_units]
    try:
        mod_ninja_target_headers.register_headers(
            run, shared / "library-targets", target_items, {**target, **target_fields},
            checked, generated, {}, set(), generation=body.section_keys[0])
    except TargetInputError as error:
        raise UnitsRefused("resource", {error.owner: str(error)}) from error
    return generated, target_header_gen_views(shared, generated)


def checked_generated_source_directory(spec_file):
    metadata = read(spec_file)
    relative = metadata.get("generated_source_directory")
    if not relative:
        return None
    directory = (spec_file.parent / relative).resolve()
    if not directory.is_relative_to(spec_file.parent.resolve()) or not directory.is_dir():
        raise ValueError(f"{spec_file.parent.name}: checked generated source directory is unavailable: {directory}")
    return directory


def unit_sources_with_bundle(unit, bundle):
    """Use asset-generated C in place of stale checked copies with same names."""
    if bundle is None:
        return unit.sources
    generated = checked_generated_source_directory(unit.spec_file)
    selected = mod_ninja_assets.replace_generated_sources(
        tuple(source for _, source in unit.sources), generated, bundle.sources)
    selected_checked = set(selected) - set(bundle.sources)
    checked = tuple((name, source) for name, source in unit.sources if source in selected_checked)
    return (*checked, *((f"gen/{path.name}", path) for path in bundle.sources))


def relocated_sources(unit, names):
    """The compiled names of a unit's cold-text or data-text sources.

    A manifest names a checked generated source by its path in the package
    (generated/recipe.c). With an asset bundle the build compiles the bundle's
    copy as gen/recipe.c, so that name counts as well."""
    if not names:
        return frozenset()
    directory = checked_generated_source_directory(unit.spec_file)
    selected = {(unit.spec_file.parent / name).resolve() for name in names}
    return frozenset(names) | {f"gen/{path.name}" for path in selected
                               if directory is not None and path.parent == directory}


def checked_sources(directory, names, *, required=False):
    sources = tuple((name, (directory / name).resolve()) for name in names)
    if required and not sources:
        raise ValueError(f"{directory}: no XPP sources")
    for name, path in sources:
        if path.suffix not in (".c", ".S"):
            raise ValueError(f"Unsupported source {name}")
    return sources


def mod_directory(specifier, mod, body, target_name):
    """Resolve a mod path or bare name. For each of the body's sections in order, the shared mod
    wins when its mod.json has that section; otherwise a generation sub-port of that name that
    lists the target (or no targets) is used."""
    if "/" in str(specifier):
        return Path(specifier).resolve()
    base = mod.MODS / str(specifier)
    shared = mod_package_layout.read_manifest(base / "mod.json", mod.MODS) if (base / "mod.json").is_file() else {}
    for key in body.section_keys:
        if key in shared:
            return base.resolve()
        candidate = base / key
        spec_file = candidate / "mod.json"
        if spec_file.is_file():
            raw = mod_package_layout.read_manifest(spec_file, mod.MODS)
            if "targets" not in raw or target_name in (raw["targets"] or ()):
                return candidate.resolve()
    return base.resolve()


def mod_unit(specifier, mod, body, *, runtime, target_name=TARGET, library_root=None):
    directory = mod_directory(specifier, mod, body, target_name)
    spec_file = directory / "mod.json"
    raw = mod_package_layout.read_manifest(spec_file, mod.MODS)
    layout = not mod_package_layout.selection_keys(raw)
    spec = mod_sd_card_a7.mod_specification(body, dict(raw, name=raw.get("name") or directory.name), target_name)
    units = mod_package_layout.admitted_sources(directory, "arm32", spec)
    spec["sources"] = [source.relative_to(directory).as_posix() for source in units]
    if "libs" not in spec:
        index = mod_package_layout.PublicHeaders(Path(library_root or mod_sd_card_a7.LIBS).resolve())
        spec["libs"] = index.dependencies(directory, units, "arm32")
    if layout:
        spec["include"] = ("include",)
    pinned = pinned_firmware(raw)
    if pinned is not None and pinned != target_name:
        raise ValueError(f"{spec['name']} is written for {pinned} only")
    if runtime and not layout and target_name not in spec.get("targets", ()):
        raise ValueError(f"{spec['name']} does not list {target_name} as a target")
    includes = (directory, *((directory / part).resolve() for part in spec.get("include", ())))
    arm_fast_path = spec.get("arm_fast_path", False)
    if type(arm_fast_path) is not bool:
        raise ValueError(f"{spec['name']}: arm_fast_path must be boolean")
    arm_o2 = spec.get("arm_o2", False)
    if type(arm_o2) is not bool:
        raise ValueError(f"{spec['name']}: arm_o2 must be boolean")
    flags = tuple(shlex.split(spec.get("flags", ""))) if layout else ()
    cold = mod_sd_card_a7.cold_text_sources(spec, spec["sources"], spec["name"])
    data_text = mod_sd_card_a7.data_text_sources(spec, spec["sources"], spec["name"])
    if set(cold) & set(data_text):
        raise ValueError(f"{spec['name']}: a source cannot be both cold text and data text")
    return SourceUnit(spec["name"], spec_file, checked_sources(directory, spec["sources"]),
                      includes, tuple(spec.get("libs", ())), flags, arm_fast_path=arm_fast_path, arm_o2=arm_o2,
                      cold_text_sources=cold, data_text_sources=data_text)


def platform_libraries(body):
    """The libraries every card image of the body links, whatever its mods use."""
    return ("tasks/xp4",) if body.section_keys[0] == "xp4" else ()


def image_library_units(mods, body, target_name=TARGET, *, library_root=None, platform_libs=()):
    """Resolve dependencies in the source and include order of the body's profile."""
    root = Path(library_root or mod_sd_card_a7.LIBS).resolve()
    specs = [dict(libs=unit.libraries) for unit in mods]
    specs.append(dict(libs=platform_libs))
    libraries = mod_sd_card_a7.resolve_libraries(body, specs, target_name, library_root=root)
    units = tuple(SourceUnit("lib-" + name, root / name / "lib.json",
                              checked_sources(root / name, library["sources"]),
                              (root / name, *library["private_includes"],
                               *(path.resolve() for path in library["includes"])),
                              tuple(library["libs"]), tuple(library["compile_flags"]),
                              library["arm_fast_path"], library["arm_o2"], library["cold_text_sources"],
                               library["data_text_sources"])
                    for name, library in libraries.items())
    return units, libraries


def unit_flags(unit, flags):
    own = unit.compile_flags
    if "-mfloat-abi=soft" in flags:
        # A soft-float body links no VFP or NEON instruction (mod_ninja_xpp_steps.py); a unit's FPU
        # options are for the bodies that have them.
        own = tuple(flag for flag in own if not flag.startswith(("-mfloat-abi=", "-mfpu=")))
    if unit.arm_fast_path and "-DXPP_THUMB_MODS=1" in flags:
        # Short calls, unless the body or the unit needs long ones to reach stock code.
        long_calls = "-DXPP_LONG_BRANCHES=1" in flags or "-mlong-calls" in own
        return (*own, "-O2", "-marm", *(() if long_calls else ("-mno-long-calls",)))
    return own


def extension_flags(mod, unit, metadata, flags=""):
    flags = mod.architecture_flags(dict(meta=metadata, flags=flags), "arm32")
    return tuple(arg.replace("modinc/", f"{mod.HEADER.parent}/")
                    .replace(f"src/{unit.owner}/", f"{unit.spec_file.parent}/")
                 for arg in shlex.split(flags))


def extension_source(mod, owner, metadata):
    item = mod_ninja_extension.extension_item(
        dict(name=owner.owner, meta=metadata, directory=owner.spec_file.parent, allow_raw=False))
    unit = replace(owner, sources=tuple((source.relative_to(owner.spec_file.parent).as_posix(), source)
                                       for source in item["sources"]),
                   libraries=tuple(item["libs"]),
                   compile_flags=extension_flags(mod, owner, item["meta"], item["flags"]))
    return item, unit


def library_extension_source(mod, owner, library_root):
    package = owner.owner.removeprefix("lib-")
    meta = read(owner.spec_file)
    item = mod_ninja_extension.library_extension_item(
        dict(name=owner.owner, library=package, meta=meta,
             directory=owner.spec_file.parent, flags=meta.get("flags", ""), allow_raw=False))
    if item is None:
        return None
    deps = mod_package_layout.PublicHeaders(library_root).dependencies(
        owner.spec_file.parent, item["sources"], "arm32")
    item["libs"] = deps
    unit = replace(owner,
                   owner=item["name"],
                   sources=tuple((source.relative_to(owner.spec_file.parent).as_posix(), source)
                                 for source in item["sources"]),
                   libraries=tuple(deps),
                   compile_flags=extension_flags(mod, owner, item["meta"], item["flags"]))
    return item, unit


def extension_library(mod, unit):
    metadata = read(unit.spec_file)
    return replace(unit, compile_flags=(*unit.compile_flags,
                   *extension_flags(mod, unit, metadata, metadata.get("flags", "")), "-mword-relocations"))


def unit_headers(unit, libraries, metadata, exceptions, stock_exceptions=()):
    is_library = unit.owner.startswith("lib-")
    owner = unit.owner.removeprefix("lib-")
    access = mod_package.header_access(dict(name=unit.owner, meta=metadata), exceptions,
                                       stock_exceptions=stock_exceptions)
    if access.legacy:
        names = [owner] if is_library else unit.libraries
        roots = (*unit.includes, *(() if is_library else mod_sd_card_a7.closure(libraries, names)))
        return roots, mod_sd_card_a7.library_closure(libraries, names), access
    directory = unit.spec_file.parent
    if mod_package_layout.selection_keys(metadata):
        # A direct dependency can publish headers from its selected providers.
        visible = list(dict.fromkeys(
            name for direct in unit.libraries
            for name in mod_sd_card_a7.library_closure(libraries, [direct])
            if name == direct or name.startswith(direct + "/")))
    else:
        # Layout packages also need the headers their public includes use.
        visible = mod_sd_card_a7.library_closure(libraries, unit.libraries)
    # Libraries resolve dependencies first. A body's part supplies its own copy of a target
    # header, so its directory precedes the default in the library that links it.
    order = {name: place for place, name in enumerate(libraries)}
    visible = sorted(visible, key=order.__getitem__)
    public = tuple(path for name in visible
                   for path in (libraries[name]["interface"], libraries[name]["directory"] / "include"))
    includes = tuple(dict.fromkeys((directory, *public,
                                    *(path for path in unit.includes if path.is_relative_to(directory)))))
    generated = [owner, *visible] if is_library else visible
    return includes, generated, access


def asset_bundle_mode(unit, body):
    """Return bitmap-only mode for an eligible asset unit, or None when XPP skips its assets."""
    metadata = read(unit.spec_file)
    directory = unit.spec_file.parent
    section = body.section(metadata)
    bitmaps_only = section.get("bitmap_assets", False)
    if type(bitmaps_only) is not bool:
        raise ValueError(f'{unit.owner}: "bitmap_assets" must be boolean')
    if bitmaps_only and not (directory / "assets.json").is_file():
        raise ValueError(f'{unit.owner}: bitmap_assets needs assets.json')
    if unit.owner.startswith("lib-"):
        skip = not bitmaps_only and not section.get("assets", "sources" not in section)
    else:
        skip = "sources" in section and not bitmaps_only and not section.get("asset_generators")
        asset_spec = directory / "assets.json"
        if not bitmaps_only and asset_spec.is_file():
            assets = read(asset_spec)
            # Native XPP menu rows supply their own artwork. A semantic action
            # icon bundle alone belongs to the menu-tree frontend.
            if "icons" in assets or ("actions" in assets and not any(
                    assets.get(key) for key in ("generate", "images", "glyphs", "blobs"))):
                skip = True
    return None if skip else bitmaps_only


def prepare_assets(run, shared, units, mods, target, body, jobs, *, compiler, flags, api_include,
                   target_header, layout_header, libraries, options, library_root=None,
                   unavailable=(), header_exceptions=(), stock_exceptions=()):
    """Run legacy mod commands and shared asset producers as declared edges."""
    _, _, mod = mod_sd_card_a7.toolchain_modules()
    refused = {}
    for unit in mods:
        spec = mod_sd_card_a7.mod_specification(body, dict(read(unit.spec_file), name=unit.owner), target.get('firmware'))
        command = spec.get("assets")
        if command is not None:
            if not (isinstance(command, list) and command and all(isinstance(arg, str) for arg in command)):
                raise ValueError(f'{unit.owner}: "assets" must be a script and its arguments')
            key = identity([str(unit.spec_file), command])
            report = shared / "legacy-assets" / key / "outputs.json"
            recipe = report.with_name("request.json")
            payload = report.with_name("payload.tar")
            write(recipe, dict(directory=str(unit.spec_file.parent), command=command))
            graph = action_graph()
            edge(graph, "legacy-assets", report, payload, recipe,
                 inputs=[recipe, unit.spec_file, unit.spec_file.parent / command[0]],
                 implicit=[Path(mod_ninja_assets.__file__)], extra=[payload],
                 depfile=report.with_suffix(".json.d"))
            run.register(f"xpp-assets-{key}", graph)
            update(run, report, jobs=jobs)
            ready = report.with_name("materialized.json")
            graph = action_graph()
            edge(graph, "legacy-materialize", ready, report, payload,
                 inputs=[report, payload], extra=read(report))
            run.register(f"xpp-assets-materialize-{key}", graph)
            update(run, ready, jobs=jobs)
    context_units = list(units)
    asset_units, bitmap_modes = [], {}
    for unit in units:
        bitmaps_only = asset_bundle_mode(unit, body)
        if bitmaps_only is None:
            continue
        asset_units.append(unit)
        bitmap_modes[unit.owner] = bitmaps_only

    # Asset inputs can pull a producer into the selected source scan even when
    # that library is not a linked dependency of one of the selected mods.
    owners = {unit.owner for unit in asset_units}
    dependency_owners = set()
    for unit in asset_units:
        asset_spec = unit.spec_file.parent / 'assets.json'
        if asset_spec.is_file():
            spec = modassets.read_spec(asset_spec)
            dependency_owners.update(owner for owner, _, _ in
                                     modassets.generated_input_declarations(
                                         spec.get('generate', []), backend='xpp'))
    missing_libraries = sorted(owner.removeprefix('lib-') for owner in dependency_owners - owners
                               if owner.startswith('lib-'))
    if dependency_owners - owners - {f'lib-{name}' for name in missing_libraries}:
        raise ValueError('Generated asset dependency is not a library: ' +
                         ', '.join(sorted(dependency_owners - owners)))
    if missing_libraries:
        extra_units, extra_libraries = image_library_units(
            (SourceUnit('generated-assets', mod_sd_card_a7.DECOMP / 'mods' / 'generated-assets.json',
                        (), (), tuple(missing_libraries)),),
            body, target.get('name'), library_root=library_root)
        context_units.extend(unit for unit in extra_units
                             if unit.owner not in {existing.owner for existing in context_units})
        libraries = {**libraries, **extra_libraries}
        for unit in extra_units:
            if unit.owner in owners:
                continue
            bitmaps_only = asset_bundle_mode(unit, body)
            if bitmaps_only is None:
                continue
            asset_units.append(unit)
            owners.add(unit.owner)
            bitmap_modes[unit.owner] = bitmaps_only

    directories = {unit.owner: unit.spec_file.parent.resolve().relative_to(ROOT).as_posix()
                   for unit in context_units if unit.spec_file.parent.resolve().is_relative_to(ROOT)}
    selection = [unit.owner for unit in context_units if unit.owner in directories]

    def declaration_context(ready):
        sources, ordering = {}, {layout_header}
        for bundle in ready.values():
            ordering.update(bundle.members)
        ordering.update(api_include.glob('*.h'))
        ordering.update((api_include / 'api').glob('*.h'))
        if target_header is not None:
            ordering.add(target_header)

        for unit in context_units:
            metadata = read(unit.spec_file)
            roots, names, access = unit_headers(unit, libraries, metadata, header_exceptions, stock_exceptions)
            roots = [*roots, *(ready['lib-' + name].directory for name in names if 'lib-' + name in ready)]
            own = ready.get(unit.owner)
            if own is not None and not unit.owner.startswith('lib-'):
                roots.append(own.directory)
            fallback = []
            candidates = [unit]
            candidates.extend(next(candidate for candidate in asset_units
                                  if candidate.owner == 'lib-' + name)
                                  for name in names if access.legacy and 'lib-' + name != unit.owner and
                              any(candidate.owner == 'lib-' + name for candidate in asset_units))
            for candidate in candidates:
                path = checked_generated_source_directory(candidate.spec_file)
                if path is not None and path not in fallback:
                    fallback.append(path)
            defines = configured_defines(mod, metadata, unit.owner, options)
            compile_flags = (*flags, *(f'-D{name}={value}' for name, value in sorted(defines.items())),
                             *unit_flags(unit, flags),
                             *include_flags((mod.HEADER.parent,) if access.stock or access.legacy or access.hooks else ()),
                             *include_flags(roots), *include_fallback_flags(fallback))
            if access.stock:
                compile_flags += (*include_flags((mod.DECOMP / 'include', mod.DECOMP / 'app', mod.HEADER.parent,
                                                  api_include, layout_header.parent)), '-include', str(layout_header))
                if target_header is not None:
                    compile_flags += ('-include', str(target_header))
            for _, source in unit.sources:
                if source.suffix == '.c':
                    sources[str(source.resolve())] = [str(compiler), *compile_flags,
                                                      '-DFM_DECLARATIONS_READ', '-E', str(source.resolve())]
        return {'sources': sources, 'menu_profile_mods': sorted(unit.owner for unit in mods)}, sorted(ordering)

    components = [dict(name=unit.owner, directory=unit.spec_file.parent) for unit in asset_units]
    mod_selection = [dict(name=unit.owner, available=True) for unit in mods]
    mod_selection.extend(dict(name=name, available=False) for name, _ in unavailable)
    try:
        bundles = mod_ninja_assets.prepare_asset_bundles(
            run, shared / 'assets', components, target, selection=selection,
            directories=directories, bitmaps_only=bitmap_modes, mod_selection=mod_selection,
            context_builder=declaration_context, jobs=jobs)
    except modassets.TargetAssetError as error:
        owner = str(error).partition(':')[0]
        if owner not in selection:
            owner = next(iter(selection), 'selected assets')
        raise UnitsRefused('resource', {owner: str(error)}) from error
    except modassets.AssetError as error:
        raise ValueError(str(error)) from error
    if refused:
        raise UnitsRefused('resource', refused)
    refused.update({owner: bundle.refusal for owner, bundle in bundles.items() if bundle.refusal})
    if refused:
        raise UnitsRefused('resource', refused)
    return bundles


def _check_link(status):
    if status["kind"] == "undefined":
        raise mod_sd_card_a7.UndefinedSymbols(status["message"], status["names"], status["owners"])
    if status["kind"] != "success":
        raise ValueError(status["message"])


def required_mod_names(target, mode):
    requirements = target.get("required_mods", {})
    if not isinstance(requirements, dict):
        raise ValueError("target required_mods must map build modes to mod names")
    names = requirements.get(mode, [])
    if (not isinstance(names, list) or any(not isinstance(name, str) or not name for name in names)
            or len(set(names)) != len(names)):
        raise ValueError("target required_mods must be a list of unique mod names")
    return tuple(names)


def required_units(target, request, selected, mod, body):
    """The units the target's `required_mods` adds to this build mode, as on the other bodies: always
    built, and not listed twice when the request already names them."""
    present = {unit.owner: unit for unit in selected}
    result = []
    for name in required_mod_names(target, request.mode):
        unit = mod_unit(mod.MODS / name, mod, body, runtime=False, target_name=request.target, library_root=request.library_root)
        if unit.owner != name:
            raise ValueError(f"target required mod {name} must name its canonical mod directory")
        if name in present:
            if present[name].spec_file != unit.spec_file:
                raise ValueError(f"target required mod {name} cannot be replaced by another directory")
        else:
            result.append(unit)
    return tuple(result)


def with_mod_dependencies(request: Request) -> Request:
    """Resolve the shared requires_mods contract before target build selection."""
    from tools.sd_boot.xpp_mods import check_stock_selection

    check_stock_selection(request.target, request.device_selector, request.stock_card)
    if request.device_selector is not None and request.mode != "image":
        raise ValueError("Device-selected XPP stock cards require an image build")
    _, _, mod = mod_sd_card_a7.toolchain_modules()
    body = mod_sd_card_a7.body_for_target(request.target, device_selector=request.device_selector)
    loaded, required, ordered, visiting, visited = {}, {}, [], set(), set()
    for specifier in request.specs:
        unit = mod_unit(specifier, mod, body, runtime=False, target_name=request.target, library_root=request.library_root)
        if unit.owner in loaded:
            raise ValueError("a mod is listed twice: " + unit.owner)
        loaded[unit.owner] = unit
    if not request.bare_image:
        for unit in required_units(mod_sd_card_a7.load_card_target(body, request.target, request.device_selector), request,
                                   tuple(loaded.values()), mod, body):
            loaded[unit.owner] = unit

    def visit(unit):
        if unit.owner in visiting:
            raise ValueError("mod dependency cycle at " + unit.owner)
        if unit.owner in visited:
            return
        visiting.add(unit.owner)
        meta = mod_sd_card_a7.mod_specification(body, read(unit.spec_file), request.target)
        for name in mod.mod_dependencies(meta, unit.owner, request.target):
            if name not in required:
                dependency = mod_unit(name, mod, body, runtime=False, target_name=request.target, library_root=request.library_root)
                # The name is checked against the shared manifest it names: a body's port of
                # that mod (clarity/xpp, named clarity-xpp) carries its own name.
                shared = mod.MODS / name / "mod.json"
                declared = (read(shared).get("name") or name) if shared.is_file() else dependency.owner
                if declared != name:
                    raise ValueError(f"mod {unit.owner}: required mod {name} has a different name")
                required[name] = loaded.setdefault(dependency.owner, dependency)
            visit(required[name])
        visiting.remove(unit.owner)
        visited.add(unit.owner)
        ordered.append(unit.spec_file.parent)

    for unit in tuple(loaded.values()):
        visit(unit)
    return replace(request, specs=tuple(ordered))


def mod_requirements(unit, mod, body, request, meta):
    """A unit's requires_mods as the owners of the units that satisfy them.

    A requirement names the shared mod while the body's port of it carries its own name
    (a mod that requires clarity is met on the X-T20 by clarity-xpp), so the
    dependency graph the selection is pruned by is kept in owner names."""
    return tuple(
        mod_unit(name, mod, body, runtime=False, target_name=request.target,
                 library_root=request.library_root).owner
        for name in mod.mod_dependencies(meta, unit.owner, request.target))


def without_unavailable_dependencies(remaining, blocked, dependencies, roots):
    """Refuse dependent consumers and keep only surviving roots and their dependencies."""
    changed = True
    while changed:
        changed = False
        for name, _ in remaining:
            if name in blocked:
                continue
            missing = [dependency for dependency in dependencies[name] if dependency in blocked]
            if missing:
                blocked[name] = [dict(kind="dependency", owner=dependency,
                                     message=f"Required mod {dependency} is unavailable")
                                 for dependency in missing]
                changed = True
    active = {name for name, _ in remaining if name not in blocked}
    needed = set()

    def retain(name):
        if name not in active or name in needed:
            return
        needed.add(name)
        for dependency in dependencies[name]:
            retain(dependency)

    for name in roots:
        retain(name)
    return [(name, specifier) for name, specifier in remaining if name in needed]


# Data text runs on any stack alignment, where a VFP or NEON access can fault. The compiler may use
# those registers for any zeroed or copied struct, so the build forbids them instead of each source.
# The soft ABI passes floats as softfp does, so these objects link with the rest of the image. GCC 13
# stops with "unrecognizable insn" on a stored float under -mgeneral-regs-only.
DATA_TEXT_FLAG = "-mfloat-abi=soft"
# The data region can lie past a direct branch's 32 MiB from the stock code it calls. Thumb images
# compile every call long already.
LONG_CALLS_FLAG = "-mlong-calls"


def selection_units(selected_units, library_units, libraries, bundles, *, api, include, flags, header, target_header,
                    options, runtime_profile, nonce, runtime, mod, xpp_runtime, generated=None, gen_views=None,
                    arm_size_policy=False, header_exceptions=(), stock_exceptions=()):
    """The compile units of one card target selection.

    The build registers one compile edge per source from these units and
    `compile_commands` reports the same commands without building, so both
    read one definition of the flags, defines and include roots.
    """
    generated = generated or {}
    gen_views = gen_views or {}

    def generated_includes(names):
        return [bundles["lib-" + name].directory for name in names if "lib-" + name in bundles]

    def target_header_roots(names):
        owners = ["lib-" + name for name in names]
        return [path for owner in owners if owner in generated
                for path in (generated[owner].directory, *((gen_views[owner],) if owner in gen_views else ()))]

    def target_header_inputs(names):
        owners = ["lib-" + name for name in names]
        return tuple(path for owner in owners if owner in generated
                     for path in (*generated[owner].sources, *generated[owner].headers))

    units = []
    if runtime_profile is not None:
        stub, init = runtime_profile["source"], mod.INIT_SOURCE
        finis_capacity = f"-DX70MOD_FINIS_CAPACITY={runtime_profile['finis_capacity']}"
        units.extend([
            (xpp_runtime.RUNTIME_MOD, [(stub.name, stub)],
             (*flags, f"-DLEASE_NONCE=0x{nonce:08x}", f"-DX70MOD_WORDS_CAPACITY={runtime_profile['words_capacity']}",
              finis_capacity, *include_flags((mod.HEADER.parent, stub.parent))), (stub.parent,), (), ()),
            (xpp_runtime.INIT_MOD, [(init.name, init)],
             (*flags, finis_capacity, "-DX70MOD_TEARDOWN=1", f"-DX70MOD_INIT_STACK_SIZE={runtime_profile['init_stack_size']:#x}",
              *include_flags((mod.HEADER.parent, init.parent))), (init.parent,), (), ()),
        ])
    for unit in selected_units:
        is_library = unit.owner.startswith("lib-")
        metadata = read(unit.spec_file)
        roots, names, access = unit_headers(unit, libraries, metadata, header_exceptions, stock_exceptions)
        fallback_roots = []
        if not runtime:
            fallback_units = [unit]
            fallback_units.extend(
                next(candidate for candidate in library_units
                     if candidate.owner == "lib-" + name)
                for name in names if access.legacy and "lib-" + name != unit.owner)
            for candidate in fallback_units:
                fallback = checked_generated_source_directory(candidate.spec_file)
                if fallback is not None and fallback not in fallback_roots:
                    fallback_roots.append(fallback)
        bundle = bundles.get(unit.owner)
        sources = unit_sources_with_bundle(unit, bundle)
        target_roots = target_header_roots(names)
        if not runtime:
            roots = (*roots, *generated_includes(names), *target_roots,
                     *((bundle.directory,) if bundle and not is_library else ()))
        defines = configured_defines(mod, metadata, unit.owner, options)
        compile_flags = (*flags, *(f"-D{name}={spec}" for name, spec in sorted(defines.items())),
                         *unit_flags(unit, flags),
                         *include_flags((mod.HEADER.parent,) if access.stock or access.legacy or access.hooks else ()),
                         *include_flags(roots),
                         *include_fallback_flags(fallback_roots))
        prerequisites = tuple(path for value in bundles.values() if value.directory in roots
                              for path in value.members)
        prerequisites += target_header_inputs(names)
        # Generated target headers are explicit inputs. Scanning their output
        # directories too would change the header inventory after the first
        # build and invalidate every object that uses the target.
        inventory_roots = tuple(root for root in (*roots, *fallback_roots) if root not in target_roots)
        if not runtime and access.stock:
            compile_flags += (*include_flags((*stock_facts.include_roots(), mod.HEADER.parent,
                                              include, header.parent)), "-include", str(header))
            prerequisites += (header,)
            if target_header is not None:
                compile_flags += ("-include", str(target_header))
                prerequisites += (target_header,)
        thumb = "-DXPP_THUMB_MODS=1" in flags
        optimization = "-O2" if unit.arm_fast_path or (unit.arm_o2 and not thumb) else "-Os"
        data_text_names = relocated_sources(unit, unit.data_text_sources)
        # Consecutive runs keep every object's place in the link order.
        groups = groupby(sources, key=lambda source: (arm_size_policy and source[1].suffix == ".c",
                                                      source[0] in data_text_names))
        for (is_c, data_text), group in groups:
            source_flags = (*compile_flags, optimization) if is_c else compile_flags
            if data_text:
                source_flags += (DATA_TEXT_FLAG,)
                if LONG_CALLS_FLAG not in source_flags:
                    source_flags += (LONG_CALLS_FLAG,)
            if arm_size_policy and thumb and not is_c:
                source_flags += ("-marm",)
            units.append((unit.owner, tuple(group), source_flags, inventory_roots,
                          prerequisites, (() if runtime else api) if access.stock else None))
    return units


def build(request: Request, *, root: Path | None = None,
          jobs: int | None = None) -> Path | tuple[ObjectInputs, ...]:
    """Build the requested selection and return its immutable generation.

    With compile_only an image build skips the link and verification, so the
    call returns the compiled objects instead of a generation.

    An image build leaves out each mod the target refuses, as the ARM32 availability path does, and
    records it as unavailable with its reasons: a library with no selection for the target, layout
    fields without reviewed evidence for it, an asset refusal of the mod or a library it uses, a menu
    row or action the target has no place for,
    sources of either that do not compile for the target, or stock and library symbols the target
    does not define. The rest is built again without it. With require_all, those reasons fail the
    build. Runtime builds are explicit selections and fail on the first refusal."""
    if request.compile_only and request.mode != "image":
        raise ValueError("XPP compile_only is supported for image mode only")
    explicit = request.specs
    request = with_mod_dependencies(request)
    if request.mode != "image":
        return _build_selection(request, (), root=root, jobs=jobs)
    _, _, mod = mod_sd_card_a7.toolchain_modules()
    body = mod_sd_card_a7.body_for_target(request.target, device_selector=request.device_selector)
    library_root = Path(request.library_root or mod_sd_card_a7.LIBS).resolve()
    mandatory = (set() if request.bare_image else
                 set(required_mod_names(
                     mod_sd_card_a7.load_card_target(body, request.target, request.device_selector), request.mode)))
    roots = mandatory | {mod_unit(specifier, mod, body, runtime=False, target_name=request.target,
                                 library_root=request.library_root).owner
                         for specifier in explicit}
    blocked, closures, dependencies, remaining, first = {}, {}, {}, [], None
    for specifier in request.specs:
        unit = mod_unit(specifier, mod, body, runtime=False, target_name=request.target, library_root=request.library_root)
        meta = mod_sd_card_a7.mod_specification(body, read(unit.spec_file), request.target)
        dependencies[unit.owner] = mod_requirements(unit, mod, body, request, meta)
        ported = mod.target_incompatibilities(dict(name=unit.owner, meta=json.loads(unit.spec_file.read_bytes())),
                                              request.target)
        if ported:
            blocked[unit.owner] = ported
            continue
        try:
            names = (*unit.libraries, *(meta.get("extension") or {}).get("libs", ()))
            libraries = mod_sd_card_a7.resolve_libraries(
                body, [dict(libs=names)], request.target, library_root=library_root)
            closures[unit.owner] = set(libraries)
            mod_sd_card_a7.require_providers(libraries, names, [path for _, path in unit.sources],
                                             request.target)
        except mod_sd_card_a7.LibraryTargetBlocked as error:
            blocked[unit.owner] = [dict(kind="resource", owner="lib-" + error.library, message=str(error))]
            first = first or error
            continue
        remaining.append((unit.owner, specifier))
    remaining = without_unavailable_dependencies(remaining, blocked, dependencies, roots)
    if not remaining and first is not None:
        raise first
    while True:
        if request.require_all and blocked:
            raise ModError("Required mod unavailable: " + "; ".join(
                f"{name}: {reason['message']}" for name, reasons in blocked.items() for reason in reasons))
        if missing := sorted(mandatory.intersection(blocked)):
            raise ValueError("Required target mods are unavailable: " + "; ".join(
                f"{name}: {reason['message']}" for name in missing for reason in blocked[name]))
        unavailable = tuple((name, tuple(reasons)) for name, reasons in blocked.items())
        try:
            return _build_selection(replace(request, specs=tuple(specifier for _, specifier in remaining)),
                                    unavailable, root=root, jobs=jobs,
                                    compile_only=request.compile_only)
        except mod_sd_card_a7.LibraryTargetBlocked as error:
            reasons = {name: [dict(kind="resource", owner=error.library if name == error.library
                                   else "lib-" + error.library, message=str(error))]
                       for name in _users(error.library, remaining, closures)}
            refused = error
        except UnitsRefused as error:
            reasons = {}
            for owner, message in error.owners.items():
                library = owner.startswith("lib-")
                for name in _users(owner.removeprefix("lib-"), remaining, closures, library=library):
                    reasons.setdefault(name, []).append(dict(kind=error.kind, owner=owner, message=message))
            refused = error
        except mod_sd_card_a7.LayoutBlocked as error:
            reasons = {}
            for name, _ in remaining:
                messages = [message for message in error.messages if message.startswith(name + ": ")]
                if messages:
                    reasons[name] = [dict(kind="layout", message=message) for message in messages]
            refused = error
        except mod_sd_card_a7.UndefinedSymbols as error:
            reasons = {}
            for symbol in error.names:
                owners = error.owners.get(symbol, ())
                for owner in [owners] if isinstance(owners, str) else owners:
                    library = owner.startswith("lib-")
                    for name in _users(owner.removeprefix("lib-"), remaining, closures, library=library):
                        reasons.setdefault(name, []).append(dict(
                            kind="symbol", owner=owner, symbol=symbol,
                            message="Stock or library symbol unavailable: " + symbol))
            refused = error
        if not reasons:
            raise refused
        blocked.update(reasons)
        remaining = without_unavailable_dependencies(remaining, blocked, dependencies, roots)
        if not remaining and not request.require_all:
            raise refused   # with require_all the loop reports the refused mods instead


def _users(owner, remaining, closures, *, library=None):
    """The remaining mods a refusal of `owner` (a mod name, or a library name) leaves out."""
    names = {name for name, _ in remaining}
    if library is not True and owner in names:
        return {owner}
    if library is False:
        return set()
    return {name for name in names if owner in closures[name]}


def compile_commands(request: Request, *, root: Path | None = None, jobs: int | None = None):
    """The exact compiler invocation of every source this request compiles.

    Shares `selection_units` with the build, so the flags, defines and include
    roots cannot drift. Prepare only the same generated headers (including
    per-source stock words), without compiling objects or linking an image.
    """
    return _build_selection(with_mod_dependencies(request), (), root=root, jobs=jobs,
                            commands_only=True)


def _build_selection(request: Request, unavailable, *, root: Path | None = None,
                     jobs: int | None = None, commands_only: bool = False,
                     compile_only: bool = False) -> Path | tuple[CompileCommand, ...] | tuple[ObjectInputs, ...]:
    from tools.build_guard import image_requested_by_test

    if not (commands_only or compile_only):
        image_requested_by_test()
    diagnostic_flags = define_flags(request.defines)
    if diagnostic_flags and request.mode != "image":
        raise ValueError("XPP compiler defines are supported for release card images only")
    from fujimod import _native
    from tools.sd_boot import xpp_runtime

    if request.mode not in ("image", "runtime"):
        raise ValueError(f"Unknown XPP Ninja mode: {request.mode}")
    runtime = request.mode == "runtime"
    if runtime and request.region is not None:
        raise ValueError("XPP Ninja runtime uses the checked offline link profile")
    if not runtime and request.nonce is not None:
        raise ValueError("XPP Ninja nonce applies to runtime builds only")
    build_cpu, build_toolchain, mod = mod_sd_card_a7.toolchain_modules()
    body = mod_sd_card_a7.body_for_target(request.target, device_selector=request.device_selector)
    if runtime and body is not mod_xpp.BODY:
        raise ValueError(f"{body.label} has no runtime build")
    mods = tuple(mod_unit(specifier, mod, body, runtime=runtime, target_name=request.target, library_root=request.library_root) for specifier in request.specs)
    target = mod_sd_card_a7.load_card_target(body, request.target, request.device_selector)
    chosen = None if runtime else mod_sd_card_a7.card_region(target, request.region)
    if chosen is not None and "compile_defines" in chosen:
        target = dict(target, card_compile_defines=chosen["compile_defines"])
    selected_hook_profile = None
    if request.hook_profile is not None:
        if not runtime:
            raise ValueError("A hook profile applies to runtime builds only")
        from tools.runtime_install.xpp_hook import HookProfile
        selected_hook_profile = HookProfile.from_target(target, request.hook_profile)
    if request.arm_size_policy and (runtime or not mod_sd_card_a7.release_arm_size_policy(target)):
        raise ValueError("The target does not declare the ARM size policy for this image build")
    target_flags = card_target_flags(target, runtime=runtime)
    platform_libs = tuple(target.get("thumb_image_libs", ())) if request.thumb and not runtime else ()
    if not runtime:
        platform_libs += platform_libraries(body)
    library_units, libraries = image_library_units(
        mods, body, request.target, library_root=request.library_root, platform_libs=platform_libs)
    specs = [mod_sd_card_a7.mod_specification(body, dict(read(unit.spec_file), name=unit.owner), request.target)
             for unit in mods]
    extension_units = [extension_source(mod, unit, spec) for unit, spec in zip(mods, specs)
                       if "extension" in spec]
    lib_root = request.library_root or mod_sd_card_a7.LIBS
    for lib_unit in library_units:
        if (lib_ext := library_extension_source(mod, lib_unit, lib_root)) is not None:
            extension_units.append(lib_ext)
    if extension_units and (runtime or not chosen.get("extension_bytes") or "extension" not in libraries):
        raise ModError("Loadable extensions require an executable card reservation and the resident loader")
    if any(item["safe"] for item, _ in extension_units):
        raise ModError("Safe extensions require a target with a supported user-mode aperture")
    if len({item["extension"] for item, _ in extension_units}) != len(extension_units):
        raise ModError("An extension is selected more than once")
    all_library_units, all_libraries = ((library_units, libraries) if not extension_units else
        image_library_units((*mods, *(unit for _, unit in extension_units)), body, request.target,
                            library_root=request.library_root, platform_libs=platform_libs))
    selected_units = (*library_units, *mods)
    if len({unit.owner for unit in selected_units}) != len(selected_units):
        raise ValueError("An XPP Ninja mod or library owner is listed twice")
    if runtime and any(unit.owner in (xpp_runtime.RUNTIME_MOD, xpp_runtime.INIT_MOD) for unit in selected_units):
        raise ValueError("Reserved XPP runtime unit")
    target_file = mod_sd_card_a7.target_path(request.target, request.device_selector)
    address_path = mod_stock_package.address_path(ROOT, target)
    address_inputs = () if address_path is None else (address_path, Path(mod_stock_package.__file__))
    wiring_file = mod_library_dependencies.wiring_path(mod.MODS, target)
    target_header = None if runtime else mod_sd_card_a7.target_header(target)
    runtime_profile = xpp_runtime.runtime_profile(target, request.target) if runtime else None
    nonce = request.nonce
    if runtime_profile is not None:
        if nonce is None:
            nonce = mod.default_nonce(sorted(unit.owner for unit in mods), runtime_profile["address"])
        if type(nonce) is not int or not 0 < nonce <= 0xffffffff:
            raise ValueError("runtime mode: the lease nonce must be a nonzero 32-bit integer")
    firmware = registry.load(target["firmware"])
    cpu = (mod_xpp.mod_cpu(build_cpu, firmware, target=target) if request.device_selector is not None
           else body.cpu(build_cpu, firmware))
    from decomp.tools.ninja_toolchain import ensure_compiler
    ensure_compiler(cpu.toolchain, ROOT)
    toolchain = build_toolchain.resolve(cpu.toolchain, ROOT, None)
    pins_file = (build_toolchain._arm_gnu().pins_file(ROOT) if cpu.toolchain == "arm-gnu-13.2-armv7a"
                 else toolchain.root / "installed.json")
    if not pins_file.is_file():
        raise ValueError(f"The pinned toolchain is unavailable: {pins_file}; {toolchain.setup}")
    tool_files = tuple(toolchain.root / filename for filename in sorted(read(pins_file)))
    if missing := next((path for path in tool_files if not path.is_file()), None):
        raise ValueError(f"The pinned toolchain is unavailable: {missing}; {toolchain.setup}")
    runtime_flags = ("-mword-relocations",)
    if selected_hook_profile is not None:
        runtime_flags += (f"-DFM_STOCK_WORD_{selected_hook_profile.symbol}="
                          f"0x{selected_hook_profile.old:08x}",)
    flags = (*mod_sd_card_a7.compile_flags(cpu),
             *mod.settings_layout_flags({unit.owner for unit in all_library_units}),
             *(runtime_flags if runtime else (mod_sd_card_a7.CARD_TARGET_DEFINE, body.target_define)),
             *(() if runtime else mod_sd_card_a7.branch_reach_flags(target)),
             *dict.fromkeys((*target_flags, *diagnostic_flags)))
    if request.thumb:
        if runtime or body not in (mod_xpp.BODY, mod_xp4.BODY):
            raise ValueError("Thumb is available for X-Processor Pro and X-Processor 4 image builds")
        # Inline assembly written for ARM state may use conditional instructions;
        # the assembler adds the IT blocks Thumb-2 needs.
        flags += ("-DXPP_THUMB_MODS=1", "-Os", "-mthumb", "-Wa,-mimplicit-it=always")
        if "-mlong-calls" not in flags:
            flags += ("-mlong-calls",)
    profile_inputs = [request.target, str(ROOT), str(toolchain.root), flags]
    if request.arm_size_policy:
        profile_inputs.append("arm-size-policy")
    if request.device_selector is not None:
        profile_inputs.append(request.device_selector)
    if request.hook_profile is not None:
        profile_inputs.append(("hook-profile", request.hook_profile))
    profile = identity(profile_inputs)
    scratch = (Path(root) if root is not None else mod.build.build_root()).resolve()
    workspace = NinjaWorkspace(scratch / "ninja" / "xpp" / profile, build_root=scratch)
    shared = workspace.directory / "shared"
    defines = None if runtime else mod_sd_card_a7.target_defines_header(target)
    if defines is not None:
        if target_header is not None:
            raise ValueError(f"{request.target}: a target names a header or carries generated defines, not both")
        target_header = shared / "include/target_defines.generated.h"
        target_header.parent.mkdir(parents=True, exist_ok=True)
        write_if_changed(target_header, defines)
    region_name = chosen["name"] if chosen is not None else None
    directories = [str(unit.spec_file.parent) for unit in mods]
    name = identity([directories, region_name, nonce, str(request.library_root or mod_sd_card_a7.LIBS),
                     [[owner, [list(value) for value in values]] for owner, values in request.options],
                     request.hook_profile])
    work = workspace.directory / "requests" / name
    header = None
    include = api = None
    if not runtime:
        from decomp.tools.build_graph import global_api
        include = global_api("app", ninja=workspace.ninja, jobs=jobs)
        api = (include / "api.h", *sorted((include / "api").glob("*.h")))
    with workspace.locked() as run:
        header_exceptions = mod_package.read_exceptions(mod.MODS, mod_package.HEADERS)
        stock_exceptions = mod_package.read_exceptions(mod.MODS, mod_package.CARD_HEADERS)
        graph = action_graph()
        verified_tools = shared / "toolchain.json"
        edge(graph, "toolchain", verified_tools, cpu.toolchain, pins_file, toolchain.root,
             inputs=[pins_file, *tool_files],
             implicit=[ROOT / "toolchains/arm_gnu.py", TOOLS / "build_toolchain.py"])
        if not runtime:
            header = shared / "include/x70mod_target.h"
            layout = header.with_name("layout.json")
            edge(graph, "trace", header, "header", target_file, inputs=[target_file],
                 implicit=[TOOLS / "mod_layout.py", Path(mod_ninja_assets.__file__)], extra=[layout],
                 depfile=header.with_suffix(".h.d"))
            stock = shared / "stock" / f"{request.target}.bin"
            stock_args, stock_inputs = [], [registry.source_path(firmware)]
            if request.device_selector is not None:
                from emulator.viewer.xe3_132 import startup

                stock_args.append(request.device_selector)
                if request.stock_card is None:
                    stock_inputs.extend((startup.HELPER, startup.HELPER_LAYOUT))
                else:
                    card_directory = Path(request.stock_card).resolve()
                    stock_args.append(card_directory)
                    stock_inputs.extend((card_directory / "ffsys.bin", card_directory / "ffboot.bin"))
                stock_inputs.extend((stock_facts.firmware_file(firmware, "update-load-map.json"),
                                     ROOT / "emulator/viewer/xe3_132/startup.py", ROOT / "tools/firmware_bytes.py"))
            edge(graph, "stock-image", stock, request.target, *stock_args,
                 inputs=stock_inputs,
                 implicit=[ROOT / "tools/firmware_registry.py", ROOT / "tools/sd_boot/image.py",
                           Path(body.card().__file__), firmware["_dir"] / "firmware.json",
                           Path(_native.__file__), target_file])
        run.register("xpp-target", graph)
        bundles, generated, gen_views = {}, {}, {}
        if not runtime:
            update(run, header, stock, jobs=jobs)
            from decomp.tools import mod_layout
            required, errors = mod_layout.requirements([dict(name=spec["name"], meta=spec) for spec in specs], read(layout)["fields"])
            if errors and request.layout_strict:
                raise mod_sd_card_a7.LayoutBlocked(errors, required)
            try:
                bundles = prepare_assets(
                    run, shared, (*all_library_units, *mods), mods, target, body, jobs, compiler=toolchain.cc,
                    flags=flags, api_include=include, target_header=target_header,
                    layout_header=header, libraries=all_libraries, options=request.options,
                    unavailable=unavailable, library_root=request.library_root,
                    header_exceptions=header_exceptions, stock_exceptions=stock_exceptions)
            except subprocess.CalledProcessError as error:
                refused = declaration_refusals(error.stdout or "", (*all_library_units, *mods))
                if not refused:
                    raise
                raise UnitsRefused("resource", refused) from error
            generated, gen_views = library_target_headers(run, shared, all_library_units, target, body)

        units = selection_units(
            selected_units, library_units, libraries, bundles,
            api=api if not runtime else (), include=include, flags=flags, header=header,
            target_header=target_header, options=request.options,
            runtime_profile=runtime_profile, nonce=nonce, runtime=runtime,
            mod=mod, xpp_runtime=xpp_runtime, generated=generated, gen_views=gen_views,
            arm_size_policy=request.arm_size_policy, header_exceptions=header_exceptions,
            stock_exceptions=stock_exceptions)
        extension_compiles = []
        # The resident Thumb veneer table covers only resident functions. An
        # extension can publish callbacks to stock, so its code uses ARM state.
        extension_target_flags = tuple(flag for flag in flags if flag not in ("-DXPP_THUMB_MODS=1", "-mthumb"))
        for item, unit in extension_units:
            dependencies = set(mod_sd_card_a7.library_closure(all_libraries, unit.libraries))
            local = [extension_library(mod, lib)
                     for lib in all_library_units
                     if lib.owner.removeprefix("lib-") in dependencies - libraries.keys()]
            extension_compiles.append((item, selection_units(
                (*local, unit), all_library_units, all_libraries, bundles,
                api=api, include=include, flags=extension_target_flags, header=header, target_header=target_header,
                options=request.options, runtime_profile=None, nonce=None, runtime=False,
                mod=mod, xpp_runtime=xpp_runtime, generated=generated, gen_views=gen_views,
                arm_size_policy=request.arm_size_policy, header_exceptions=header_exceptions,
                stock_exceptions=stock_exceptions)))
        from decomp.tools import mod_ninja

        cache = mod_ninja.object_cache_directory(run)
        stock_sources = None if runtime else (stock, target_file, *address_inputs)
        if commands_only:
            compile_selection = (*units, *(entry for _, group in extension_compiles for entry in group))
            return prepare_compile_commands(run, shared, toolchain.cc, verified_tools, compile_selection,
                                            stock_sources, cache=cache, jobs=jobs)
        objects = compile_units(run, shared, toolchain.cc, verified_tools, units, stock_sources, cache=cache)
        extension_items, extension_paths, extension_objects = [], {}, []
        for item, group in extension_compiles:
            compiled = compile_units(run, shared, toolchain.cc, verified_tools, group, stock_sources, cache=cache)
            extension_items.append(item)
            extension_paths[item["extension"]] = tuple(Path(obj.object) for obj in compiled)
            extension_objects.extend(compiled)
        every_object = (*objects, *extension_objects)
        try:
            update(run, *(path for item in every_object for path in (item.object, item.facts)), jobs=jobs,
                   keep_going=not runtime)
        except subprocess.CalledProcessError as error:
            refused = {} if runtime else compile_refusals(error.stdout or "", every_object)
            if not refused:
                raise
            raise UnitsRefused("compile", refused) from error
        if compile_only:
            return every_object
        def has_event_section(path, event):
            from elftools.elf.elffile import ELFFile
            with Path(path).open("rb") as stream:
                return ELFFile(stream).get_section_by_name(f"fm_ev_{event}") is not None

        if not runtime and any(
                has_event_section(item.object, event)
                for item in objects
                for event in ("FM_BootSettings", "FM_BootScreenOn", "FM_BootBackground")):
            startup = mod_sd_card_a7.LIBS / "startup"
            boot_selection = {} if request.device_selector is None else dict(device_selector=request.device_selector)
            if body.section_keys[0] == "xp4" and "xpp-settings" not in all_libraries:
                boot_selection["late_start"] = True
            boot_sites = list(body.boot(request.target, **boot_selection))
            boot_units = []
            for _, boot_source, boot_includes in boot_sites:
                roots = (mod.HEADER.parent, boot_source.parent, *boot_includes)
                boot_flags = (*flags, *include_flags(roots))
                if request.arm_size_policy and boot_source.suffix == ".c":
                    boot_flags += ("-Os",)
                elif request.arm_size_policy and request.thumb:
                    boot_flags += ("-marm",)
                boot_units.append(("lib-event-boot", [(boot_source.relative_to(startup).as_posix(), boot_source)],
                                   boot_flags, roots, (), ()))
            if boot_units:
                boot_objects = compile_units(run, shared, toolchain.cc, verified_tools, boot_units, stock_sources,
                                             cache=cache)
                update(run, *(path for item in boot_objects for path in (item.object, item.facts)), jobs=jobs)
                objects = (*objects, *boot_objects)
        runtime_archive = build_toolchain.arm_runtime_archive() if mod.COMPILER_RUNTIME in all_libraries else None
        extension_imports = None
        if extension_items:
            extension_imports = mod_ninja_extension.register_imports(
                run, work, [Path(obj.object) for obj in extension_objects])
        extensions = mod_ninja_extension.Extensions(extension_items, extension_paths, extension_imports)
        graph = action_graph()
        plan = work / "plan.json"
        spec_files = tuple(unit.spec_file for unit in mods)
        library_files = tuple(unit.spec_file for unit in library_units)
        dependencies = tuple((name, tuple(library["libs"])) for name, library in libraries.items())
        packages = tuple(
            dict(name=unit.owner, meta=metadata, aliases=metadata.get("aliases", {}),
                 direct_libs=["lib-" + name for name in unit.libraries],
                 providers=["lib-" + name for name in
                            libraries.get(unit.owner.removeprefix("lib-"), {}).get("providers", ())])
            for unit in selected_units for metadata in (read(unit.spec_file),))
        if not any(item["meta"].get("layer") for item in packages):
            packages = ()
        cold_sources = {unit.owner: relocated_sources(unit, unit.cold_text_sources) for unit in selected_units}
        cold_objects = tuple(obj.object for obj in objects if obj.relative in cold_sources.get(obj.owner, ()))
        data_sources = {unit.owner: relocated_sources(unit, unit.data_text_sources) for unit in selected_units}
        data_text_objects = tuple(obj.object for obj in objects
                                  if obj.relative in data_sources.get(obj.owner, ()))
        # The declaration generator's record of every declared menu node, for the post-link menu manifest.
        menu_declarations = next((bundle.report for bundle in bundles.values() if "menu_tree" in bundle.metadata()),
                                 None)
        write(plan, asdict(LinkPlan(str(target_file), region_name, str(toolchain.ld), tuple(map(str, spec_files)),
                                   tuple(unit.libraries for unit in mods), dependencies, tuple(read(unit.spec_file) for unit in library_units),
                                   flags, objects, request.mode, nonce, unavailable,
                                   runtime_archive=None if runtime_archive is None else str(runtime_archive),
                                   thumb=request.thumb, packages=packages, extension_objects=tuple(extension_objects),
                                   extension_imports=str(extension_imports) if extension_imports else None,
                                   extension_libraries=tuple(name for name in all_libraries if name not in libraries),
                                   device_selector=request.device_selector,
                                   hook_profile=None if selected_hook_profile is None
                                   else selected_hook_profile.identity(), cold_objects=cold_objects,
                                    data_text_objects=data_text_objects,
                                   menu_declarations=None if menu_declarations is None else str(menu_declarations))))
        object_inputs = [Path(path) for obj in objects for path in (obj.object, obj.facts)]
        elf, link_map, script = (work / member for member in ("mods.elf", "mods.map", "mods.ld"))
        linked = work / "linked.elf"
        status = work / "link-status.json"
        runtime_inputs = (runtime_archive, ROOT / "toolchains/arm_runtime.py") if runtime_archive is not None else ()
        edge(graph, "trace", status, "link", linked, link_map, script, plan,
             inputs=[plan, target_file, *address_inputs, *object_inputs,
                     *(Path(path) for obj in extension_objects for path in (obj.object, obj.facts)),
                     *((extension_imports,) if extension_imports else ())],
             implicit=[verified_tools, Path(mod_ninja_assets.__file__),
                 *runtime_inputs,
                 TOOLS / "mod.py", TOOLS / "mod_elf.py", TOOLS / "mod_symbols.py", TOOLS / "stock_code.py", TOOLS / "stock_symbols.py",
                 *((RUNTIME,) if runtime else ())],
             extra=[linked, link_map, script], depfile=status.with_suffix(".json.d"))
        run.register(f"xpp-link-{name}", graph)
        update(run, status, jobs=jobs)
        link = read(status)
        _check_link(link)
        if link.get("rooms"):
            print(f"{request.target}: {mod_region_room.room_line(link['rooms'])}", flush=True)
        graph = action_graph()
        manifest, region = work / "manifest.json", work / "region.bin"
        verify_inputs = [plan, status, *spec_files, *library_files, target_file, *address_inputs, linked, *object_inputs]
        if wiring_file is not None:
            verify_inputs.append(wiring_file)
        if menu_declarations is not None:
            verify_inputs.append(menu_declarations)
        if any(item["meta"].get(mod_stock_package.REFERENCE) for item in packages):
            verify_inputs.append(mod_stock_package.package_path(mod.MODS, firmware["id"]))
        helpers = [firmware["_dir"] / "firmware.json", Path(_native.__file__),
                   ROOT / "tools/firmware_registry.py", Path(body.card().__file__),
                   ROOT / "tools/sd_boot/image.py", TOOLS / "mod.py", TOOLS / "mod_elf.py",
                   TOOLS / "mod_menu_manifest.py", TOOLS / "mod_menu_manifest_xpp.py",
                   TOOLS / "mod_menu_tree.py", TOOLS / "mod_cold_text.py", TOOLS / "mod_entry.py",
                   TOOLS / "mod_stock_values.py", ROOT / "decomp/mods/ratchets/stock-values.txt",
                   *mod_package.object_check_inputs(mod.MODS),
                   ROOT / "fujimod/catalog/schemas/build-menu.generated.schema.json"]
        members = [manifest, region, elf, link_map]
        if runtime:
            runtime_image = work / "runtime-image.json"
            edge(graph, "verify-runtime", manifest, region, elf, runtime_image, linked, plan,
                 inputs=verify_inputs, implicit=[*helpers, RUNTIME, TOOLS / "runtime_artifact.py",
                                                 ROOT / "tools/runtime_install/xpp_hook.py"],
                 extra=[region, elf, runtime_image])
            members.append(runtime_image)
        else:
            data_region = work / mod_sd_card_a7.DATA_REGION_FILE
            extension_region = work / mod_sd_card_a7.EXTENSION_REGION_FILE
            text_region = work / mod_sd_card_a7.TEXT_REGION_FILE
            menu_manifest = work / mod_menu_manifest_xpp.FILE
            extension_members = ()
            if extensions:
                extension_plan, images = mod_ninja_extension.register_images(
                    run, work, extensions, checked=status, resident_elf=linked, archive=runtime_archive,
                    linker=toolchain.ld, uncached_alias=0)
                pack = work / "extensions.bin"
                extension_members = (pack,)
                verify_inputs += [extension_plan, *images]
                helpers.append(TOOLS / "mod_extension.py")
            edge(graph, "verify", manifest, region, data_region, extension_region, text_region, linked, plan,
                 status, stock,
                 *((extension_plan, pack) if extensions else ()),
                 inputs=[*verify_inputs, stock],
                 implicit=[*helpers, TOOLS / "mod_phase.py", stock_facts.firmware_file(firmware, "update-load-map.json")],
                 extra=[region, data_region, extension_region, text_region, elf, menu_manifest, *extension_members])
            receipts = [Path(obj.object).with_suffix(".source-inputs") for obj in objects]
            receipt_list, inputs_list = work / "source-receipts.json", work / "source-inputs.json"
            write(receipt_list, dict(receipts=list(map(str, receipts)), compiler=str(toolchain.cc),
                                     archives=[] if runtime_archive is None else [str(Path(runtime_archive).resolve())]))
            edge(graph, "source-inputs", inputs_list, receipt_list, inputs=[receipt_list, *receipts])
            members += [data_region, extension_region, text_region, menu_manifest, *extension_members, inputs_list]
        result, current = work / "result.json", work / "current"
        generations = workspace.directory / "results" / name
        edge(graph, "publish", result, generations, current, *members, inputs=members,
             implicit=[TOOLS / "ninja_artifacts.py"], extra=[current / path.name for path in members])
        run.register(f"xpp-{name}", graph)
        update(run, result, jobs=jobs)
        return read_result(result)
