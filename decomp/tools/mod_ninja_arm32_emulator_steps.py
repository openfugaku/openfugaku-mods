"""Admission, relocation planning, and publication proofs for ARM32 Ninja."""
import json
from pathlib import Path
import tempfile
from types import SimpleNamespace
import sys

from decomp.tools import build_cpu, mod, mod_arm32
from decomp.tools import mod_ninja_arm32_emulator as graph
from decomp.tools.mod_ninja_link import _response
from decomp.tools.ninja_artifacts import replace_verified_tree
from decomp.tools.ninja_graph import write_if_changed
from tools import firmware_registry as registry


def driver(recipe):
    context = SimpleNamespace(**vars(mod))
    for key, value in recipe['driver'].items():
        setattr(context, key, value if key == '__file__' else Path(value))
    return context


def stamp(path):
    info = path.stat()
    return info.st_dev, info.st_ino, info.st_mtime_ns, info.st_ctime_ns, info.st_size


def input_stamps(paths):
    return {Path(path): stamp(Path(path)) for path in paths}


def unchanged(stamps):
    if any(stamp(path) != value for path, value in stamps.items()):
        raise ValueError('ARM32 emulator build input changed before publication')


def admit(out, request, header):
    recipe = graph.read(request)
    m = driver(recipe)
    target = graph.read(recipe['target_file'])
    if not mod_arm32.select_backend(target, 'emulator'):
        raise ValueError('target does not select the ARM32 emulator backend')
    pins = [*recipe['stock'], recipe['target_file'], m.ROOT / target['bindings']['file'],
            *mod_arm32.declaration_headers(m.HEADER), recipe['cc'], recipe['ld'], *graph.POLICY]
    stamps = input_stamps(pins)
    entry, sources, bindings = mod_arm32.load_sources(target, m.ROOT)
    if list(map(str, graph.stock_paths(target, entry))) != recipe['stock']:
        raise ValueError('ARM32 emulator stock inventory changed; rerun the mod build')
    arena = mod_arm32.arena_bounds(target, sources)
    policy = mod_arm32.backend_policy(target.get('emulator_policy'))
    cpu = build_cpu.for_emulator_mod(entry)
    inputs = mod_arm32.build_input_pins(m, target, recipe['target'], Path(recipe['cc']), Path(recipe['ld']), sources, {})
    inputs.update((str(path), mod_arm32.digest(path.read_bytes())) for path in graph.POLICY)
    unchanged(stamps)
    write_if_changed(header, mod_arm32.binding_header(bindings))
    graph.save(out, dict(request=recipe, target=target, entry=dict(entry, _dir=str(entry['_dir'])), bindings=bindings,
                         arena=arena, policy=policy, cpu=cpu.identifier, input_sha256=inputs))


def configuration(request):
    recipe = graph.read(request)
    m = driver(recipe)
    checked = graph.read(recipe['checked'])
    checked['entry']['_dir'] = Path(checked['entry']['_dir'])
    target = graph.read(recipe['target_file'])
    if not mod_arm32.select_backend(target, 'emulator'):
        raise ValueError('target does not select the ARM32 emulator backend')
    if (target != checked['target'] or recipe['driver'] != checked['request']['driver']
            or any(recipe[key] != checked['request'][key] for key in ('target', 'target_file', 'cc', 'ld'))):
        raise ValueError('ARM32 emulator configuration changed; rerun the mod build')
    cpu = build_cpu.for_emulator_mod(checked['entry'])
    if recipe['flags'] != mod_arm32.compile_flags(cpu, recipe['build_mode'], m):
        raise ValueError('ARM32 emulator compiler profile changed; rerun the mod build')
    items, module_pins = mod_arm32.admit_items(recipe['specs'], recipe['target'], m)
    inventory = [(item['name'], str(source)) for item in items for source in item['sources']]
    if inventory != [(row['owner'], row['source']) for row in recipe['objects']]:
        raise ValueError('ARM32 emulator source inventory changed; rerun the mod build')
    return recipe, m, target, checked, cpu, module_pins


def compile_plan(out, request, script, response):
    recipe, m, _, checked, cpu, module_pins = configuration(request)
    bindings, arena, policy = checked['bindings'], checked['arena'], checked['policy']
    facts, defined, inspections, object_hashes = [], {}, [], []
    for index, row in enumerate(recipe['objects']):
        obj, staged, depfile = (Path(row[key]) for key in ('object', 'staged', 'depfile'))
        admitted = staged_inputs(m, obj, staged)
        if (obj.parent / graph.BINDING_HEADER).read_text() != mod_arm32.binding_header(bindings):
            raise ValueError('staged ARM32 binding header differs from admitted bindings')
        dependency = depfile.read_bytes()
        dependencies = mod_arm32.validate_dependencies(dependency, obj, admitted, obj.parent)
        body = obj.read_bytes()
        fact = mod_arm32.compile_facts(body, dependency, dependencies, bindings, arena, policy)
        mod_arm32.record_definitions(defined, fact, row['owner'], index)
        inspections.append(mod_arm32.inspect(body))
        facts.append(fact)
        object_hashes.append(mod_arm32.digest(body))
    objects = [Path(row['object']) for row in recipe['objects']]
    text, maps = mod_arm32.linker_script(objects, inspections, arena, bindings)
    argv = mod_arm32.link_arguments(Path(recipe['ld']), cpu, script, out.parent / 'linked.elf.tmp',
                                   objects, bindings, defined)
    driver_args = list(cpu.linker_arguments[:2])
    if driver_args != ['-flavor', 'gnu'] or list(map(str, argv[1:3])) != driver_args:
        raise ValueError('ARM32 emulator needs the GNU LLD driver')
    has_region = any(section['sh_size'] and section['sh_flags'] & 2 and section.name not in mod_arm32.METADATA
                     for elf, _, _ in inspections for section in elf.iter_sections())
    write_if_changed(script, text)
    write_if_changed(response, _response(tuple(map(str, argv[3:]))))
    graph.save(out, dict(facts=facts, defined=defined, maps=[(*key, name) for key, name in maps.items()],
                         objects_sha256=object_hashes, module_pins=module_pins,
                         link_driver_args=driver_args, members=list(graph.MEMBERS if has_region else graph.MEMBERS[:2])))


def staged_inputs(m, obj, staged):
    headers = mod_arm32.declaration_headers(m.HEADER)
    paths = (staged, *(obj.parent / path.name for path in headers), obj.parent / graph.BINDING_HEADER)
    return {str(path): mod_arm32.digest(path.read_bytes()) for path in paths}


def receipt(path, argv):
    return dict(argv=list(map(str, argv)), exit_code=0,
                stdout=path.with_suffix('.stdout').read_text(errors='replace'),
                stderr=path.with_suffix('.stderr').read_text(errors='replace'))


def verify(out, request, planned, linked, directory):
    recipe, m, target, checked, cpu, module_pins = configuration(request)
    plan = graph.read(planned)
    pins = [*checked['input_sha256'], *module_pins, *(row['source'] for row in recipe['objects'])]
    stamps = input_stamps(pins)
    entry, sources, bindings = mod_arm32.load_sources(target, m.ROOT)
    arena = mod_arm32.arena_bounds(target, sources)
    policy = mod_arm32.backend_policy(target.get('emulator_policy'))
    if (entry != checked['entry'] or bindings != checked['bindings'] or list(arena) != checked['arena']
            or policy != checked['policy'] or module_pins != plan['module_pins']):
        raise ValueError('ARM32 emulator inputs changed after admission')
    cc, ld = Path(recipe['cc']), Path(recipe['ld'])
    inputs = mod_arm32.build_input_pins(m, target, recipe['target'], cc, ld, sources, module_pins)
    inputs.update((str(path), mod_arm32.digest(path.read_bytes())) for path in graph.POLICY)
    if any(inputs[path] != expected for path, expected in checked['input_sha256'].items()):
        raise ValueError('ARM32 emulator checked input changed after admission')
    object_bytes, facts, owners, commands, defined = [], [], [], [], {}
    for index, row in enumerate(recipe['objects']):
        obj, source, staged = (Path(row[key]) for key in ('object', 'source', 'staged'))
        inputs[str(source)] = mod_arm32.digest(source.read_bytes())
        admitted = staged_inputs(m, obj, staged)
        if (admitted[str(staged)] != inputs[str(source)]
                or any(admitted[str(obj.parent / header.name)] != inputs[str(header)]
                       for header in mod_arm32.declaration_headers(m.HEADER))
                or (obj.parent / graph.BINDING_HEADER).read_text() != mod_arm32.binding_header(bindings)):
            raise ValueError('staged ARM32 compiler inputs differ from original sources')
        dependency = Path(row['depfile']).read_bytes()
        dependencies = mod_arm32.validate_dependencies(dependency, obj, admitted, obj.parent)
        body = obj.read_bytes()
        fact = mod_arm32.compile_facts(body, dependency, dependencies, bindings, arena, policy)
        if mod_arm32.digest(body) != plan['objects_sha256'][index] or json.loads(json.dumps(fact)) != plan['facts'][index]:
            raise ValueError('ARM32 link object changed after planning')
        mod_arm32.record_definitions(defined, fact, row['owner'], index)
        object_bytes.append(body)
        facts.append(fact)
        owners.append((row['owner'], fact['hook_bytes']))
        commands.append(receipt(Path(row['logs']), row['compile']))
    if defined != plan['defined']:
        raise ValueError('ARM32 executable definitions changed after planning')
    commands.append(receipt(directory.parent / 'link', [ld, *plan['link_driver_args'], '@' + str(directory.parent / 'link.rsp')]))
    body = linked.read_bytes()
    manifest, region = mod_arm32.verify_link(body, object_bytes, facts, owners, defined,
        {(i, j): name for i, j, name in plan['maps']}, arena, bindings, sources, inputs,
        entry, target, recipe['target'], policy, cpu, recipe['flags'], commands,
        recipe['removed_environment'], m)
    if ('region.bin' in plan['members']) != bool(region):
        raise ValueError('ARM32 linked region differs from admitted program sections')
    if any(mod_arm32.digest(Path(path).read_bytes()) != expected for path, expected in module_pins.items()):
        raise ValueError('module descriptor changed before publication')
    unchanged(stamps)
    with tempfile.TemporaryDirectory(dir=directory.parent, prefix='.verify-') as temporary:
        staged = Path(temporary) / 'artifact'
        mod_arm32.write_artifact(staged, manifest, body, region)
        sibling = Path(temporary).with_name(Path(temporary).name + '-tree')
        staged.rename(sibling)
        replace_verified_tree(sibling, directory)


if __name__ == '__main__':
    action, *arguments = sys.argv[1:]
    {'admit': admit, 'plan': compile_plan, 'verify': verify}[action](*map(Path, arguments))
