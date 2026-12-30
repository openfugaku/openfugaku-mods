"""Noninstallable ARM32 compile and link targets for focused C checks.

Probe links use explicit symbol assignments and retention rules. Checked
stock imports require target_symbols=True; image/runtime installation
requirements are never added to a noninstallable probe.
"""
from __future__ import annotations

from dataclasses import asdict, dataclass
import json
from pathlib import Path
import shlex
import subprocess
import sys

from decomp.tools import mod, mod_compile, mod_ninja, mod_ninja_assets, mod_ninja_inspection
from decomp.tools.build_graph import global_api
from decomp.tools import mod_ninja_target_headers
from decomp.tools.mod_ninja_link import LinkEdge, ScriptSpelling, register_link, write_link_symbols
from decomp.tools.ninja_artifacts import read_result
from decomp.tools.ninja_graph import Graph, PYTHON, write_if_changed
from tools.ctest.ninja import HostTool, register_tool


@dataclass(frozen=True)
class SourceUnit:
    """An explicit translation-unit set for a noninstallable compiler probe."""

    name: str
    directory: str
    sources: tuple[str, ...]
    flags: tuple[str, ...] = ()
    allow_raw: bool = False
    include_libraries: tuple[str, ...] | None = None


@dataclass(frozen=True)
class Request:
    specs: tuple[str, ...] = ()
    libraries: tuple[str, ...] = ()
    units: tuple[SourceUnit, ...] = ()
    target: str = mod_ninja.TARGET
    mode: str | None = None
    build_mode: str = 'release'
    region: tuple[int, int] = (0x02000000, 0x10000)
    keep: tuple[str, ...] = ()
    extern: tuple[str, ...] = ()
    symbols: tuple[tuple[str, int], ...] = ()
    script: str | None = None
    inputs: tuple[str, ...] = ()
    archive: str | None = None
    link: bool = True
    menu_item_count: int = 28
    target_symbols: bool = False
    compiler_runtime: str | None = None
    # Keep the selected dependency headers and generated inputs. This field
    # narrows authored library translation units only.
    library_sources: tuple[str, ...] | None = None
    options: tuple[tuple[str, tuple[tuple[str, int], ...]], ...] = ()


def _edge(run, name, action, out, recipe, *args, inputs=(), outputs=()):
    graph = Graph(mod.ROOT)
    graph.rule('arm_probe_action', '$action', audit=len(outputs) < 64, runner=True)
    graph.edge([out], 'arm_probe_action', [recipe, *inputs],
               implicit=[Path(__file__), PYTHON, Path(mod.__file__)], implicit_outputs=outputs,
               variables={'action': shlex.join(map(str, [PYTHON, '-m', __name__, action, out, recipe, *args]))})
    run.register(name, graph)


def requested_items(specs, target_name):
    items = mod.resolve_mods(specs, target_name)
    mod.refuse_other_firmware(items, target_name)
    return items


def build(request: Request, *, root: Path | None = None, jobs: int | None = None) -> Path:
    """Build a library/object/link probe and return its immutable artifacts."""
    if mod_ninja.arm32_target_policy(request.target) is None:
        raise mod.ModError('ARM32 probes need a qualified matching target or Cortex-R4 port')
    if type(request.target_symbols) is not bool:
        raise mod.ModError('Checked target symbol imports need an explicit boolean opt-in')
    if mod.build.TARGET.firmware_id != mod_ninja.TARGET:
        raise mod.ModError('ARM32 probes need the checked X70 matching toolchain')
    if request.mode not in (None, 'image', 'runtime', 'emulator'):
        raise mod.ModError('Invalid ARM32 probe compile mode')
    mod.check_build_mode(request.build_mode)
    base, size = request.region
    if base < 0 or base % 4 or size <= 0 or base + size > 1 << 32:
        raise mod.ModError('Invalid ARM32 probe region')
    if not request.specs and not request.libraries and not request.units:
        raise mod.ModError('An ARM32 probe needs sources or libraries')
    mod.build.require_toolchain()
    target_file = mod.MODS / 'targets' / f'{request.target}.json'
    target = mod_ninja.read(target_file)
    # A checked target document holds the static fields only. Library resolution also
    # needs the fields its firmware's catalog facts generate, the same set the image
    # graph adds; generators and asset steps still receive the raw document.
    library_target = {**target, **mod_ninja.boot_patch_target_fields(target), **mod_ninja.flash_target_fields(target)}
    port = request.target != mod_ninja.TARGET
    if (target['name'] != request.target or target['firmware'] != request.target
            or target['unit'] != 'app' or target['cpu'] != 'cortex-r4'
            or bool(target.get('symbol_map')) != port):
        raise mod.ModError('Unexpected checked ARM32 probe target policy')
    if port:
        if request.mode not in (None, 'image', 'runtime'):
            raise mod.ModError('ARM32 port probes need a qualified compile mode')
        if tuple(request.region) not in {(address, size) for address, size, _ in mod.target_regions(target)}:
            raise mod.ModError('ARM32 port probes need a checked target region')
    requested = requested_items(request.specs, request.target)
    scope = [*requested, dict(name='probe-libraries', libs=list(request.libraries))]
    libraries = mod.resolve_libs(scope, target=library_target, compiler_runtime=request.compiler_runtime)
    by_library = {library['library']: library for library in libraries}
    if request.library_sources is not None:
        if (not isinstance(request.library_sources, (tuple, list))
                or any(not isinstance(name, str) for name in request.library_sources)):
            raise mod.ModError('Probe library sources must name selected libraries')
        selected = set(request.library_sources)
        if missing := selected - by_library.keys():
            raise mod.ModError('Probe source selection names unselected libraries: ' + ', '.join(sorted(missing)))
        for name, library in by_library.items():
            if name not in selected:
                library['sources'] = []
    items = [*libraries, *requested]
    for unit in request.units:
        directory = Path(unit.directory).resolve()
        sources = [directory / name for name in unit.sources]
        if not unit.name or any(not source.is_file() for source in sources):
            raise mod.ModError('A source probe needs a name and existing source files')
        includes = by_library if unit.include_libraries is None else unit.include_libraries
        if missing := set(includes) - by_library.keys():
            raise mod.ModError(f'{unit.name}: probe includes unselected libraries: ' + ', '.join(sorted(missing)))
        items.append(dict(name=unit.name, directory=directory, sources=sources,
            flags=shlex.join(unit.flags), allow_raw=unit.allow_raw,
            meta=dict(sources=list(unit.sources)), libs=[],
            lib_includes=[by_library[name]['name'] for name in includes]))
    owners = {item['name'] for item in items}
    if len(owners) != len(items):
        raise mod.ModError('An ARM32 probe owner is listed twice')
    if missing := {owner for owner, _ in request.options} - owners:
        raise mod.ModError('Probe options name unselected owners: ' + ', '.join(sorted(missing)))
    mod.configure(items, request.options)
    workspace = mod_ninja.arm32_workspace(request.target, root=root)
    shared = workspace.directory / 'shared'
    key = mod_ninja.identity(asdict(request))
    work = workspace.directory / 'probes' / key
    api_root = global_api(target['unit'], ninja=workspace.ninja, jobs=jobs)
    api = mod_compile.HeaderInputs(api_root, (api_root / 'api.h', *sorted((api_root / 'api').glob('*.h'))))
    symbols_root = mod.build.symbol_root(target['unit'])
    link_tools = [Path(mod.build.LD), mod.ROOT / '.tools/arm-runtime/13.2.rel1/libgcc.a',
                  mod.ROOT / 'toolchains/arm_runtime.py', mod_ninja.HELPERS / 'mod_ninja_link.py']
    with workspace.locked() as run:
        checked, header = mod_ninja.register_target(
            run, shared, request.target, inputs=mod_ninja.target_inputs(target_file, target),
            symbols=mod.build.symbol_files(target['unit']), tools=link_tools)
        run.build(checked, jobs=jobs)
        bundles = mod_ninja.prepare_assets(run, workspace.directory / 'generated', [*libraries, *requested],
                                           target, jobs=jobs,
                                           compile_inputs=dict(shared=shared, mode=request.mode,
                                                               build_mode=request.build_mode, api=api,
                                                               menu_item_count=request.menu_item_count))
        for bundle in bundles.values():
            if bundle.refusal:
                raise mod.ModError(bundle.refusal)
        materialized, members, generated = mod_ninja.asset_compile_inputs(run, bundles)
        if materialized:
            run.build(*materialized, jobs=jobs)
        catalog_owner, catalog = mod_ninja.selected_catalog(
            run, work / 'catalog', items, members, target_file=target_file, symbol_root=symbols_root)
        if catalog is not None:
            run.build(catalog.report, jobs=jobs)
            mod_ninja.catalog_compile_inputs(generated, catalog_owner, catalog)
        mod_ninja_target_headers.register_headers(run, shared / 'library-targets', items, library_target, checked,
                                         generated, members, set())
        inspection = None
        if request.build_mode == 'inspection':
            sources = mod_ninja.inspection_sources(items,
                (path for paths in members.values() for path in paths), header)
            inspection = mod_ninja_inspection.register_inspection(run, work / 'inspection', api, sources)
        objects = mod_ninja.compile_items(run, shared, items, mode=request.mode,
            build_mode=request.build_mode, menu_item_count=request.menu_item_count,
            generated=generated, api=api, inspection=inspection)
        if not request.link:
            # Object inspection describes arbitrary ELF data. Firmware hook
            # validation belongs to links and installable mod requests.
            for item in objects:
                obj = Path(item['object'])
                facts = obj.with_suffix('.object-facts.json')
                graph = Graph(mod.ROOT)
                graph.rule('arm_probe_object_facts', '$action', audit=True, runner=True)
                graph.edge([facts], 'arm_probe_object_facts', [obj],
                    implicit=[PYTHON, mod_ninja.COMPILE_STEP, mod_ninja.HELPERS / 'mod_elf.py',
                              mod_ninja.HELPERS / 'mod_availability.py'],
                    variables={'action': shlex.join(map(str, [PYTHON, '-m',
                        'decomp.tools.mod_ninja_compile', 'object-facts', obj, facts]))})
                run.register(f'probe-object-facts-{mod_ninja.identity(str(obj))}', graph)
                item['facts'] = str(facts)
        lint = mod_ninja.register_lint(run, shared, items, set())
        if not objects:
            raise mod.ModError('An ARM32 probe must compile at least one source')
        recipe = work / 'request.json'
        alias_inputs = [dict(owner=item['name'], file=str(item['directory'] / 'lib.json'))
                        for item in libraries]
        mod_ninja.write(recipe, dict(request=asdict(request), objects=objects, aliases=alias_inputs,
                                     events=[library['meta'] for library in libraries]))
        inputs = [Path(item[key]) for item in objects for key in ('object', 'facts')]
        script, elf, map_file = work / 'mods.ld', work / 'link/mods.elf', work / 'link/mods.map'
        if request.link:
            symbols_file, assignments = work / 'link-symbols.rsp', work / 'link-symbols.json'
            _edge(run, f'probe-plan-{key}', 'plan', script, recipe, checked, symbols_file, assignments,
                  inputs=[checked, *inputs, *lint, *(row['file'] for row in alias_inputs)],
                  outputs=[symbols_file, assignments])
            register_link(run, LinkEdge(Path(mod.build.LD), script,
                tuple(Path(item['object']) for item in objects), symbols_file=symbols_file,
                archive=Path(request.archive).resolve() if request.archive is not None else None,
                inputs=(checked, *(Path(name).resolve() for name in request.inputs))),
                elf=elf, map_file=map_file)
            inputs.extend((script, elf, map_file, assignments))
        stage = work / 'stage'
        names = ['manifest.json', *(name for index in range(len(objects))
                 for name in (f'object-{index}.o', f'object-{index}.facts.json'))]
        if request.link:
            names.extend(('mods.ld', 'mods.elf', 'mods.map'))
        _edge(run, f'probe-stage-{key}', 'stage', stage / 'manifest.json', recipe, checked,
              inputs=[checked, *inputs, *lint], outputs=[stage / name for name in names[1:]])
        publisher = register_tool(run, mod.ROOT, HostTool('ninja-publish',
            mod_ninja.HELPERS / 'ninja_publish.c', ('-std=c11', '-O2', '-Wall', '-Wextra', '-Werror')))
        result, current, results = work / 'result.json', work / 'current', work / 'generations'
        current.mkdir(parents=True, exist_ok=True)
        results.mkdir(parents=True, exist_ok=True)
        graph = Graph()
        graph.rule('arm_probe_publish', '$action', audit=len(names) < 64, runner=True)
        publish_rsp = work / 'publish.rsp'
        write_if_changed(publish_rsp, '\n'.join(names) + '\n')
        graph.edge([result], 'arm_probe_publish', [stage / name for name in names],
                   implicit=[publisher, publish_rsp], implicit_outputs=[current / name for name in names],
                   variables={'action': shlex.join(map(str, [publisher, result, results, current, stage, f'@{publish_rsp}']))})
        run.register(f'probe-publish-{key}', graph)
        try:
            run.build(result, jobs=jobs)
        except subprocess.CalledProcessError as error:
            raise mod.ModError(error.stdout or error.stderr or str(error)) from error
        return read_result(result)


def _plan(out, recipe, checked_file, symbols_file, assignments):
    from decomp.tools.mod_ninja_steps import filtered_symbols

    data = mod_ninja.read(recipe)
    request, objects = data['request'], data['objects']
    facts = [mod_ninja.read(Path(item['facts']))['facts'] for item in objects]
    provides = dict(request['symbols'])
    imports = {}
    if request['target_symbols']:
        checked = mod_ninja.read(checked_file)
        symbols = filtered_symbols(checked)
        defined = {name for fact in facts for name in fact['defined']}
        needed = {name for fact in facts for name in fact['undefined']} - defined
        for name, address in provides.items():
            if name in symbols and symbols[name] != address:
                raise mod.ModError(f'Explicit assignment conflicts with checked target symbol {name}')
        available = {name: (name, address) for name, address in symbols.items()
                     if not name.startswith('@') and ':' not in name}
        for row in data['aliases']:
            for alias, stock in mod_ninja.read(Path(row['file'])).get('aliases', {}).items():
                if alias not in needed:
                    continue
                if stock not in symbols:
                    raise mod.ModError(f"{row['owner']}: alias {alias} lacks checked target symbol {stock}")
                if alias in available and available[alias][1] != symbols[stock]:
                    raise mod.ModError(f"{row['owner']}: alias {alias} collides with a checked target symbol")
                available[alias] = stock, symbols[stock]
        for name in sorted(needed & available.keys()):
            stock, address = available[name]
            if name in provides and provides[name] != address:
                raise mod.ModError(f'Explicit assignment conflicts with checked target symbol {name}')
            provides[name] = address
            imports[name] = dict(symbol=stock, address=address)
    if request['script'] is not None:
        script = request['script']
    else:
        script = mod.linker_script(*request['region'],
            [(item['owner'], Path(item['object'])) for item in objects], provides,
            events=data.get('events', ()), facts=facts,
            # Name objects as the link edge's response does, from the link
            # stage beside the ELF, so ld does not see one file twice.
            naming=ScriptSpelling(Path(out).parent / 'link', 1))
    if request['keep']:
        if '*(.text .text.*)' not in script:
            raise mod.ModError('Probe retention rules need the default text selector')
        keep = ' '.join(f'KEEP(*({name}))' for name in request['keep'])
        script = script.replace('*(.text .text.*)', keep + ' *(.text .text.*)')
    if request['extern']:
        script += '\nEXTERN(' + ' '.join(request['extern']) + ')\n'
    write_if_changed(out, script)
    write_link_symbols(symbols_file, provides)
    mod_ninja.write(assignments, dict(symbols=provides, stock_imports=imports))


def _stage(out, recipe, checked_file):
    data = mod_ninja.read(recipe)
    entries = []
    for index, item in enumerate(data['objects']):
        obj, facts = f'object-{index}.o', f'object-{index}.facts.json'
        write_if_changed(out.parent / obj, Path(item['object']).read_bytes())
        write_if_changed(out.parent / facts, Path(item['facts']).read_bytes())
        entries.append(dict(owner=item['owner'], file=obj, facts=facts,
                            source=item['source'], aliases=item['aliases']))
    request = data['request']
    manifest = dict(mode='probe', target=request['target'], compile_mode=request['mode'],
                    region=request['region'], target_symbols=request['target_symbols'], objects=entries)
    if request['link']:
        body = (recipe.parent / 'link/mods.elf').read_bytes()
        if request['target'] != mod_ninja.TARGET:
            # Port probes must keep all program storage, including BSS and
            # uncached shared load addresses, within their checked region.
            mod.region_image(mod.read_elf(body), *request['region'])
        manifest.update(mod_ninja.read(recipe.parent / 'link-symbols.json'))
        if request['target_symbols']:
            checked = mod_ninja.read(checked_file)
            manifest['target_qualification'] = dict(
                firmware_sha256=checked['target']['firmware_sha256'], layout=checked['layout'],
                stock_symbol_map=checked.get('stock_symbol_map'))
        for name, source in [('mods.ld', recipe.parent / 'mods.ld'),
                             ('mods.elf', recipe.parent / 'link/mods.elf'),
                             ('mods.map', recipe.parent / 'link/mods.map')]:
            write_if_changed(out.parent / name, source.read_bytes())
    write_if_changed(out, json.dumps(manifest, sort_keys=True, indent=2) + '\n')


if __name__ == '__main__':
    action, *arguments = sys.argv[1:]
    {'plan': _plan, 'stage': _stage}[action](*map(Path, arguments))
