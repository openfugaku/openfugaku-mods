"""Declared Ninja producers for generated mod assets."""

from __future__ import annotations

from collections.abc import Mapping, Sequence
from dataclasses import dataclass, replace
from functools import lru_cache
from hashlib import sha256
import io
import json
import os
from pathlib import Path
import re
import runpy
import shlex
import stat
import subprocess
import sys
import tarfile
import tempfile

ROOT = Path(__file__).resolve().parents[2]
TOOLS = Path(__file__).resolve().parent
if not __package__:
    pass

from decomp.tools import modassets, modicons, ninja_audit, ninja_graph


@dataclass(frozen=True)
class GeneratorPlan:
    """A script's outputs, file inputs, and the directories and files that decide them."""

    outputs: tuple[str, ...]
    inputs: tuple[Path, ...] = ()
    environment: tuple[tuple[str, str], ...] = ()
    member_directories: tuple[Path, ...] = ()
    configuration_inputs: tuple[Path, ...] = ()
    # Workspace source revision values change together across the whole build.
    # Other environment values still select independent output directories.
    revision_inputs: tuple[str, ...] = ()

    def __post_init__(self):
        keys = set()
        for entry in self.environment:
            if not isinstance(entry, tuple) or len(entry) != 2:
                raise modassets.AssetError("generator environment entries must be (name, value) tuples")
            key, value = entry
            if not isinstance(key, str) or not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", key):
                raise modassets.AssetError(f"invalid generator environment name: {key!r}")
            if key in keys:
                raise modassets.AssetError(f"duplicate generator environment name: {key}")
            if not isinstance(value, str) or "\0" in value:
                raise modassets.AssetError(f"invalid generator environment value for {key}")
            keys.add(key)
        if len(set(self.revision_inputs)) != len(self.revision_inputs) or not set(self.revision_inputs) <= keys:
            raise modassets.AssetError("revision inputs must name distinct generator environment entries")


@dataclass(frozen=True)
class AssetBundle:
    directory: Path
    report: Path
    payload: Path
    environment_plans: tuple[dict, ...] = ()
    configuration_inputs: tuple[Path, ...] = ()
    compile_context: bool = False
    dependencies: tuple[tuple[str, str, str], ...] = ()

    @property
    def members(self) -> tuple[Path, ...]:
        """The files a successful generation discovered and hashed."""
        return tuple(self.directory / name for name in sorted(self.metadata()["outputs"]))

    @property
    def ready(self) -> Path:
        return self.report.with_name("materialized.json")

    @property
    def refusal(self) -> str | None:
        """Read a completed generation's typed target refusal, if any."""
        status = _report(self.report)
        return status["message"] if status["kind"] == "target-input" else None

    @property
    def sources(self) -> tuple[Path, ...]:
        """The generator's ordered C and assembly translation units."""
        return tuple(self.directory / name for name in _success(self.report)["sources"])

    def metadata(self) -> dict[str, object]:
        """The assets block consumed by the mod manifest."""
        return _success(self.report)["assets"]

    def stage(self, destination: Path) -> dict[str, object]:
        """Place generated files in a legacy compiler's private source overlay."""
        report = _success(self.report)
        assets = report["assets"]
        outputs = assets["outputs"]
        destination.mkdir(parents=True, exist_ok=True)
        for path in destination.iterdir():
            if path.is_symlink() or (path.is_file() and path.name not in outputs):
                path.unlink()
        for name in outputs:
            ninja_graph.write_if_changed(destination / name, (self.directory / name).read_bytes())
        return dict(assets, sources=[destination / name for name in report["sources"]])


def _report(path: Path) -> dict[str, object]:
    report = json.loads(path.read_text())
    if report["kind"] not in ("success", "target-input"):
        raise modassets.AssetError(f"{path}: unknown asset status {report['kind']!r}")
    return report


def _success(path: Path) -> dict[str, object]:
    report = _report(path)
    if report["kind"] == "target-input":
        raise modassets.TargetAssetError(report["message"])
    return report


def _json(value: object) -> str:
    return json.dumps(value, sort_keys=True, separators=(",", ":")) + "\n"


def _declared_plan(directory: Path, descriptor: object, *,
                   target: Mapping[str, object] | None,
                   selection: tuple[str, ...]) -> tuple[GeneratorPlan, Path]:
    if not isinstance(descriptor, str) or not descriptor or Path(descriptor).is_absolute():
        raise modassets.AssetError(f"{directory}: ninja_plan must name a Python file relative to the mod")
    path = (directory / descriptor).resolve()
    if not path.is_relative_to(directory) or path.suffix != ".py" or not path.is_file():
        raise modassets.AssetError(f"{directory}: invalid ninja_plan {descriptor!r}")
    operation = runpy.run_path(str(path)).get("plan")
    if not callable(operation):
        raise modassets.AssetError(f"{path}: ninja_plan must define plan(target, selection)")
    plan = operation(target, selection)
    if not isinstance(plan, GeneratorPlan):
        raise modassets.AssetError(f"{path}: ninja_plan must return a GeneratorPlan")
    return plan, path


def check_plan_environment(configuration: dict) -> bool:
    """Re-evaluate a declared planner that supplies environment overrides."""
    selection = configuration.get("mods") or configuration["selection"]
    plan, _ = _declared_plan(Path(configuration["directory"]), configuration["descriptor"],
                             target=configuration["target"], selection=tuple(selection))
    return (dict(plan.environment) == configuration["environment"]
            and list(plan.outputs) == configuration["outputs"]
            and list(map(str, plan.inputs)) == configuration["inputs"])


def _register_registry(run, root=ROOT):
    """One validated ID-to-path mapping shared by the workspace's target generators."""
    index = run.directory / "firmware-registry.json"
    graph = ninja_graph.Graph(ROOT)
    # Directory changes can require validation without changing the mapping.
    # The action records the index in the audit when it actually writes it.
    graph.rule("asset_registry", "$registry_action", depfile="$out.discovered.d")
    graph.edge([index], "asset_registry", [ROOT / "tools/firmware_registry.py", Path(__file__).resolve(),
                                           ninja_graph.PYTHON],
               variables={"registry_action": shlex.join([
                   str(ninja_graph.PYTHON), "-m", "decomp.tools.mod_ninja_assets", "registry", str(index), str(root),
               ])})
    run.register("asset-registry", graph)
    return index


def _registry_index(index: Path, root: Path):
    """Validate all manifests, preserving the index mtime on a metadata-only edit."""
    from tools import firmware_registry

    # Watch the candidate directory itself even before the first upload.
    # Its parent, .tools, changes whenever an unrelated tool creates a cache.
    (root / ".tools/viewer-candidates").mkdir(parents=True, exist_ok=True)
    entries = firmware_registry.entries(root=root)
    manifests = {key: str(entry["_dir"] / "firmware.json") for key, entry in entries.items()}
    # Watch each level of the registry globs for additions, including the
    # first local viewer candidate. Deleted depfile inputs also dirty the edge.
    directories = []
    for directory, depth in firmware_registry.manifest_roots(root, root / "firmware"):
        if not directory.is_dir():
            directories.append(root)
            continue
        directories.append(directory)
        for level in range(1, depth + 1):
            directories.extend(directory.glob("*/" * level))
    _depfile(index, [*directories, *map(Path, manifests.values())])
    if ninja_graph.write_if_changed(index, _json(manifests)):
        ninja_audit.record_written([index])


def register_assets(run, generated_root: Path, mod_directory: Path, *,
                    target: Mapping[str, object] | None = None, selection: Sequence[str] = (),
                    mod_selection: Sequence[Mapping[str, object]] = (),
                    directories: Mapping[str, str] | None = None,
                    bitmaps_only: bool = False,
                    scripts: Mapping[str, GeneratorPlan] | None = None,
                    compile_context: Mapping[str, object] | None = None,
                    generated_inputs: Mapping[str, Path] | None = None,
                    ordering_inputs: Sequence[Path] = (),
                    context_required: bool = True) -> AssetBundle | None:
    """Register a variant that produces a status report and payload archive.

    Build `report` and check `refusal` before registering materialization.
    A shared writer lease covers both actions and their consumers. A script's `ninja_plan` names
    a file defining `plan(target, selection)`; callers may pass explicit plans
    for scripts without one. Otherwise a target-aware script must produce its
    checked `--inputs` receipt, and the successful report names its outputs.
    Declaration readers may be discovered before their compiler inputs are
    available. That discovery returns their bundle without registering a producer.
    """
    mod_directory = mod_directory.resolve()
    if type(bitmaps_only) is not bool:
        raise modassets.AssetError("bitmaps_only must be boolean")
    spec_path = mod_directory / "assets.json"
    if not spec_path.is_file():
        return None
    generated_root = generated_root.resolve()
    if not generated_root.is_relative_to(run.directory):
        raise ValueError("mod asset outputs must stay under their Ninja workspace")

    specification = modassets.read_spec(spec_path)
    backend = (target or {}).get("backend") or (target or {}).get("arch") or "arm32"
    if not modassets.for_target(specification, target, spec_path):
        return None
    prefix = specification.get("prefix") or mod_directory.name.replace("-", "_")
    if not re.fullmatch(r"[A-Za-z_]\w*", prefix):
        raise modassets.AssetError(f"prefix {prefix!r} is not a C identifier")
    entries = [] if bitmaps_only else specification.get("generate", [])
    if not isinstance(entries, list) or any(not isinstance(entry, dict) for entry in entries):
        raise modassets.AssetError(f"{spec_path}: generate must list script objects")
    dependencies = modassets.generated_input_declarations(entries, backend=backend)
    dependency_flags = {flag for _, _, flag in dependencies}
    supplied_generated_inputs = {} if generated_inputs is None else dict(generated_inputs)
    if any(not isinstance(flag, str) for flag in supplied_generated_inputs):
        raise modassets.AssetError("generated input paths must be keyed by string flags")
    if extra := supplied_generated_inputs.keys() - dependency_flags:
        raise modassets.AssetError("Undeclared generated input paths: " + ", ".join(sorted(extra)))
    resolved_generated_inputs = {
        flag: Path(path).resolve() for flag, path in supplied_generated_inputs.items()
    }
    missing_generated_inputs = dependency_flags - resolved_generated_inputs.keys()
    if missing_generated_inputs and context_required:
        raise modassets.AssetError(
            "Generated asset inputs are unresolved: " + ", ".join(sorted(missing_generated_inputs)))
    inputs: list[Path] = [spec_path, TOOLS / "modassets.py", TOOLS / "modicons.py",
                          Path(__file__).resolve(), Path(ninja_graph.__file__), ninja_graph.PYTHON]
    outputs: list[str] = []
    if (specification.get("images") or specification.get("glyph_table")
            or (not bitmaps_only and specification.get("blobs"))):
        outputs.extend((f"{prefix}_assets.h", f"{prefix}_assets.c"))
    for key in (("images",) if bitmaps_only else ("images", "blobs")):
        for item in specification.get(key, []):
            inputs.extend(mod_directory / item[field] for field in ("file", "glyphs") if field in item)
    if not bitmaps_only and (specification.get("icons") or specification.get("actions")):
        outputs.append(f"{prefix}_menu_artwork.c")
        inputs.extend((ROOT / "tools/gvff.py", ROOT / "tools/gvff_from_svg.py"))
        inputs.extend(modicons.source_path(mod_directory, kind, item[kind]) for namespace in ("icons", "actions") for item in specification.get(namespace, {}).values()
                      for kind in ("gvff", "svg", "library") if isinstance(item, dict) and kind in item)

    context = None
    if any(entry.get("target") for entry in entries):
        if target is None:
            raise modassets.TargetAssetError("Target-aware asset generation requires an explicit target")
        context = dict(target)
        inputs.extend((ROOT / "tools/firmware_registry.py", _register_registry(run)))
        outputs.extend(("asset-target.json", "target-inputs.json"))
    modes = {modassets.selection_mode_of(entry) for entry in entries} - {False}
    if len(modes) > 1:
        raise modassets.AssetError(f"{spec_path}: selection modes cannot be mixed")
    selection_mode = next(iter(modes), False)
    if selection_mode == "declarations":
        # Only a component that declares something changes what is generated.
        # A fixture that links the same declaring components shares one bundle.
        from decomp.mods.lib.actions import fm_declarations
        selected = tuple(sorted(
            directory for name in selection if (directory := (directories or {}).get(name))
            and fm_declarations.contributes(directory, target=context)))
    elif isinstance(selection_mode, tuple):
        selected = tuple(sorted(set(selection) & set(selection_mode)))
    else:
        selected = tuple(sorted(selection)) if selection_mode else ()
    mods = (tuple(sorted((dict(row) for row in mod_selection), key=lambda row: row["name"]))
            if selection_mode == "mods" else ())
    if selection_mode:
        outputs.append("asset-selection.json")
    script_plans = dict(scripts or {})
    environments = []
    environment_plans = []
    revision = {}
    configuration_inputs = []
    discover_outputs = False
    readers = []
    for entry in entries:
        script = entry["script"]
        receipt = entry.get("target", False)
        if type(receipt) is not bool:
            raise modassets.AssetError("generate.target must be boolean")
        if entry.get("compile_context", False) not in (False, True, "declarations"):
            raise modassets.AssetError('generate.compile_context must be boolean or "declarations"')
        if entry.get("compile_context"):
            readers.append(entry)
        entry_selection = (mods if selection_mode == "mods"
                           else selected if modassets.selection_mode_of(entry) else ())
        if "ninja_plan" in entry:
            plan, plan_path = _declared_plan(
                mod_directory, entry["ninja_plan"],
                target=context if entry.get("target") else None,
                selection=entry_selection,
            )
            inputs.append(plan_path)
            configuration_inputs.append(plan_path)
            if plan.environment:
                environment_plans.append(dict(directory=str(mod_directory), descriptor=entry["ninja_plan"],
                                              target=context, selection=list(selected), mods=list(mods),
                                              environment=dict(plan.environment),
                                              outputs=plan.outputs, inputs=list(map(str, plan.inputs))))
        else:
            plan = script_plans.get(script)
        if plan is None:
            if not receipt:
                raise modassets.AssetError(f"{spec_path}: declare Ninja inputs and outputs for {script}")
            discover_outputs = True
        else:
            outputs.extend(plan.outputs)
            inputs.extend(mod_directory / path for path in plan.inputs)
            for path in plan.member_directories:
                path = mod_directory / path
                if not path.is_dir():
                    raise modassets.AssetError(f"{spec_path}: missing generator member directory: {path}")
                # A new member needs a new recipe. A directory mtime must
                # invalidate configuration without running the old recipe.
                configuration_inputs.append(path)
            # Files the plan read to list its inputs and outputs: editing one
            # must reconfigure, or the saved graph names removed files.
            configuration_inputs.extend(mod_directory / path for path in plan.configuration_inputs)
        inputs.append(mod_directory / script)
        environment = dict(script=script, receipt=receipt, overrides=dict(plan.environment) if plan else {})
        if plan and plan.revision_inputs:
            environment["revision_inputs"] = plan.revision_inputs
            for key in plan.revision_inputs:
                value = environment["overrides"].pop(key)
                if revision.setdefault(key, value) != value:
                    raise modassets.AssetError(f"{spec_path}: conflicting source revisions for {key}")
        if entry.get("compile_context"):
            environment["compile_context"] = True
        environments.append(environment)
    _check_names(outputs, spec_path)
    deferred = bool(readers) and not (isinstance(compile_context, Mapping)
                                     and isinstance(compile_context.get("sources"), Mapping))
    if deferred and context_required:
        # A declaration reader must use the selected build's compiler inputs;
        # an orchestration path without them cannot build this library.
        raise modassets.TargetAssetError(
            f"{spec_path}: {readers[0]['script']} reads declarations and needs the build's compile context")

    if (readers and all(entry["compile_context"] == "declarations" for entry in readers)
            and isinstance(compile_context, Mapping) and isinstance(compile_context.get("sources"), Mapping)):
        compile_context, ordering_inputs = _declaration_context(compile_context, ordering_inputs, generated_root)

    # The token names the configuration, the file list, the
    # preprocessor commands the generator reads and the files it is ordered
    # after, never the source bytes (Ninja checks the files). Pass the current
    # source revision on the Ninja command. Changing it reruns the identity
    # generator while keeping unchanged headers at the same paths and mtimes.
    # Moving those headers would also change every downstream -I argument.
    # Bump graph_format when the asset edge's persisted Ninja dependency model
    # changes. The output namespace is part of the token, so old .ninja_deps
    # records cannot keep a dependency cycle alive across graph upgrades.
    parameters = dict(graph_format=8, mod=str(mod_directory), target=context, backend=backend,
                      selection=selected, mods=list(mods),
                      bitmaps_only=bitmaps_only,
                      generated_inputs={flag: str(path) for flag, path in sorted(resolved_generated_inputs.items())},
                      generated_input_dependencies=[dict(owner=owner, file=filename, flag=flag)
                                                   for owner, filename, flag in dependencies],
                      outputs=sorted(outputs), discover_outputs=discover_outputs, environments=environments)
    inputs = list(dict.fromkeys([*inputs, *resolved_generated_inputs.values(), *map(Path, ordering_inputs)]))
    recipe_text = _json(dict(parameters, inputs=list(map(str, inputs)),
                             **({"compile_context": compile_context} if compile_context is not None else {})))
    token = sha256(ninja_graph.relocated_text(recipe_text).encode()).hexdigest()[:24]
    variant = generated_root / token
    recipe = variant / "request.json"
    bundle = AssetBundle(variant / "gen", variant / "assets.json", variant / "payload.tar",
                         tuple(environment_plans), tuple(dict.fromkeys(configuration_inputs)),
                         bool(readers), dependencies)
    if missing_generated_inputs or deferred:
        return bundle
    ninja_graph.write_if_changed(recipe, recipe_text)
    appearance = _watch_absent_inputs(bundle.report)
    graph = ninja_graph.Graph(ROOT)
    # Use a versioned depfile path so a prior report cannot load stale
    # discovered dependencies before this generator has a chance to repair it.
    graph.rule("mod_asset_bundle", "$asset_action", depfile="$out.discovered.d", audit=True, runner=True)
    graph.edge([bundle.report], "mod_asset_bundle", [recipe, *inputs], implicit=[appearance],
               implicit_outputs=[bundle.payload, _absence_record(bundle.report)], variables={"asset_action": shlex.join([
                   str(ninja_graph.PYTHON), "-m", "decomp.tools.mod_ninja_assets", "generate",
                   str(recipe), str(bundle.report), str(bundle.payload),
                   *([json.dumps(revision, sort_keys=True)] if revision else []),
               ])})
    manifest = run.register(f"mod-assets-{_subninja_key(variant)}", graph)
    if revision:
        # Another request can reconfigure this workspace for a different
        # revision. Refuse saved replay even if that build never completed.
        bundle = replace(bundle, configuration_inputs=(*bundle.configuration_inputs, manifest))
    return bundle


def _subninja_key(variant: Path) -> str:
    """Name a bundle's subninja by where its outputs are, so two workspace roots
    that give a recipe the same token never share a subninja."""
    return sha256(ninja_graph.relocated_text(str(variant)).encode()).hexdigest()[:24]


def _declaration_context(compile_context: Mapping[str, object], ordering_inputs: Sequence[Path],
                         generated_root: Path) -> tuple[dict[str, object], list[Path]]:
    """The part of the build's compile context a declaration generator reads.

    It preprocesses only the sources that mention a declaration macro, so the
    commands of the others, and the generated headers only they would include,
    are not inputs of its output."""
    from decomp.mods.lib.actions import fm_declarations

    sources = {path: argv for path, argv in compile_context["sources"].items()
               if fm_declarations.mentions(path)}
    commands = "\0".join(str(argument) for argv in sources.values() for argument in argv)
    ordering = [path for path in ordering_inputs
                if not Path(path).is_relative_to(generated_root) or str(Path(path).parent) in commands]
    return dict(compile_context, sources=sources), ordering


def register_materialization(run, bundle: AssetBundle) -> Path:
    """Expose the declared files of a successful generation as Ninja outputs."""
    _success(bundle.report)
    graph = ninja_graph.Graph(ROOT)
    graph.rule("materialize_mod_assets", "$asset_action", audit=True, runner=True)
    graph.edge([bundle.ready], "materialize_mod_assets",
               [bundle.report, bundle.payload, Path(__file__).resolve()],
               implicit_outputs=bundle.members, variables={"asset_action": shlex.join([
                   str(ninja_graph.PYTHON), "-m", "decomp.tools.mod_ninja_assets", "materialize",
                   str(bundle.report), str(bundle.payload), str(bundle.ready), str(bundle.directory),
               ])})
    run.register(f"mod-assets-{_subninja_key(bundle.report.parent)}-materialize", graph)
    return bundle.ready


def prepare_asset_bundles(run, generated_root: Path, components: Sequence[Mapping[str, object]], target, *,
                          selection: Sequence[str], mod_selection: Sequence[Mapping[str, object]] = (),
                          directories: Mapping[str, str] | None = None,
                          bitmaps_only: Mapping[str, bool] | None = None, context_builder=None,
                          jobs=None) -> dict[str, AssetBundle]:
    """Build selected asset bundles after their generated inputs and reader context are ready.

    Cross-backend schedulers use the same dependency ordering as ARM32 while supplying their own
    exact source preprocessor context. A producer must be present in `components`; source readers
    cannot use a generated bundle until its materialization has completed.
    """
    by_name = {str(component['name']): component for component in components}
    bundles = {}

    def register(name, *, generated_inputs=None, compile_context=None, ordering_inputs=(),
                 context_required=False):
        component = by_name[name]
        return register_assets(
            run, generated_root, Path(component['directory']), target=target,
            selection=selection, mod_selection=mod_selection, directories=directories,
            bitmaps_only=(bitmaps_only or {}).get(name, False),
            generated_inputs=generated_inputs, compile_context=compile_context,
            ordering_inputs=ordering_inputs, context_required=context_required)

    for name in sorted(by_name):
        bundle = register(name)
        if bundle is not None:
            bundles[name] = bundle

    for name, bundle in bundles.items():
        absent = {owner for owner, _, _ in bundle.dependencies} - bundles.keys()
        if absent:
            raise modassets.AssetError(
                f"{name}: generated asset producer(s) are not selected: {', '.join(sorted(absent))}")

    pending = set(bundles)
    ready = {}

    while pending:
        # Register a whole dependency frontier before invoking Ninja. Building
        # one report at a time serializes independent generators and repeats
        # Ninja's startup/input traversal for every bundle, including warm ones.
        frontier = sorted(name for name in pending if not (
            {owner for owner, _, _ in bundles[name].dependencies} - ready.keys()))
        if not frontier:
            waiting = {name: sorted({owner for owner, _, _ in bundles[name].dependencies} - ready.keys())
                       for name in sorted(pending)}
            raise modassets.AssetError(f"Generated asset dependency cycle or missing producer: {waiting}")
        # A compile-context reader sees only the headers of bundles already
        # ready, so it waits until every bundle that does not read the context
        # and can be built first has been materialized.
        producers = [name for name in frontier if not bundles[name].compile_context]
        frontier = producers or frontier
        context = ordering = None
        for name in frontier:
            discovered = bundles[name]
            generated_inputs = {
                flag: ready[owner].directory / member
                for owner, member, flag in discovered.dependencies
            }
            if discovered.compile_context:
                if context_builder is None:
                    raise modassets.TargetAssetError(
                        f"{name}: declaration generation requires this backend's compiler context")
                if context is None:
                    context, ordering = context_builder(ready)
            bundle = register(name, generated_inputs=generated_inputs,
                              compile_context=context if discovered.compile_context else None,
                              ordering_inputs=(ordering or ()) if discovered.compile_context else (),
                              context_required=True)
            if bundle is None:
                raise modassets.AssetError(f"{name}: selected asset bundle disappeared during dependency resolution")
            bundles[name] = bundle
        run.build(*(bundles[name].report for name in frontier), jobs=jobs)
        for name in frontier:
            if bundles[name].refusal is not None:
                raise modassets.TargetAssetError(f"{name}: {bundles[name].refusal}")
        run.build(*(register_materialization(run, bundles[name]) for name in frontier), jobs=jobs)
        for name in frontier:
            ready[name] = bundles[name]
            pending.remove(name)
    return ready


def replace_generated_sources(checked_sources: Sequence[Path], generated_source_directory: Path | None,
                             bundle_sources: Sequence[Path]) -> tuple[Path, ...]:
    """Replace checked generated C with the selected bundle's complete source set."""
    canonical = tuple(bundle_sources)
    if generated_source_directory is None:
        return (*checked_sources, *canonical)
    generated = generated_source_directory.resolve()
    available = {}
    for source in canonical:
        if source.name in available:
            raise ValueError(f"generated source basename is ambiguous: {source.name}")
        available[source.name] = source
    expected = {source.name for source in checked_sources if source.parent.resolve() == generated}
    missing = expected - set(available)
    if missing:
        raise ValueError("generated bundle omits checked source(s): " + ", ".join(sorted(missing)))
    return (*(
        source for source in checked_sources
        if source.parent.resolve() != generated
    ), *canonical)


def _check_names(names: Sequence[str], source: Path) -> None:
    if (any(not isinstance(name, str) or not name or Path(name).name != name or name in (".", "..")
            or any(character in name for character in "\0\r\n|\t") for name in names)
            or len(set(names)) != len(names)):
        raise modassets.AssetError(f"{source}: invalid or duplicate generated member names")


def _trace_script(script: Path, observation: Path, staging: Path, arguments: Sequence[str]) -> None:
    """Observe project inputs in the isolated interpreter running one generator.

    The checked receipt is still authoritative for inputs the script declares.
    This records imported support code and optional or failed path discovery,
    including refusals that cannot produce a complete receipt. The observation
    lists the files the script read (`inputs`), the paths it looked for and
    did not find (`absent`) and the paths it wrote (`written`).
    """
    # Worktrees share the prepared corpus through a symlink. SQLite opens
    # the resolved database path, outside this checkout's source root.
    roots = (ROOT, script.parent, (ROOT / '.tools/corpus').resolve())
    scratch = script.parent / 'out'
    from decomp.tools import build_toolchain
    from decomp.tools import build_scratch
    from tools.workspace import lfs
    toolchain = build_toolchain.native_root(ROOT)

    gc_stamp = build_scratch.build_root() / '.gc'
    input_graphs = ROOT / '.tools/ninja'
    input_receipts = os.environ.get(lfs.BUILD_INPUTS_ENV)
    visited, written = set(), set()

    def candidate(raw):
        if not isinstance(raw, (str, bytes, os.PathLike)):
            return None
        return classify(os.path.abspath(os.fsdecode(raw)))

    # Resolving each header visits the same parent paths many times. Share
    # only the lexical filter within this generator. Every stat still runs,
    # and relative names still follow the generator's current directory.
    @lru_cache(maxsize=4096)
    def classify(absolute):
        path = Path(absolute)
        # A compiler reports the prefix it was built at. Name the same file
        # under this checkout's .tools so both spellings of an installation
        # decide the same inputs.
        if not path.is_relative_to(toolchain) and toolchain.name in path.parts:
            parts = path.parts
            index = len(parts) - 1 - parts[::-1].index(toolchain.name)
            path = toolchain.joinpath(*parts[index + 1:])
        # A generator may keep a checked intermediate cache beside its
        # sources. Its source inputs are tracked, and a real dependency on
        # an output must come from the build declaration or input receipt.
        # Scheduling garbage collection and registering other checked inputs
        # can update these between two requests for the same asset. Its
        # materialized inputs and individual LFS pointer stamps still count.
        if (path == gc_stamp or (path.name == 'build.ninja' and path.is_relative_to(input_graphs))
                or (input_receipts and path.is_relative_to(input_receipts))
                or path == ROOT or path.is_relative_to(staging) or path.is_relative_to(scratch)
                or not any(path.is_relative_to(root) for root in roots)
                or {"__pycache__", ".git", ".venv"}.intersection(path.parts)
                or path.suffix in (".pyc", ".lock")):
            return None
        return path

    active = True

    def audit(event, args):
        if not active:
            return
        if event == "open" and (path := candidate(args[0])):
            flags = args[2]
            if flags & (os.O_WRONLY | os.O_RDWR | os.O_CREAT | os.O_TRUNC | os.O_APPEND):
                written.add(path)
            else:
                visited.add(path)
        elif event == "sqlite3.connect" and (path := candidate(args[0])):
            visited.add(path)
        elif event == "firmware_registry.read":
            for entry in args[0]:
                if path := candidate(entry["_dir"] / "firmware.json"):
                    visited.add(path)
        elif event == "os.rename":
            written.update(path for raw in args[:2] if (path := candidate(raw)))

    # The audit hook sees attempted opens but not stat calls. Observe the
    # filesystem functions used by both os.path and pathlib (including
    # symlink names in the workspace before a prepared input is resolved).
    def observe_stat(operation):
        def traced_stat(path, *args, **kwargs):
            observed = None if kwargs.get("dir_fd") is not None else candidate(path)
            try:
                result = operation(path, *args, **kwargs)
            except (FileNotFoundError, NotADirectoryError):
                if observed is not None:
                    visited.add(observed)
                raise
            if observed is not None and (stat.S_ISREG(result.st_mode) or stat.S_ISLNK(result.st_mode)):
                visited.add(observed)
            return result
        return traced_stat

    imported = set(sys.modules)
    # The registry edge tracks validation and ID membership. Prime the
    # registry before tracing so each lookup attributes only its own reads.
    # Explicit opens by the generator are still observed independently.
    from tools import firmware_registry
    firmware_registry.entries()
    original_stat, original_lstat = os.stat, os.lstat
    sys.addaudithook(audit)
    os.stat, os.lstat = observe_stat(original_stat), observe_stat(original_lstat)
    sys.argv = [str(script), *arguments]
    # The generator runs with the repository root, not this module's directory, first on sys.path.
    if len(sys.path) > 1 and sys.path[1] == str(TOOLS):
        del sys.path[1]
    try:
        with lfs.build_queries():
            runpy.run_path(str(script), run_name="__main__")
    finally:
        active = False
        os.stat, os.lstat = original_stat, original_lstat
        # An import served from cached bytecode opens the .pyc, not the
        # module source, so record each newly imported module's file too.
        for name in sys.modules.keys() - imported:
            if path := candidate(getattr(sys.modules[name], "__file__", None)):
                visited.add(path)
        inputs, absent = set(), set()
        for path in visited - written:
            if path.is_file():
                inputs.add(path.resolve())
            elif not path.exists():
                # A missing input would keep a Ninja depfile dirty forever, and
                # its directory changes whenever anything else is written
                # there. The bundle's absence record names the path itself.
                absent.add(path)
        observation.write_text(_json(dict(inputs=sorted(map(str, inputs)), absent=sorted(map(str, absent)),
                                          written=sorted(map(str, written)))))


def _depfile(report: Path, inputs: Sequence[Path]) -> None:
    def escape(path: Path) -> str:
        return (str(path).replace("\\", "\\\\").replace("$", "$$")
                .replace("#", r"\#").replace(" ", r"\ "))

    names = " ".join(escape(path) for path in dict.fromkeys(inputs))
    ninja_graph.write_if_changed(report.with_suffix(report.suffix + ".discovered.d"),
                                 f"{escape(report)}: {names}\n")


def _absence_record(report: Path) -> Path:
    """Where a bundle keeps the paths its generators looked for and did not find."""
    return report.with_name("absent-inputs.json")


def _record_absent_inputs(report: Path, absent: Sequence[Path]) -> None:
    """Record what was absent when the generator ran.

    A path Git would not include, such as one in ignored build output or a
    directory that only holds ignored files, is not part of the source view.
    Recording it would make two checkouts differ over local leftovers."""
    from decomp.tools.mod_source_files import visible_directories

    paths = sorted(map(Path, absent))
    visible = visible_directories({path.parent for path in paths}, root=ROOT)
    # A missing parent may appear later, which the record exists to notice.
    paths = [path for path in paths if not path.parent.is_dir() or path.parent.resolve() in visible]
    record = _absence_record(report)
    if not ninja_graph.write_if_changed(record, _json(list(map(str, paths)))):
        # The driver uses the observation time to recognize a subsequent
        # appearance, even when a rerun observes the same absent paths.
        os.utime(record, None)


def _watch_absent_inputs(report: Path) -> Path:
    """Invalidate the bundle when a path in its last observation appears.

    Registration owns the stamp. The generator owns the observation and
    records present files in its depfile. Keeping those roles separate
    lets Ninja restat the result without the action modifying its own input.
    """
    stamp = report.with_name("input-appearance.stamp")
    ninja_graph.write_if_changed(stamp, b"")
    record = _absence_record(report)
    try:
        absent = json.loads(record.read_text())
    except (OSError, ValueError):
        return stamp
    if stamp.stat().st_mtime_ns <= record.stat().st_mtime_ns and any(map(os.path.exists, absent)):
        os.utime(stamp, None)
    return stamp


def _external_inputs(inputs: Sequence[Path], report: Path,
                     outputs: Sequence[str]) -> list[Path]:
    """Exclude a generated bundle's outputs from its own discovered inputs."""
    generated = report.parent / "gen"
    own_outputs = {(generated / name).resolve() for name in outputs}
    return sorted(path for path in inputs if path.resolve() not in own_outputs)


def _generate(recipe: Path, report: Path, payload: Path, revision: str = "{}") -> None:
    """Run the legacy generator directly; Ninja alone decides when to run it."""
    request = ninja_graph.rooted_value(json.loads(recipe.read_text()))
    source_revision = json.loads(revision)
    # A step may run in a scratch root that holds only its declared inputs.
    # The recipe names the checkout it was written in, so rebase those paths
    # onto the root this process actually runs in. The recipe is not under the
    # execution root even when this module was imported from it.
    execution = ninja_graph.execution_root()
    if execution is not None:
        execution = Path(execution)

        def rebase(value):
            path = Path(value)
            if not path.is_absolute() or path.is_relative_to(execution):
                return path
            if path.is_relative_to(ROOT):
                return execution / path.relative_to(ROOT)
            parts = path.parts
            for marker in ("decomp", "tools", "firmware", "research"):
                if marker in parts:
                    candidate = execution.joinpath(*parts[parts.index(marker):])
                    if candidate.exists():
                        return candidate
            return path

        request["mod"] = str(rebase(request["mod"]))
        request["inputs"] = [str(rebase(path)) for path in request.get("inputs", ())]
        request["generated_inputs"] = {flag: str(rebase(path))
                                        for flag, path in request.get("generated_inputs", {}).items()}

        def rebase_tree(value):
            if isinstance(value, str):
                if value.startswith("-I") and os.path.isabs(value[2:]):
                    return "-I" + str(rebase(value[2:]))
                if os.path.isabs(value):
                    return str(rebase(value))
                return value
            if isinstance(value, list):
                return [rebase_tree(item) for item in value]
            if isinstance(value, dict):
                return {rebase_tree(key): rebase_tree(item) for key, item in value.items()}
            return value

        for key in ("compile_context", "mods", "target"):
            if key in request:
                request[key] = rebase_tree(request[key])
    directory = Path(request["mod"])
    observed_inputs: set[Path] = set()
    absent_inputs: set[Path] = set()
    written_paths: set[Path] = set()
    environments = iter(request["environments"])

    def run_script(arguments, **kwargs):
        context = next(environments, None)
        if context is None or Path(arguments[1]) != directory / context["script"]:
            raise modassets.AssetError(f"{directory}: generator list changed during build")
        command = arguments
        environment = dict(os.environ, **context["overrides"])
        for key in context.get("revision_inputs", ()):
            environment[key] = source_revision[key]
        if context["receipt"]:
            # The tracer considers missing paths evidence of input discovery.
            # Keep generator scratch under its staging boundary.
            environment["TMPDIR"] = str(staging)
            observation = staging / "observed-inputs.json"
            observation.unlink(missing_ok=True)
            command = [arguments[0], str(Path(__file__).resolve()), "trace-script", arguments[1],
                       str(observation), str(staging), *arguments[2:]]
        result = subprocess.run(command, env=environment, **kwargs)
        if context["receipt"] and result.returncode in (0, 78):
            observed = json.loads(observation.read_text())
            observed_inputs.update(map(Path, observed["inputs"]))
            absent_inputs.update(map(Path, observed["absent"]))
            written_paths.update(map(Path, observed["written"]))
        if result.returncode == 0 and "--inputs" in arguments:
            # Read each receipt before the next script can replace it.
            receipt = Path(arguments[arguments.index("--inputs") + 1])
            observed_inputs.update(ROOT / name for name in json.loads(receipt.read_text()))
        return result

    with tempfile.TemporaryDirectory(prefix="generate-", dir=report.parent) as temporary:
        staging = Path(temporary)
        stage = staging / "outputs"
        try:
            generated = modassets.generate(directory, stage, target=request["target"],
                                           selection=request["selection"], mod_selection=request.get("mods", ()),
                                           run_script=run_script,
                                           bitmaps_only=request.get("bitmaps_only", False),
                                           backend=request["backend"],
                                           compile_context=request.get("compile_context"),
                                           generated_inputs={flag: Path(path) for flag, path
                                                             in request.get("generated_inputs", {}).items()})
        except modassets.TargetAssetError as error:
            # The refusal is a complete result for this variant. It has no
            # generated members and can be reused until a declared input changes.
            ninja_graph.write_if_changed(payload, b"")
            _record_absent_inputs(report, absent_inputs - written_paths)
            _depfile(report, sorted(observed_inputs))
            ninja_graph.write_if_changed(report, _json(dict(kind="target-input", message=str(error))))
            return
        if next(environments, None) is not None:
            raise modassets.AssetError(f"{directory}: generator list changed during build")
        actual = [] if generated is None else sorted(generated["outputs"])
        _check_names(actual, directory / "assets.json")
        declared = request["outputs"]
        if (generated is None or not set(declared).issubset(actual)
                or (not request["discover_outputs"] and actual != declared)):
            raise modassets.AssetError(f"{directory}: generated {actual}; expected {declared}")
        packed = io.BytesIO()
        with tarfile.open(fileobj=packed, mode="w") as archive:
            for name in actual:
                member = stage / name
                entry = tarfile.TarInfo(name)
                entry.size = member.stat().st_size
                with member.open("rb") as source:
                    archive.addfile(entry, source)
        ninja_graph.write_if_changed(payload, packed.getvalue())
        # What one script looked for and a later one wrote is the bundle's own.
        _record_absent_inputs(report, absent_inputs - written_paths)
        _depfile(report, _external_inputs(observed_inputs, report, actual))
        metadata = {key: generated[key] for key in ("inputs", "outputs", "images", "blobs", "icons")}
        captions = stage / "fm_projection_captions.json"
        if captions.is_file():
            # The declaration generator's own record of the fixed choice
            # captions it read, for the post-link menu manifest.
            metadata["captions"] = json.loads(captions.read_text())
        owners = stage / "fm_projection_owners.json"
        if owners.is_file():
            # Which mod declared each projected row, for the same manifest.
            metadata["owners"] = json.loads(owners.read_text())
        actions = stage / "fm_projection_actions.json"
        if actions.is_file():
            # The declaration generator's action ID for each actual projected
            # record, so runtime binding metadata can resolve native owners.
            metadata["record_actions"] = json.loads(actions.read_text())
        tree = stage / "fm_menu_catalog.json"
        if tree.is_file():
            metadata["menu_tree"] = json.loads(tree.read_text())
            metadata["menu_records"] = json.loads(
                (stage / "fm_menu_records.json").read_text())
        occurrences = stage / "fm_menu_occurrences.generated.json"
        if occurrences.is_file():
            metadata["menu_occurrences"] = json.loads(occurrences.read_text())
        ninja_graph.write_if_changed(report, _json(dict(
            kind="success", assets=metadata, sources=[path.name for path in generated["sources"]],
        )))


def _materialize(report: Path, payload: Path, ready: Path, directory: Path) -> None:
    status = _success(report)
    expected = status["assets"]["outputs"]
    with tarfile.open(payload) as archive:
        members = archive.getmembers()
        if ([entry.name for entry in members] != sorted(expected)
                or any(not entry.isfile() or Path(entry.name).name != entry.name
                       or entry.name in ("", ".", "..") for entry in members)):
            raise modassets.AssetError(f"{payload}: archive does not match the declared asset outputs")
        for entry in members:
            with archive.extractfile(entry) as source:
                data = source.read()
            if sha256(data).hexdigest() != expected[entry.name]:
                raise modassets.AssetError(f"{payload}: asset hash differs for {entry.name}")
            member = directory / entry.name
            if ninja_graph.write_if_changed(member, data):
                member.chmod(0o444)
    # If discovery changed its output set, an old header must not remain
    # eligible in the generated include directory.
    if directory.is_dir():
        for stale in directory.iterdir():
            if stale.name not in expected and (stale.is_file() or stale.is_symlink()):
                stale.unlink()
    ninja_graph.write_if_changed(ready, report.read_bytes())


if __name__ == "__main__":
    action, *arguments = sys.argv[1:]
    try:
        if action == "registry":
            _registry_index(*map(Path, arguments))
        elif action == "trace-script":
            _trace_script(*map(Path, arguments[:3]), arguments[3:])
        elif action == "generate":
            _generate(*map(Path, arguments[:3]), *arguments[3:])
        elif action == "materialize":
            _materialize(*map(Path, arguments))
        else:
            raise modassets.AssetError(f"unknown asset action: {action}")
    except modassets.AssetError as error:
        print(f"modassets: {error}", file=sys.stderr)
        raise SystemExit(1) from None
