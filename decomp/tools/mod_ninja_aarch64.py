"""Ninja builds for checked LP64 AArch64 emulator, runtime, image, card and payload targets."""

from dataclasses import dataclass
import hashlib
import json
import os
from pathlib import Path
import shlex
import shutil
from uuid import uuid4

from decomp.tools import mod, mod_aarch64, mod_footprint, mod_library_dependencies, mod_menu_manifest, mod_menu_manifest_aarch64, mod_ninja_assets, mod_ninja_target_headers, mod_package, mod_package_layout, mod_xp5_imports, mod_xp5_memory, modassets
from decomp.tools.build_scratch import build_root
from decomp.tools.ninja_artifacts import read_result
from decomp.tools.ninja_graph import Graph, NinjaWorkspace, PYTHON, write_if_changed
from tools import firmware_registry as registry
from tools import stock_facts


TARGET = "x100vi-131"
PROFILE = "release"
STEPS = Path(__file__).with_name("mod_ninja_aarch64_steps.py")
# Every build publishes its footprint by owner (mod_footprint.py) and the linker map it is read from.
FOOTPRINT = "footprint.json"
LINK_MAP = "mods.map"
MEMBERS = ("manifest.json", "mods.elf", "mods.ld", "region.bin", FOOTPRINT, LINK_MAP, "menu-manifest.json")
RUNTIME_MEMBERS = (*MEMBERS, "runtime-image.json")
CARD_MEMBERS = (*MEMBERS, "ram-patches.json")
# Objects compiled with this flag also produce clang's per-function stack
# report; a request publishes one per source as <owner>-<index>.su.
STACK_USAGE = "-fstack-usage"
STACK_DIRECTORY = "stack-usage"
POLICY = (Path(mod_aarch64.__file__), Path(mod.__file__), Path(mod.mod_entry.__file__),
          Path(mod_package_layout.__file__),
          Path(mod_library_dependencies.__file__), Path(registry.__file__), Path(mod_xp5_imports.__file__),
          mod.ROOT / "tools/prepared_inputs.py", Path(mod_menu_manifest_aarch64.__file__),
          Path(mod_menu_manifest.__file__), mod_menu_manifest.SCHEMA_PATH)
RUNTIME_POLICY = tuple(mod.DECOMP / "tools" / name for name in
                       ("runtime_artifact.py", "runtime_artifact_aarch64.py"))
TOOLCHAIN_ENV = ("PATH", "DEVELOPER_DIR", "SDKROOT", "MACOSX_DEPLOYMENT_TARGET", "CPATH",
                 "C_INCLUDE_PATH", "COMPILER_PATH", "LIBRARY_PATH")


@dataclass(frozen=True)
class Request:
    specs: tuple[str, ...]
    target: str = TARGET
    mode: str = "emulator"
    build_mode: str = PROFILE
    nonce: int | None = None
    region: tuple[int, int] | None = None
    replace_stock_region_sha256: str | None = None
    # Image and runtime modes only: build the admitted mods and report the rest as unavailable.
    select_available: bool = False
    # Selection option values: ((mod or lib-NAME, ((FM_NAME, value), ...)), ...).
    options: tuple[tuple[str, tuple[tuple[str, int], ...]], ...] = ()


def read(path):
    return json.loads(path.read_text())


def encode(value):
    return json.dumps(value, sort_keys=True, separators=(",", ":")) + "\n"


def identity(value):
    return hashlib.sha256(encode(value).encode()).hexdigest()[:24]


def file_stamp(info):
    return [info.st_dev, info.st_ino, info.st_size, info.st_mtime_ns, info.st_ctime_ns]


def _tool(name):
    resolved = shutil.which(name) if name else None
    if not resolved:
        raise mod.ModError(f"AArch64 Ninja compiler or linker is unavailable: {name!r}")
    # Invoke the selected driver name; lld can select its flavor from argv[0].
    return Path(resolved).absolute()


def _graph():
    graph = Graph(mod.ROOT)
    graph.rule("aarch64_step", "$action", audit=True)
    graph.rule("aarch64_compile", "$action", depfile=True, audit=True)
    return graph


def _edge(graph, step, output, *args, inputs=(), implicit=(), members=(), compile=False):
    command = shlex.join(map(str, (PYTHON, "-m", "decomp.tools.mod_ninja_aarch64_steps", step, output, *args)))
    graph.edge([output], "aarch64_compile" if compile else "aarch64_step", inputs,
               implicit=tuple(dict.fromkeys((PYTHON, STEPS, Path(__file__), *implicit))),
               implicit_outputs=members, variables={"action": command})


def build_freestanding_elf(
    sources: tuple[Path, ...], script: Path, *, root: Path,
    compile_flags: tuple[str, ...], link_flags: tuple[str, ...],
) -> Path:
    """Compile and link AArch64 C without a firmware package or stock imports."""
    from decomp.tools import mod_ninja_aarch64_freestanding as freestanding

    objects = freestanding.compile_objects(sources, root=root, compile_flags=compile_flags)
    return freestanding.link_elf(objects, script, root=root, link_flags=link_flags)


def _generation(result, generations, files):
    # Distinguish linked/verified replacements without reading an ELF on a no-op.
    facts = []
    for file in files:
        stat = file.stat()
        facts.append((file.name, stat.st_ino, stat.st_mtime_ns, stat.st_size))
    key = identity(facts)
    members = tuple(file.name for file in files)
    try:
        previous = read_result(result)
    except FileNotFoundError:
        previous = None
    if (previous and previous.parent == generations
            and previous.name.split("-", 1)[0] == key
            and all((previous / name).is_file() for name in members)):
        return previous
    generation = generations / key
    if (generation.exists() and not all((generation / name).is_file() for name in members)
            and (not generation.stat().st_mode & 0o222 or any(generation.iterdir()))):
        # A deleted member invalidates the sealed result. Publish a new tree.
        generation = generations / f"{key}-{uuid4().hex}"
    return generation


def _target_headers(run, directory, items, target):
    if not any(mod.library_target_header(item, target) is not None for item in items):
        return {}
    checked = directory / "target-fields.json"
    write_if_changed(checked, encode(dict(target=target)))
    generated, members = {}, {}
    mod_ninja_target_headers.register_headers(
        run, directory / "library-targets", items, target, checked,
        generated, members, set())
    return generated


def _item_target_headers(item, target_headers, headers):
    owners = []
    for name in (item["name"], *(item["lib_includes"] if headers.legacy else ())):
        if name in target_headers and name not in owners:
            owners.append(name)
    return [target_headers[name] for name in owners]


def _assets(run, directory, items, target, jobs, clang, build_mode, declarations, target_headers=None,
            header_exceptions=()):
    target_headers = {} if target_headers is None else target_headers
    asset_items = list(items)
    names = {item['name'] for item in asset_items}
    dependency_owners = set()
    for item in asset_items:
        path = item['directory'] / 'assets.json'
        if path.is_file():
            spec = modassets.read_spec(path)
            dependency_owners.update(owner for owner, _, _ in
                                     modassets.generated_input_declarations(
                                         spec.get('generate', []), backend='aarch64'))
    missing_libraries = sorted(owner.removeprefix(mod.LIB_PREFIX) for owner in dependency_owners - names
                               if owner.startswith(mod.LIB_PREFIX))
    if dependency_owners - names - {mod.LIB_PREFIX + name for name in missing_libraries}:
        raise mod.ModError('Generated asset dependency is not a library: ' +
                           ', '.join(sorted(dependency_owners - names)))
    if missing_libraries:
        target_name = target.get('name') if isinstance(target, dict) else None
        for library in mod.resolve_libs(
                [dict(name='generated-assets', libs=missing_libraries)],
                target=target, compiler_runtime=None, architecture='aarch64'):
            if not mod_aarch64.supports_target(library, target_name):
                raise mod.ModError(f"{library['name']} has not opted into {target_name}")
            if library['name'] not in names:
                asset_items.append(library)
                names.add(library['name'])
    directories = {item['name']: item['directory'].resolve().relative_to(mod.ROOT).as_posix()
                   for item in asset_items if item['directory'].resolve().is_relative_to(mod.ROOT)}
    selection = [item['name'] for item in asset_items if item['name'] in directories]

    layout_flags = mod.settings_layout_flags(names)

    def declaration_context(ready):
        sources, ordering = {}, set()
        for bundle in ready.values():
            ordering.update(bundle.members)
        for tg in target_headers.values():
            ordering.update(tg.headers)
        ordering.update(declarations.glob('*.h'))
        for item in asset_items:
            headers = mod_package.header_access(item, header_exceptions)
            bundle = ready.get(item['name'])
            generated = bundle.directory if bundle else directory / 'generated' / item['name']
            flags = mod_aarch64.compile_arguments(
                item, generated, build_mode, mod, declarations,
                include_checked_generated=False, headers=headers)
            flags.extend(layout_flags)
            flags.extend(arg for owner in (item['lib_includes'] if headers.generated else ())
                         for bundle_owner in ['lib-' + owner.removeprefix(mod.LIB_PREFIX)]
                         if (bundle := ready.get(bundle_owner))
                         for arg in ('-I', str(bundle.directory)))
            for tg in _item_target_headers(item, target_headers, headers):
                flags.extend(('-I', str(tg.directory), '-I', str(_gen_view(tg))))
            for source in mod.mode_sources(item, build_mode):
                if source.suffix == '.c':
                    sources[str(source.resolve())] = [str(clang), *flags,
                                                      '-DFM_DECLARATIONS_READ', '-E', str(source.resolve())]
        return {'sources': sources}, sorted(ordering)

    try:
        bundles = mod_ninja_assets.prepare_asset_bundles(
            run, directory / 'assets', asset_items, target, selection=selection,
            directories=directories, context_builder=declaration_context, jobs=jobs)
    except modassets.AssetError as error:
        raise mod.ModError(str(error)) from error
    return bundles


def _gen_view(target_header):
    """An include root whose `gen/` names a library's generated target headers.

    A library source may include `gen/<library>_target.generated.h` as it does on
    ARM32, while the producer writes the header straight into its own directory."""
    from decomp.tools.build_graph import symlink
    root = target_header.directory.with_name(target_header.directory.name + '.gen-view')
    root.mkdir(parents=True, exist_ok=True)
    symlink(target_header.directory, root / 'gen')
    return root


def _objects(run, directory, clang, items, bundles, build_mode, declarations, target_headers=(),
             header_exceptions=()):
    from decomp.tools import mod_ninja

    cache = mod_ninja.object_cache_directory(run)
    objects = []
    stacks = []
    layout_flags = mod.settings_layout_flags({item["name"] for item in items})
    for item in items:
        headers = mod_package.header_access(item, header_exceptions)
        bundle = bundles.get(item["name"])
        generated = bundle.directory if bundle else directory / "generated" / item["name"]
        flags = mod_aarch64.compile_arguments(item, generated, build_mode, mod, declarations, headers=headers)
        flags.extend(layout_flags)
        dependency_bundles = [bundles['lib-' + name.removeprefix(mod.LIB_PREFIX)]
                              for name in (item['lib_includes'] if headers.generated else ())
                              if 'lib-' + name.removeprefix(mod.LIB_PREFIX) in bundles]
        for dependency in dependency_bundles:
            flags.extend(('-I', str(dependency.directory)))
        dependency_target_headers = _item_target_headers(item, target_headers, headers)
        for tg in dependency_target_headers:
            flags.extend(('-I', str(tg.directory), '-I', str(_gen_view(tg))))
        prerequisites = [bundle.members if bundle else () for bundle in dependency_bundles]
        prerequisites = [path for members in prerequisites for path in members]
        prerequisites.extend(path for tg in dependency_target_headers for path in tg.headers)
        generated_source_directory = (
            item['directory'] / item['meta']['generated_source_directory']
            if item['meta'].get('generated_source_directory') else None)
        sources = mod_ninja_assets.replace_generated_sources(
            mod.mode_sources(item, build_mode), generated_source_directory,
            bundle.sources if bundle else ())
        for index, source in enumerate(sources):
            key = identity([str(source), flags])
            obj = directory / "objects" / f"{key}.o"
            stack = (obj.with_suffix(".su"),) if STACK_USAGE in flags else ()
            graph = _graph()
            _edge(graph, "compile", obj, f"--object-cache={cache}", clang, source, *flags, inputs=[source], compile=True,
                  implicit=[clang, clang.resolve(), mod.HEADER, Path(mod_ninja.__file__), *(bundle.members if bundle else ()),
                            *prerequisites, *POLICY], members=stack)
            run.register(f"aarch64-object-{key}", graph)
            objects.append((item["name"], str(source), str(obj)))
            stacks.extend((f"{item['name'].replace('/', '-')}-{index}.su", report) for report in stack)
    return objects, stacks


def check_supported(request: Request) -> dict:
    """Validate the architecture and public options before scheduling work."""
    if request.mode not in ("emulator", "runtime", "image", "card", "payload"):
        raise mod.ModError("AArch64 Ninja builds emulator, runtime, image, card and payload modes only")
    mod.check_build_mode(request.build_mode)
    if not request.specs:
        raise mod.ModError("AArch64 Ninja needs at least one requested mod")
    image = request.mode == "image"
    if request.select_available and request.mode not in ("image", "runtime"):
        raise mod.ModError("AArch64 available-mod selection is an image-mode or runtime-mode option")
    if image and request.replace_stock_region_sha256 is not None:
        raise mod.ModError("AArch64 image mode cannot replace a stock region")
    if request.mode == "card" and (request.region is not None or request.replace_stock_region_sha256 is not None):
        raise mod.ModError("Card mode takes its region from the target")
    if request.mode == "payload" and request.replace_stock_region_sha256 is not None:
        raise mod.ModError("Payload mode takes only a region")
    if not request.select_available:
        mod.refuse_emulator_only(request.specs, request.mode)
    runtime = request.mode == "runtime"
    if runtime and request.nonce is not None and (type(request.nonce) is not int or not 0 < request.nonce <= 0xffffffff):
        raise mod.ModError("Runtime nonce must be a nonzero u32")
    if not runtime and request.nonce is not None:
        raise mod.ModError(f"AArch64 Ninja {request.mode} mode does not take a nonce")
    if request.region is None and request.replace_stock_region_sha256 is not None:
        raise mod.ModError("Stock-region replacement needs an explicit region and SHA-256")
    if request.region is not None and (not isinstance(request.region, (tuple, list))
            or len(request.region) != 2 or any(type(value) is not int for value in request.region)):
        raise mod.ModError("AArch64 region must be an address and size")
    target = read(mod.MODS / "targets" / f"{request.target}.json")
    firmware = registry.load(target["firmware"])
    if (firmware["cpu"]["arch"] != "aarch64" or target.get("arch") != "aarch64"
            or target.get("abi") != "aapcs64-lp64-le"
            or target.get("firmware_sha256") != firmware["source"]["sha256"]):
        raise mod.ModError("AArch64 Ninja requires a registered LP64 target with matching firmware SHA-256")
    if request.mode == "card" and target.get("card_region") is None:
        raise mod.ModError(f"{request.target} has no card region")
    if request.mode == "payload" and request.region is None and target.get("payload_region") is None:
        raise mod.ModError(f"{request.target} has no payload region")
    return target


def stock_inputs(firmware, target):
    """Return the registered stock maps used by both Ninja and stock qualification."""
    units = target.get("stock_overlays", [])
    if (not isinstance(units, list) or any(not isinstance(unit, str) for unit in units)
            or len(set(units)) != len(units)
            or any(unit not in registry.overlay_unit_names(firmware) for unit in units)):
        raise mod.ModError("stock_overlays must name distinct registered overlay units")
    manifests, sections = [], []
    for unit in ("main", *units):
        manifests.append(registry.unit_path(firmware, "mapped", unit) / "manifest.json")
        sections.extend(registry.mapped_manifest(firmware, unit)["sections"])
    ordered = sorted(sections, key=lambda section: section["address"])
    for left, right in zip(ordered, ordered[1:]):
        if left["address"] + left["size"] > right["address"]:
            raise mod.ModError(f"overlapping stock maps: {left['name']} and {right['name']}")
    return manifests, sections


def configure_selection(items, requested):
    """Project profile values onto admitted owners and keep them in the link recipe."""
    owners = {item["name"] for item in items}
    options = tuple((owner, values) for owner, values in requested if owner in owners)
    mod.configure(items, options)
    return options


def build(request: Request, *, root: Path | None = None, jobs: int | None = None) -> Path:
    """Build an admitted mod selection and return its immutable generation."""
    target = check_supported(request)
    runtime = request.mode == "runtime"
    target_file = mod.MODS / "targets" / f"{request.target}.json"
    wiring = mod_library_dependencies.wiring_path(mod.MODS, target)
    wiring_inputs = [wiring] if wiring is not None else []
    firmware = registry.load(target["firmware"])
    selected = mod.resolve_mods(request.specs, request.target)
    for item in selected:
        if item["meta"].get("candidate_regions", {}).get(request.target):
            raise mod.ModError("candidate mod requires an explicit candidate-region build")
    availability = None
    if request.select_available:
        selected, availability = mod_aarch64.admit(selected, target, request.target, request.mode, mod)
        if not selected:
            raise mod.ModError(f"No requested mod builds for {request.target}:\n" + "\n".join(
                f"  {row['name']}: " + "; ".join(reason["message"] for reason in row["reasons"])
                for row in availability))
    mods, libs = mod_aarch64.load_items([str(item["directory"]) for item in selected], target, request.target, mod,
                                         mode=request.mode)
    options = configure_selection([*mods, *libs], request.options)
    selected_region = target.get(dict(runtime="runtime_region", card="card_region",
                                      payload="payload_region").get(request.mode, "region"))
    memory_inputs = []
    try:
        windows = mod_xp5_memory.windows(target, request.mode, request.region)
    except ValueError as error:
        raise mod.ModError(str(error)) from error
    if windows:
        base = windows[0]["address"]
        memory_inputs = [*mod_xp5_memory.inputs(firmware), Path(mod_xp5_memory.__file__),
                         mod.ROOT / "tools/bringup/locators/loader_bss_memory.py",
                         mod.ROOT / "tools/runtime_install/xp5_page_pool.py",
                         mod.ROOT / "tools/bringup/locators/firmware_image.py",
                         mod.ROOT / "tools/bringup/locators/mod_placement64.py",
                         mod.ROOT / "tools/bringup/locators/facts.py"]
    elif request.region is not None:
        base = request.region[0]
    elif selected_region is not None:
        base = int(selected_region["address"], 0)
    else:
        raise mod.ModError(f"{request.mode} mode needs an explicit region or a target region")
    nonce = (request.nonce if request.nonce is not None else
             mod.default_nonce([str(item["directory"]) for item in selected], base)) if runtime else None
    mapped_files, sections = stock_inputs(firmware, target)
    stock_files = [mod.ROOT / section["file"] for section in sections]
    ledger = stock_facts.registered_ledger_file(firmware, "symbols.tsv")
    clang, linker = map(_tool, mod_aarch64.toolchain(mod))
    toolchain = [str(clang), str(clang.resolve()), str(linker), str(linker.resolve()),
                 [(name, os.environ.get(name)) for name in TOOLCHAIN_ENV]]
    scratch = Path(root or os.environ.get("X70_BUILD_ROOT") or mod.ROOT / "out").resolve()
    directory = scratch / "ninja" / identity(str(mod.ROOT)) / "aarch64" / identity([request.target, toolchain])
    from tools.build_guard import image_requested_by_test
    image_requested_by_test()
    workspace = NinjaWorkspace(directory, build_root=Path(root) if root is not None else build_root())
    with workspace.locked() as run:
        stock = directory / "stock.json"
        stock_dependencies = [target_file, firmware["_dir"] / "firmware.json", *mapped_files, *stock_files]
        stock_stamps = directory / "stock-inputs.json"
        write_if_changed(stock_stamps, encode({str(path): file_stamp(path.stat()) for path in stock_dependencies}))
        stock_graph = _graph()
        _edge(stock_graph, "stock", stock, target_file,
              inputs=[*stock_dependencies, stock_stamps], implicit=POLICY)
        located = []
        providers = mod_xp5_imports.providers()
        for lib in libs:
            provider = lib["library"]
            locator = providers.get(provider)
            if locator is None:
                continue
            # Share a proof across all requests selecting this implementation.
            facts = stock_facts.firmware_file(firmware, "facts.json")
            imports = directory / provider / "imports.json"
            _edge(stock_graph, "imports", imports, target_file, facts, mod.LIBS / provider,
                  inputs=[stock, target_file, facts, Path(locator.__file__),
                          mod.ROOT / "tools/bringup/locators/firmware_image.py"], implicit=POLICY)
            located.append(imports)
        run.register("aarch64-stock", stock_graph)

        items = [*libs, *mods]
        header_exceptions = mod_package.read_exceptions(mod.MODS, mod_package.HEADERS)
        target_headers = _target_headers(run, directory, items, target)
        bundles = _assets(run, directory, items, target, jobs, clang, request.build_mode, ledger.parent,
                          target_headers, header_exceptions)
        if runtime:
            items.insert(0, mod_aarch64.runtime_item(
                nonce, mod, caller_stack=mod_aarch64.init_uses_caller_stack(target, mod)))
        owned_objects, stacks = _objects(run, directory, clang, items, bundles, request.build_mode,
                                         ledger.parent, target_headers, header_exceptions)
        sources = [Path(source) for _, source, _ in owned_objects]
        objects = [Path(obj) for _, _, obj in owned_objects]
        metadata = [item["directory"] / ("lib.json" if "library" in item else "mod.json") for item in [*libs, *mods]]
        settings = dict(mode=request.mode, nonce=nonce, target=request.target, build_mode=request.build_mode,
                        specs=[str(item["directory"]) for item in mods], region=request.region,
                        replace_stock_region_sha256=request.replace_stock_region_sha256,
                        assets={owner: bundle.metadata() for owner, bundle in bundles.items()},
                        **({} if availability is None else dict(availability=availability)))
        if options:
            settings["options"] = options
        key = identity(settings)
        work = directory / "requests" / key
        request_file = work / "request.json"
        public_dependencies = {item["name"]: item["libs"] for item in [*libs, *mods]
                               if item.get("layout") and item["libs"]}
        write_if_changed(request_file, encode(dict(settings, objects=owned_objects,
                                                   **({"public_dependencies": public_dependencies}
                                                      if public_dependencies else {}))))
        graph = _graph()
        plan = work / "link-plan.json"
        script = work / "mods.ld"
        _edge(graph, "plan", plan, script, stock, ledger, request_file, target_file, *located,
              inputs=[request_file, *metadata, *sources, *objects, stock, ledger, target_file, *located, *wiring_inputs,
                      stock_facts.firmware_file(firmware, "update-load-map.json"), *memory_inputs],
              implicit=POLICY, members=[script])
        linked = work / "link" / "mods.elf"
        _edge(graph, "link", linked, linker, script, plan, *objects,
              inputs=[script, plan, *objects], implicit=[linker, linker.resolve(), *POLICY],
              members=[linked.with_name(LINK_MAP)])
        manifest = work / "verified" / "manifest.json"
        region = manifest.with_name("region.bin")
        veneers = manifest.with_name("veneers.bin")
        elf = manifest.with_name("mods.elf")
        prepared = (manifest.with_name("runtime-image.json"),) if runtime else ()
        patches = (manifest.with_name("ram-patches.json"),) if request.mode == "card" else ()
        footprint = manifest.with_name(FOOTPRINT)
        link_map = manifest.with_name(LINK_MAP)
        menu = manifest.with_name(mod_menu_manifest_aarch64.FILE)
        verified = (region, veneers, elf, footprint, link_map, menu, *prepared, *patches)
        _edge(graph, "verify", manifest, linked, plan, stock, ledger, request_file, target_file, *located,
              inputs=[linked, linked.with_name(LINK_MAP), plan, stock, ledger, request_file, *metadata, *sources,
                      mod.HEADER, target_file, *located, *wiring_inputs],
              implicit=(*POLICY, Path(mod_footprint.__file__), *mod_package.object_check_inputs(mod.MODS),
                        *(RUNTIME_POLICY if runtime else ())),
              members=verified)
        reports = []
        for name, report in stacks:
            reports.append(work / STACK_DIRECTORY / name)
            _edge(graph, "stack", reports[-1], report, inputs=[report])
        run.register(f"aarch64-request-{key}", graph)
        run.build(manifest, *reports, jobs=jobs)

        files = (manifest, elf, script, footprint, link_map, menu,
                 *(manifest.parent / entry["file"] for entry in read(manifest)["regions"]),
                 *prepared, *patches, *reports)
        result = work / "result.json"
        generation = _generation(result, work / "generations", files)
        publication = _graph()
        _edge(publication, "publish", result, generation, *files, inputs=files,
              implicit=[Path(__file__).with_name("ninja_artifacts.py"), Path(__file__).with_name("ninja_graph.py")],
              members=[generation / file.name for file in files])
        run.register(f"aarch64-publication-{key}", publication)
        run.build(result, jobs=jobs)
        return read_result(result)
