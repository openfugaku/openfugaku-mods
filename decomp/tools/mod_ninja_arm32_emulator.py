"""Ninja builds for checked, emulator-only AAPCS32 mod targets."""
from dataclasses import dataclass
import json
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

from decomp.tools import build_cpu, build_toolchain, mod, mod_arm32
from decomp.tools.ninja_artifacts import clone_generation, read_result
from decomp.tools.ninja_graph import (Graph, NinjaWorkspace, PYTHON, action_invocation,
                                      write_if_changed)
from tools import firmware_registry as registry
from tools.ctest.ninja import HostTool, register_tool

TARGET = 'xpro3-200'
BINDING_HEADER = 'bindings.generated.h'
MEMBERS = ('emulator-mod.json', 'mods.elf', 'region.bin')
HELPER = Path(__file__)
STEPS = HELPER.with_name('mod_ninja_arm32_emulator_steps.py')
POLICY = (HELPER, STEPS, Path(mod_arm32.__file__), Path(mod.__file__),
          Path(build_cpu.__file__), Path(build_toolchain.__file__), Path(registry.__file__),
          *(HELPER.with_name(name) for name in ('mod_arm32_calls.py', 'mod_arm32_elf.py',
                                                'mod_arm32_layout.py', 'mod_arm32_sources.py',
                                                'mod_ninja_link.py')))


@dataclass(frozen=True)
class Request:
    specs: tuple[str, ...]
    target: str = TARGET
    build_mode: str = 'release'


def read(path):
    return json.loads(Path(path).read_bytes())


def save(path, value):
    write_if_changed(path, json.dumps(value, separators=(',', ':')) + '\n')


def identity(value):
    return mod_arm32.digest(json.dumps(value, sort_keys=True).encode())[:24]


def stock_paths(target, firmware):
    paths = [Path(firmware['_dir']) / 'firmware.json', registry.source_path(firmware)]
    for unit in target.get('registry_units', []):
        paths.append(registry.unit_path(firmware, 'mapped', unit) / 'manifest.json')
        paths.extend(registry.relative_registry_path(section['file'])
                     for section in registry.mapped_manifest(firmware, unit)['sections'])
    return paths


def native_tool(work, argv, logs, staged):
    """Run the selected native tool with the admitted include environment."""
    stdout, stderr = (logs.with_suffix(suffix) for suffix in ('.stdout', '.stderr'))
    arguments = ['captured', '--directory', work, '--stdout', stdout, '--stderr', stderr]
    for source, _ in staged:
        arguments += ['--remove', source]
    for source, target in staged:
        arguments += ['--install', source, target]
    return action_invocation(*arguments, '--', *argv)


def action_graph():
    graph = Graph(mod.ROOT)
    graph.rule('arm32_emulator', '$action', audit=True, runner=True)
    return graph


def edge(graph, output, action, inputs=(), implicit=(), extra=(), order=()):
    graph.edge([output], 'arm32_emulator', inputs, implicit=implicit, order=order,
               implicit_outputs=extra, variables={'action': action})


def step(graph, name, output, *args, inputs=(), extra=()):
    command = shlex.join(map(str, (PYTHON, '-m', 'decomp.tools.mod_ninja_arm32_emulator_steps',
                                  name, output, *args)))
    edge(graph, output, command, inputs, (PYTHON, *POLICY), extra)


def copy(graph, original, output):
    edge(graph, output, action_invocation('copy', '--source', original, '--output', output), [original])


def update(run, *targets, jobs=None):
    try:
        return run.build(*targets, jobs=jobs)
    except subprocess.CalledProcessError as error:
        details = error.stdout or error.stderr or str(error)
        raise ValueError('ARM32 emulator Ninja build failed:\n' + details) from error


def build(request: Request, *, root=None, jobs=None, driver=mod):
    """Return the immutable artifact of an admitted ARM32 emulator request."""
    target_file = driver.MODS / 'targets' / f'{request.target}.json'
    target = read(target_file)
    if not mod_arm32.select_backend(target, 'emulator'):
        raise ValueError('target does not select the ARM32 emulator backend')
    firmware = registry.load(target['firmware'])
    cpu = build_cpu.for_emulator_mod(firmware)
    cc, ld = build_toolchain.emulator_tools(cpu.toolchain)
    flags = mod_arm32.compile_flags(cpu, request.build_mode, driver)
    items, _ = mod_arm32.admit_items(request.specs, request.target, driver)
    mod_arm32.backend_policy(target.get('emulator_policy'))
    mod_arm32.arena_bounds(target)
    stock = stock_paths(target, firmware)
    binding = driver.ROOT / target['bindings']['file']
    context = dict(ROOT=str(driver.ROOT), MODS=str(driver.MODS), HEADER=str(driver.HEADER),
                   __file__=str(driver.__file__))
    declarations = mod_arm32.declaration_headers(driver.HEADER)
    settings = (str(driver.ROOT), str(cc), str(ld),
                [(key, os.environ.get(key)) for key in ('PATH', 'LANG', 'LC_ALL', 'DEVELOPER_DIR')],
                [key for key in mod_arm32.INCLUDE_ENVIRONMENT if key in os.environ])
    scratch = Path(root or driver.build.build_root()).resolve()
    from tools.build_guard import image_requested_by_test
    image_requested_by_test()
    workspace = NinjaWorkspace(scratch / 'ninja' / 'arm32-emulator' / identity(settings))
    with workspace.locked() as run:
        shared = run.directory / 'targets' / identity(context | dict(target=str(target_file)))
        shared.mkdir(parents=True, exist_ok=True)
        admission = shared / 'request.json'
        save(admission, dict(driver=context, target_file=str(target_file), target=request.target,
                             cc=str(cc), ld=str(ld), stock=list(map(str, stock))))
        checked, header = shared / 'checked.json', shared / BINDING_HEADER
        graph = action_graph()
        step(graph, 'admit', checked, admission, header,
             inputs=[admission, target_file, binding, *declarations, cc, ld, *stock], extra=[header])
        run.register('arm32-emulator-target-' + shared.name, graph)

        objects = []
        for item in items:
            for source in item['sources']:
                # Preserve the legacy basename in ELF STT_FILE records, while
                # reusing the same source/ordinal across request selections.
                index = len(objects)
                directory = run.directory / 'objects' / identity((str(source), index, flags, str(shared)))
                directory.mkdir(parents=True, exist_ok=True)
                staged, local_header, obj, depfile = (directory / name for name in
                    (f'input{index}.c', BINDING_HEADER, f'input{index}.o', f'input{index}.d'))
                local_declarations = [directory / path.name for path in declarations]
                obj_tmp, dep_tmp = obj.with_suffix('.o.tmp'), depfile.with_suffix('.d.tmp')
                argv = [cc, *flags, '-I', directory, '-include', local_header,
                        '-MD', '-MQ', obj, '-MF', dep_tmp, '-c', staged, '-o', obj_tmp]
                logs = directory / 'compile'
                graph = action_graph()
                for original, output in ((source, staged), (header, local_header),
                                         *zip(declarations, local_declarations, strict=True)):
                    copy(graph, original, output)
                edge(graph, obj, native_tool(directory, argv, logs, ((obj_tmp, obj), (dep_tmp, depfile))),
                     [staged, *local_declarations, local_header, cc],
                     extra=[depfile, *(logs.with_suffix(s) for s in ('.stdout', '.stderr'))], order=[checked])
                run.register('arm32-emulator-object-' + directory.name, graph)
                objects.append(dict(owner=item['name'], source=str(source), object=str(obj),
                                    staged=str(staged), depfile=str(depfile), compile=list(map(str, argv)),
                                    logs=str(logs)))

        selection = dict(specs=[str(item['directory']) for item in items], target=request.target,
                         target_file=str(target_file), build_mode=request.build_mode)
        work = run.directory / 'requests' / identity(selection)
        work.mkdir(parents=True, exist_ok=True)
        recipe = work / 'request.json'
        save(recipe, dict(**selection, driver=context, checked=str(checked), flags=flags,
                          cc=str(cc), ld=str(ld), objects=objects, removed_environment=settings[-1]))
        module_files = [item['directory'] / 'mod.json' for item in items]
        source_files = [Path(row['source']) for row in objects]
        object_files = [Path(row['object']) for row in objects]
        dependencies = [Path(row['depfile']) for row in objects]
        staged_files = [Path(row['staged']) for row in objects]
        local_headers = [Path(row['object']).parent / name for row in objects
                         for name in (*[path.name for path in declarations], BINDING_HEADER)]
        plan, script, response = (work / name for name in ('plan.json', 'mods.ld', 'link.rsp'))
        graph = action_graph()
        step(graph, 'plan', plan, recipe, script, response,
             inputs=[recipe, checked, *module_files, *source_files, *object_files, *dependencies,
                     *staged_files, *local_headers], extra=[script, response])
        run.register('arm32-emulator-plan-' + work.name, graph)
        update(run, plan, jobs=jobs)
        planned = read(plan)

        graph = action_graph()
        linked, link_tmp, link_logs = (work / name for name in ('linked.elf', 'linked.elf.tmp', 'link'))
        link_argv = [ld, *planned['link_driver_args'], '@' + str(response)]
        edge(graph, linked, native_tool(work, link_argv, link_logs, ((link_tmp, linked),)),
             [ld, *object_files, script, response], extra=[link_logs.with_suffix(s) for s in ('.stdout', '.stderr')])
        members = tuple(planned['members'])
        verified = work / 'verified'
        verified_files = tuple(verified / name for name in members)
        logs = [Path(row['logs']).with_suffix(s) for row in objects for s in ('.stdout', '.stderr')]
        logs += [link_logs.with_suffix(s) for s in ('.stdout', '.stderr')]
        step(graph, 'verify', verified_files[0], recipe, plan, linked, verified,
             inputs=[linked, plan, recipe, checked, *object_files, *staged_files, *local_headers, *dependencies,
                     *module_files, *source_files, driver.HEADER, cc, ld, target_file, binding, *stock, *logs],
             extra=verified_files[1:])
        publisher = register_tool(run, driver.ROOT, HostTool('ninja-publish', HELPER.with_name('ninja_publish.c'),
                                                           ('-std=c11', '-O2', '-Wall', '-Wextra', '-Werror')))
        result, generations, current = (work / name for name in ('result.json', 'generations', 'current'))
        generations.mkdir(exist_ok=True)
        current.mkdir(exist_ok=True)
        edge(graph, result, shlex.join(map(str, (publisher, result, generations, current, verified, *members))),
             verified_files, [publisher], extra=[current / name for name in members])
        run.register('arm32-emulator-link-' + work.name, graph)
        update(run, result, jobs=jobs)
        return read_result(result)


def export(request, out, target, driver=mod):
    """Keep the emulator API's fresh, writable output contract."""
    out = Path(out).resolve()
    if out.exists():
        raise ValueError('select a fresh emulator build output')
    if target != read(driver.MODS / 'targets' / f'{request.target}.json'):
        raise ValueError('ARM32 emulator target changed before building')
    generation = build(request, driver=driver)
    out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=out.parent, prefix='.arm32-emulator-') as temporary:
        staged = Path(temporary) / 'publish'
        clone_generation(generation, staged)
        staged.rename(out)
    return read(out / MEMBERS[0])
