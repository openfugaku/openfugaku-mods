"""Noninstallable ARM32 stock/import checks with native Ninja producers."""
from __future__ import annotations

from dataclasses import asdict, dataclass
from pathlib import Path
import shlex
import subprocess
import time

from decomp.tools import mod, mod_compile, mod_ninja, mod_ninja_inspection
from decomp.tools import mod_ninja_replay, mod_ninja_target_headers, mod_package, mod_package_layout
from decomp.tools.build_graph import global_api
from decomp.tools.mod_ninja_link import LinkEdge, register_link
from decomp.tools.ninja_artifacts import read_result
from decomp.tools.ninja_graph import Graph, PYTHON
from tools.ctest.ninja import HostTool, register_tool


@dataclass(frozen=True)
class CompileContext:
    """The source-level ABI options for a noninstallable diagnostic link."""

    mode: str | None = None
    word_relocations: bool = False
    menu_item_count: int = 28


@dataclass(frozen=True)
class Request:
    specs: tuple[str, ...]
    target: str = mod_ninja.TARGET
    mode: str = 'image'
    build_mode: str = 'release'
    default_flags: tuple[str, ...] | None = None
    symbol_map: str | None = None
    select_available: bool = False
    compile_context: CompileContext = CompileContext()

    @classmethod
    def from_record(cls, values):
        return cls(**dict(values, compile_context=CompileContext(**values['compile_context'])))


STEPS = Path(__file__).with_name('mod_ninja_check_steps.py')


def edge(run, name, action, output, *arguments, inputs=(), outputs=()):
    graph = Graph(mod.ROOT)
    graph.rule('arm32_check_step', '$action', audit=True, runner=True)
    graph.edge([output], 'arm32_check_step', inputs,
        implicit=(PYTHON, Path(__file__), STEPS, Path(mod.__file__), mod_ninja.STEPS), implicit_outputs=outputs,
        variables={'action': shlex.join(map(str, [PYTHON, '-m',
            'decomp.tools.mod_ninja_check_steps', action, output, *arguments]))})
    run.register(name, graph)


def requested_items(specs, target_name):
    items = mod.resolve_mods(specs, target_name)
    mod.refuse_other_firmware(items, target_name)
    for item in items:
        if item['name'] in (mod.INIT_MOD, mod.RUNTIME_MOD) or item['name'].startswith(mod.LIB_PREFIX):
            raise mod.ModError('reserved framework mod name: ' + item['name'])
    if len({item['name'] for item in items}) != len(items):
        raise mod.ModError('a mod is listed twice')
    return items


def selection(request, target, active=None, *, layout_inputs=None):
    items = requested_items(request.specs, request.target)
    if active is not None:
        selected = set(active)
        items = [item for item in items if item['name'] in selected]
    library_target = {**target, **mod_ninja.boot_patch_target_fields(target), **mod_ninja.flash_target_fields(target)}
    libraries = mod.resolve_libs(items, target=library_target, layout_inputs=layout_inputs)
    if request.compile_context.word_relocations:
        for item in [*libraries, *items]:
            item['flags'] += ' -mword-relocations'
    return items, libraries


def build(request: Request, *, root: Path | None = None, jobs: int | None = None) -> Path:
    """Return immutable check.json and, only after success, check.elf/check.ld."""
    target = mod_ninja.check_supported(mod_ninja.Request(request.specs, target=request.target,
        mode=request.mode, build_mode=request.build_mode, default_flags=request.default_flags))
    if type(request.select_available) is not bool:
        raise mod.ModError('Check selection policy must be an explicit boolean')
    context = request.compile_context
    if (not isinstance(context, CompileContext) or context.mode not in (None, request.mode)
            or type(context.word_relocations) is not bool or context.word_relocations and request.mode != 'runtime'
            or type(context.menu_item_count) is not int or context.menu_item_count <= 0):
        raise mod.ModError('Invalid ARM32 check compile context')
    if mod.build.TARGET.firmware_id != mod_ninja.TARGET:
        raise mod.ModError('ARM32 checks need the checked X70 matching toolchain')
    mod.build.require_toolchain()
    if request.symbol_map is not None:
        target = dict(target, symbol_map=str(Path(request.symbol_map).resolve()))
    library_target = {**target, **mod_ninja.boot_patch_target_fields(target), **mod_ninja.flash_target_fields(target)}
    layout_inputs = set()
    if request.select_available:
        requested = requested_items(request.specs, request.target)
        libraries = mod_ninja.library_inventory(requested, library_target, layout_inputs=layout_inputs)
    else:
        requested, libraries = selection(request, target, layout_inputs=layout_inputs)
    qualification = dict(kind='check', symbol_map=target.get('symbol_map'))
    workspace = mod_ninja.arm32_workspace(request.target, root=root,
        default_flags=request.default_flags, qualification=qualification)
    shared = workspace.directory / 'shared'
    name = mod_ninja.identity(asdict(request))
    work = workspace.directory / 'checks' / name
    configured, result, entry = (work / filename for filename in ('request.json', 'result.json', 'replay.ninja'))
    if entry.is_file():
        with workspace.locked() as run:
            try:
                mod_ninja_replay.build(run, entry, result, jobs=jobs, quiet=False)
            except (mod_ninja_replay.NeedsConfiguration, subprocess.CalledProcessError):
                # A saved check whose compile now fails is configured again: that path
                # records the refusal in check.json instead of raising.
                pass
            else:
                return read_result(result)
    target_file = mod_ninja.TARGET_FILE.with_name(request.target + '.json')
    stock_inputs = mod_ninja.target_inputs(target_file, target)
    if request.target == mod_ninja.TARGET:
        from tools import firmware_registry

        firmware_entry = firmware_registry.load(request.target)
        stock_inputs.append(mod_ninja.function_input(firmware_entry))
    symbols_root = mod.build.symbol_root(target['unit'])
    symbols = mod.build.symbol_files(target['unit'])
    policy = [mod_ninja.HELPERS / filename for filename in (
        'mod.py', 'mod_pinned_firmware.py', 'mod_package_layout.py', 'mod_port.py', 'mod_symbols.py', 'stock_code.py', 'stock_symbols.py', 'mod_layout.py', 'mod_availability.py',
        'build.py', 'build_symbols.py', 'mod_catalog.py', 'mod_film.py', 'mod_hdmi.py',
        'mod_image_size.py', 'mod_menu_read_return.py', 'mod_bitmap_admission.py',
        'mod_photometry.py')]
    policy.append(Path(__file__).resolve().parents[2] / 'tools/function_bounds/__init__.py')
    archive = mod.ROOT / '.tools/arm-runtime/13.2.rel1/libgcc.a'
    link_tools = [Path(mod.build.LD), archive, mod.ROOT / 'toolchains/arm_runtime.py',
                  mod_ninja.HELPERS / 'mod_ninja_link.py']
    configuration_inputs = {configured, Path(__file__), STEPS, mod_ninja.DRIVER, mod_ninja.STEPS,
        mod_ninja.COMPILE_STEP, mod_package.ratchet_file(mod.MODS, mod_package.HEADERS),
        *mod_package.object_check_inputs(mod.MODS), *policy, *stock_inputs, *symbols, *link_tools}
    declarations = [item['directory'] / ('lib.json' if 'library' in item else 'mod.json')
                    for item in [*libraries, *requested]]
    ratchet = mod_package.ratchet_file(mod.MODS, mod_package_layout.RATCHET)
    if ratchet.is_file():
        layout_inputs.add(ratchet)
    declarations.extend(sorted(layout_inputs))
    configuration_inputs.update(declarations)
    api_root = global_api(target['unit'], ninja=workspace.ninja, jobs=jobs,
                          configuration_inputs=configuration_inputs)
    api = mod_compile.HeaderInputs(api_root, (api_root / 'api.h', *sorted((api_root / 'api').glob('*.h'))))
    with workspace.locked() as run:
        qualification_file = shared / 'qualification.json'
        mod_ninja.write(qualification_file, qualification)
        mod_ninja.write(configured, dict(purpose='check', specs=request.specs, mode=request.mode,
                                         target=request.target, build_mode=request.build_mode))
        configuration_inputs.add(qualification_file)
        checked, header = mod_ninja.register_target(run, shared, request.target, inputs=stock_inputs,
            symbols=symbols, tools=link_tools, qualification=qualification_file,
            configuration_inputs=configuration_inputs)
        run.build(checked, jobs=jobs)
        environment_plans = {}
        registration = mod_ninja.CompileRegistration(configuration_inputs=configuration_inputs,
            default_flags=request.default_flags, capture_diagnostics=True)
        if request.select_available:
            projection = mod_ninja.RequestProjection(tuple(requested), (), ())
            available = mod_ninja.select_available(run, work, configured, checked, header, projection=projection,
                target=target, library_target=library_target, target_file=target_file, symbols=symbols, firmware_inputs=stock_inputs,
                declarations=declarations, policy=policy, api=api,
                registration=mod_ninja.CompileRegistration(configuration_inputs=configuration_inputs,
                    default_flags=request.default_flags), build_mode=request.build_mode,
                mode=request.mode, compile_mode=context.mode, word_relocations=context.word_relocations,
                menu_item_count=context.menu_item_count, runtime_archive=archive, symbol_root=symbols_root,
                environment_plans=environment_plans, jobs=jobs)
            items, libraries, objects = available.projected, available.libraries, list(available.objects)
            bundles, inspection, selection_path = available.bundles, available.inspection, available.path
        else:
            items, selection_path = requested, None
            # Declaration generators preprocess their sources with the check's own compile options.
            bundles = mod_ninja.prepare_assets(run, workspace.directory / 'generated', [*libraries, *items],
                target, jobs=jobs,
                compile_inputs=dict(shared=shared, mode=context.mode, build_mode=request.build_mode, api=api,
                                    registration=registration, menu_item_count=context.menu_item_count))
            mod_ninja.track_asset_bundles(bundles, configuration_inputs, environment_plans)
            for bundle in bundles.values():
                if bundle.refusal is not None:
                    raise mod.ModError(bundle.refusal)
            materialized, members, generated = mod_ninja.asset_compile_inputs(run, bundles)
            if materialized:
                run.build(*materialized, jobs=jobs)
            catalog_owner, catalog = mod_ninja.selected_catalog(run, work / 'catalog', [*libraries, *items],
                members, target_file=target_file, symbol_root=symbols_root,
                target_proof=(*stock_inputs, *symbols))
            if catalog is not None:
                run.build(catalog.report, jobs=jobs)
                mod_ninja.catalog_compile_inputs(generated, catalog_owner, catalog)
                configuration_inputs.add(catalog.report)
            mod_ninja_target_headers.register_headers(run, shared / 'library-targets', [*libraries, *items],
                target, checked, generated, members, configuration_inputs)
            inspection = None
            if request.build_mode == 'inspection':
                sources = mod_ninja.inspection_sources([*libraries, *items],
                    (path for paths in members.values() for path in paths), header)
                inspection = mod_ninja_inspection.register_inspection(run, work / 'inspection', api, sources)
            internal = [mod.runtime_mod(1)] if request.mode == 'runtime' else []
            objects = mod_ninja.compile_items(run, shared, [*internal, *libraries, *items], mode=context.mode,
                build_mode=request.build_mode, menu_item_count=context.menu_item_count,
                generated=generated, api=api, inspection=inspection, registration=registration)
        reports = {owner: str(bundle.report) for owner, bundle in bundles.items()}
        asset_inputs = [path for bundle in bundles.values() for path in (bundle.report, *bundle.members)]
        resources = bundles.get(mod.LIB_PREFIX + 'resources')
        recipe = work / 'recipe.json'
        mod_ninja.write(recipe, dict(request=asdict(request), assets=reports,
            resources=str(resources.directory) if resources else None,
            selection=str(selection_path) if selection_path else None))
        if selection_path is not None:
            asset_inputs.append(selection_path)
        lint = mod_ninja.register_lint(run, shared, [*libraries, *items], configuration_inputs)

        def compile_state(label):
            plan, state = work / (label + '-objects.json'), work / (label + '-compile.json')
            mod_ninja.record_objects(plan, objects)
            receipts = [Path(obj[field]) for obj in objects
                        for field in (('status', 'diagnostics') if 'status' in obj else ('object', 'facts'))]
            receipts.extend(Path(obj['inspection_removed']) for obj in objects if 'inspection_removed' in obj)
            configuration_inputs.update(Path(obj[field]) for obj in objects
                for field in ('status', 'diagnostics', 'inspection_removed') if field in obj)
            edge(run, 'check-compile-' + name + '-' + label, 'compile', state, recipe, checked, plan,
                inputs=[recipe, checked, plan, *receipts, *lint, *declarations, *policy, *asset_inputs])
            run.build(state, jobs=jobs)
            return plan, state

        object_plan, state = compile_state('base')
        if mod_ninja.read(state)['compile_ok']:
            runner = work / 'runner.json'
            graph = mod_ninja.action_graph()
            mod_ninja.edge(graph, 'runner', runner, checked, object_plan,
                inputs=[checked, object_plan, *(Path(obj['facts']) for obj in objects)])
            run.register('check-runner-' + name, graph)
            run.build(runner, jobs=jobs)
            phases = mod_ninja.read(runner)
            if request.mode == 'runtime' or phases['early'] or phases['late']:
                objects.extend(mod_ninja.compile_items(run, shared,
                    [mod.init_mod(request.mode, phases['early'] or request.mode == 'runtime', phases['late'])],
                    mode=None, build_mode=request.build_mode, inspection=inspection, registration=registration))
                object_plan, state = compile_state('complete')
        report_plan, script, assignments = work / 'analysis.json', work / 'check.ld', work / 'symbols.rsp'
        facts = [Path(obj['facts']) for obj in objects] if mod_ninja.read(state)['compile_ok'] else []
        provenance = [source for item in requested for source in item['sources']] if request.select_available else []
        edge(run, 'check-analyze-' + name, 'analyze', report_plan, recipe, checked, state, object_plan,
            script, assignments, inputs=[recipe, checked, state, object_plan, *facts, *declarations,
                                        *policy, *stock_inputs, *asset_inputs, *provenance],
            outputs=(script, assignments))
        run.build(report_plan, jobs=jobs)
        linked = work / 'link'
        link_inputs = []
        if mod_ninja.read(report_plan)['can_link']:
            native_objects = mod_ninja.native_link_objects(run, shared, objects, registration=registration)
            register_link(run, LinkEdge(Path(mod.build.LD), script, native_objects,
                archive=archive, symbols_file=assignments, inputs=(checked, archive)),
                elf=linked / 'mods.elf', map_file=linked / 'mods.map', diagnostics=linked / 'diagnostics.txt',
                capture_failure=True)
            link_inputs = [linked / name for name in ('mods.elf', 'mods.map', 'diagnostics.txt')]
        files, verified = work / 'files.json', work / 'verified-tree'
        edge(run, 'check-report-' + name, 'report', files, recipe, checked, state, object_plan,
            report_plan, script, linked, verified,
            inputs=[recipe, checked, state, object_plan, report_plan, script, *facts, *link_inputs,
                    *policy, *stock_inputs, *asset_inputs, *mod_package.object_check_inputs(mod.MODS)],
            outputs=(verified,))
        qualified_at = time.time_ns()
        run.build(files, jobs=jobs)
        publisher = register_tool(run, mod.ROOT, HostTool('ninja-publish',
            mod_ninja.HELPERS / 'ninja_publish.c', ('-std=c11', '-O2', '-Wall', '-Wextra', '-Werror')))
        current, generations = work / 'current', work / 'generations'
        current.mkdir(parents=True, exist_ok=True)
        generations.mkdir(parents=True, exist_ok=True)
        names = mod_ninja.read(files)
        graph = Graph()
        graph.rule('arm32_check_publish', '$action', audit=True, runner=True)
        graph.edge([result], 'arm32_check_publish', [files, verified], implicit=(publisher,),
            implicit_outputs=[current / member for member in names],
            variables={'action': shlex.join(map(str, [publisher, result, generations, current, verified, *names]))})
        run.register('check-publish-' + name, graph)
        run.build(result, jobs=jobs)
        mod_ninja_replay.register(entry, configuration_inputs,
            (plan for plans in environment_plans.values() for plan in plans), qualified_at)
        return read_result(result)
