"""mod.py's emulator-only ARM32 C backend; never emits stock image files."""
import io
import json
from pathlib import Path
import shlex
import struct

from elftools.elf.elffile import ELFFile

from decomp.tools import build_cpu, build_toolchain
from decomp.tools.mod_arm32_calls import backend_policy,call_site,call_word,encoded_call
from decomp.tools.mod_arm32_layout import instruction_ranges, verify_merge_remap, owned_state as elf_owned_state, verify_owned_state
from decomp.tools.mod_arm32_elf import inspect, object_facts, branch, branch_destination, materialize, METADATA, validate_mov_word
from decomp.tools.mod_arm32_sources import SourceSpan, Sources, admit_dat, digest, disjoint, interval, validate_bindings

INCLUDE_ENVIRONMENT = ('CPATH', 'C_INCLUDE_PATH', 'CPLUS_INCLUDE_PATH', 'OBJC_INCLUDE_PATH',
    'OBJCPLUS_INCLUDE_PATH', 'INCLUDE', 'SDKROOT', 'CLANG_CONFIG_FILE_SYSTEM_DIR',
    'CLANG_CONFIG_FILE_USER_DIR', 'CCC_OVERRIDE_OPTIONS', 'COMPILER_PATH', 'GCC_EXEC_PREFIX')


def compiler_environment(environment):
    return {key:value for key,value in environment.items() if key not in INCLUDE_ENVIRONMENT}


def dependency_tokens(text):
    """Parse Clang's Make dependency escaping, not shell quoting."""
    result, word, index = [], [], 0
    while index < len(text):
        char = text[index]
        if char == '\\':
            index += 1
            if index == len(text):
                raise ValueError('truncated dependency escape')
            word.append(text[index])
        elif char == '$':
            index += 1
            if index == len(text) or text[index] != '$':
                raise ValueError('dependency variable expansion is not allowed')
            word.append('$')
        elif char == '#':
            break
        elif char.isspace():
            if word:
                result.append(''.join(word))
                word = []
        else:
            word.append(char)
        index += 1
    if word:
        result.append(''.join(word))
    return result


def validate_dependencies(raw, obj, admitted, cwd):
    text = raw.decode().replace('\\\r\n', ' ').replace('\\\n', ' ')
    escaped, colon = False, None
    for index, char in enumerate(text):
        if escaped:
            escaped = False
        elif char == '\\':
            escaped = True
        elif char == ':':
            colon = index
            break
    if colon is None:
        raise ValueError('missing compiler dependency target')
    resolve = lambda p: (Path(cwd)/p).resolve()
    targets = dependency_tokens(text[:colon])
    if len(targets) != 1 or resolve(targets[0]) != Path(obj).resolve():
        raise ValueError('compiler dependency target mismatch')
    actual = {resolve(p) for p in dependency_tokens(text[colon+1:])}
    expected = {Path(p).resolve():h for p,h in admitted.items()}
    if actual != set(expected):
        raise ValueError('compiler used unlisted or missing headers')
    if any(digest(path.read_bytes()) != h for path,h in expected.items()):
        raise ValueError('admitted compiler input changed')
    return [dict(file=str(p), sha256=expected[p]) for p in sorted(actual)]


def select_backend(target, mode):
    selected = target.get('backend') == 'arm32-emulator'
    if selected and (mode != 'emulator' or target.get('supported_modes') != ['emulator']
                     or target.get('arch') != 'arm32' or target.get('abi') != 'aapcs32-le'
                     or target.get('hook_record_version') != 1):
        raise ValueError('ARM32 target supports emulator mode/base AAPCS32 only')
    return selected


def registered_record(entry):
    """Pin exact registered JSON bytes, excluding only loader-owned `_dir`."""
    from tools import firmware_registry as registry
    path = Path(entry['_dir'])/'firmware.json'
    body = path.read_bytes()
    if registry.record(path.parent) != {key: value for key, value in entry.items() if key != '_dir'}:
        raise ValueError('registered firmware record changed during admission')
    return path, body


def load_sources(target, root):
    from tools import firmware_registry as registry
    entry = registry.load(target['firmware'])
    registry_path, registry_bytes = registered_record(entry)
    if target['firmware_sha256'] != entry['source']['sha256']:
        raise ValueError('target firmware source identity differs')
    path = registry.source_path(entry)
    data = path.read_bytes()
    sources = admit_dat(data, entry['source']['sha256'], entry['source']['size'], target['source_windows'])
    spans = list(sources.spans)
    input_files = [(str(registry_path), digest(registry_bytes)), (str(path), entry['source']['sha256'])]
    units = target.get('registry_units', [])
    if len(set(units)) != len(units):
        raise ValueError('duplicate selected registry unit')
    for unit in units:
        manifest_path = registry.unit_path(entry, 'mapped', unit)/'manifest.json'
        mapping = registry.mapped_manifest(entry, unit=unit)
        manifest_bytes = manifest_path.read_bytes()
        if json.loads(manifest_bytes) != mapping:
            raise ValueError('registry unit manifest changed during admission')
        input_files.append((str(manifest_path), digest(manifest_bytes)))
        if mapping['source_sha256'] != sources.firmware_sha256:
            raise ValueError('registry unit belongs to another original DAT')
        for section in mapping['sections']:
            source = registry.relative_registry_path(section['file'])
            body = source.read_bytes()
            if len(body) != section['size'] or digest(body) != section['sha256']:
                raise ValueError('registry unit bytes differ')
            spans.append(SourceSpan(unit+':'+section['name'], section['address'], body))
            input_files.append((str(source), section['sha256']))
    sources = Sources(sources.firmware_sha256, spans, input_files=input_files)
    binding_path = root / target['bindings']['file']
    body = binding_path.read_bytes()
    if digest(body) != target['bindings']['sha256']:
        raise ValueError('reviewed binding file changed')
    bindings = validate_bindings(sources, json.loads(body)['bindings'])
    return entry, sources, bindings


def linker_script(objects, inspections, arena, bindings):
    """Retain input sections separately so original relocations stay auditable."""
    base, size = arena
    lines = ['OUTPUT_FORMAT(elf32-littlearm)',
             'PHDRS { code PT_LOAD FLAGS(5); ro PT_LOAD FLAGS(4); data PT_LOAD FLAGS(6); }',
             'SECTIONS {', f'. = {base:#x};']
    maps = {}
    for prefix, segment in (('.text', 'code'), ('.rodata', 'ro'), ('.data', 'data'), ('.bss', 'data')):
        lines.append('. = ALIGN(4096);')
        for i, (obj, (elf, _, _)) in enumerate(zip(objects, inspections)):
            for index, section in enumerate(elf.iter_sections()):
                if section['sh_size'] and (section.name == prefix or section.name.startswith(prefix+'.')):
                    output = f'{prefix}.input_{i}_{index}'
                    maps[i, index] = output
                    lines.append(f'{output} : {{ KEEP({json.dumps(Path(obj).as_posix())}({section.name})) }} :{segment}')
        if prefix == '.rodata':
            lines.append('.ARM.exidx : { *(.ARM.exidx*) } :ro')
    lines += [f'ASSERT(. <= {base+size:#x}, "emulator arena overflow")',
              '.x70mod.hooks 0x7f000000 : { KEEP(*(.x70mod.hooks)) } :NONE',
              '.x70mod.strings : { KEEP(*(.x70mod.strings)) } :NONE',
              '.ARM.attributes 0 : { KEEP(*(.ARM.attributes)) } :NONE',
              '/DISCARD/ : { *(.comment .note.GNU-stack .llvm_addrsig) *(.x70mod.stack_recursion) *(.x70mod.stack_task) }', '}']
    return '\n'.join(lines)+'\n', maps


def validate_relocated_words(objects, facts, final, maps, bindings):
    """Use original relocation addends, not linker-substituted thunk targets."""
    final_symbols = {s.name: s['st_value'] for s in final.get_section_by_name('.symtab').iter_symbols() if s.name}
    metadata_offsets = {name: 0 for name in METADATA}
    final_functions={s.name:dict(address=s['st_value'],size=s['st_size'],section=s['st_shndx']) for s in final.get_section_by_name('.symtab').iter_symbols() if s['st_info']['type']=='STT_FUNC'}
    final_ranges=instruction_ranges(final,final_functions,final=True)
    remap_receipts=[]
    for i, (body, fact) in enumerate(zip(objects, facts)):
        elf = ELFFile(io.BytesIO(body))
        symbols = elf.get_section_by_name('.symtab')
        verify_owned_state(elf,fact.get('owned_state',[]),final,maps,i)
        merged={}
        for section_index in fact['merge_sections']:
            output=final.get_section_by_name(maps[(i,section_index)])
            merged[section_index],receipts=verify_merge_remap(elf,section_index,final,output)
            remap_receipts.append(dict(object=i,section=section_index,objects=receipts))
        for name,function in fact['functions'].items():
            output=final.get_section_by_name(maps[(i,function['section'])])
            expected=[[output['sh_addr']+a,output['sh_addr']+z] for a,z in fact['executable_ranges'][name]]
            if final_ranges.get(name)!=expected:
                raise ValueError('linker changed original ARM/data mappings')
        for relocations in elf.iter_sections():
            if relocations['sh_type'] != 'SHT_REL':
                continue
            source = elf.get_section(relocations['sh_info'])
            if source.name.startswith('.ARM.exidx'):
                continue  # Validated cantunwind entries, separately bounded below.
            if source.name in METADATA:
                out = final.get_section_by_name(source.name)
                source_at = out['sh_addr']+metadata_offsets[source.name]
            else:
                name = maps.get((i, relocations['sh_info']))
                out = final.get_section_by_name(name) if name else None
                if out is None:
                    raise ValueError('relocation source was discarded/replaced')
                source_at = out['sh_addr']
            for r in relocations.iter_relocations():
                offset = r['r_offset']
                destination=None
                symbol = symbols.get_symbol(r['r_info_sym'])
                if symbol['st_info']['bind'] == 'STB_LOCAL' and isinstance(symbol['st_shndx'], int):
                    local_section = elf.get_section(symbol['st_shndx'])
                    if local_section.name in METADATA:
                        destination = final.get_section_by_name(local_section.name)
                        target = destination['sh_addr']+metadata_offsets[local_section.name]+symbol['st_value']
                    else:
                        section_name = maps.get((i, symbol['st_shndx']))
                        destination = final.get_section_by_name(section_name) if section_name else None
                        if destination is None:
                            raise ValueError('unsupported local relocation target')
                        if symbol['st_shndx'] in merged:
                            if symbol['st_info']['type']!='STT_OBJECT' or symbol['st_value'] not in merged[symbol['st_shndx']]:
                                raise ValueError('merge relocation lost exact object identity')
                            target=merged[symbol['st_shndx']][symbol['st_value']]
                        else:
                            target = destination['sh_addr']+symbol['st_value']
                elif symbol.name not in final_symbols:
                    # Section symbols are resolved by retained section identity.
                    section_name = maps.get((i, symbol['st_shndx']))
                    destination = final.get_section_by_name(section_name) if section_name else None
                    if destination is None:
                        raise ValueError('unsupported anonymous relocation target')
                    target = destination['sh_addr']+symbol['st_value']
                else:
                    target = final_symbols[symbol.name]
                old = struct.unpack_from('<I', source.data(), offset)[0]
                output_offset = source_at-out['sh_addr']+offset
                new = struct.unpack_from('<I', out.data(), output_offset)[0]
                site = source_at+offset
                if r['r_info_type'] == 2:
                    if new != (target+old) & 0xffffffff:
                        raise ValueError('ABS32 destination/addend changed')
                elif r['r_info_type'] in (43,44):
                    imported=bindings.get(symbol.name)
                    if symbol['st_shndx']=='SHN_UNDEF':
                        if (imported is None or imported['kind']!='data-word' or imported.get('address_only') is not True
                                or target!=imported['address']):
                            raise ValueError('final MOV immutable import address changed')
                    elif (destination is None or destination['sh_flags'] not in (2,0x12,3)
                            or not destination['sh_addr'] <= target < target+symbol['st_size'] <= destination['sh_addr']+destination['sh_size']):
                        raise ValueError('final MOV target escaped its retained owned object')
                    validate_mov_word(old,new,r['r_info_type'],target)
                elif r['r_info_type'] in (28, 29):
                    destination = target+branch_destination(0, old)
                    branch(site, destination)  # No automatic range-extension islands.
                    if symbol.name in final_ranges and not any(a<=destination<z for a,z in final_ranges[symbol.name]):
                        raise ValueError('linked branch target is not mapped ARM code')
                    if branch_destination(site, new) != destination or old & 0xff000000 != new & 0xff000000:
                        raise ValueError('linker changed branch destination/opcode or inserted a thunk')
                else:
                    raise ValueError('unsupported loaded relocation')
        for name in METADATA:
            section = elf.get_section_by_name(name)
            if section:
                metadata_offsets[name] += section['sh_size']
    allowed_targets = [(v['st_value'], v['st_value']+v['st_size'])
                       for v in final.get_section_by_name('.symtab').iter_symbols()
                       if v['st_info']['type'] == 'STT_FUNC']
    for section in final.iter_sections():
        if section.name.startswith('.ARM.exidx'):
            for offset in range(0, section['sh_size'], 8):
                word = struct.unpack_from('<I', section.data(), offset)[0] & 0x7fffffff
                if word & 0x40000000:
                    word -= 0x80000000
                destination = section['sh_addr']+offset+word
                if not any(a <= destination <= z for a, z in allowed_targets):
                    raise ValueError('exidx references unknown executable extent')

    return remap_receipts


def admit_items(specs, target_name, m):
    items = [m.load_mod(spec) for spec in specs]
    module_pins = {}
    if len({i['name'] for i in items}) != len(items):
        raise ValueError('duplicate module')
    for item in items:
        module_file = item['directory']/'mod.json'
        module_bytes = module_file.read_bytes()
        if json.loads(module_bytes) != item['meta']:
            raise ValueError('module descriptor changed during admission')
        module_pins[str(module_file)] = digest(module_bytes)
        if (target_name not in item['meta'].get('targets', []) or item['libs'] or item['flags']
                or item['meta'].get('architecture_flags') or item['meta'].get('options')
                or (item['directory']/'assets.json').exists()
                or any(p.suffix != '.c' for p in item['sources'])):
            raise ValueError('initial ARM32 backend requires opted-in plain C without libraries/flags/assets/options')
        errors = m.lint_mod(item)
        if errors:
            raise ValueError('\n'.join(errors))
    return items, module_pins


def declaration_headers(header):
    return (header, *map(header.with_name, ('fm_mod_declarations.h', 'fm_hook.h', 'fm_arm32_entry_words.h')))


def build_input_pins(m, target, target_name, cc, ld, sources, module_pins):
    inputs = {str(path): digest(path.read_bytes())
              for path in (*declaration_headers(m.HEADER), cc, ld)}
    inputs.update(sources.input_files)
    inputs.update(module_pins)
    for path in [Path(__file__), Path(build_cpu.__file__), Path(build_toolchain.__file__),
                 Path(m.__file__), m.MODS/'targets'/f'{target_name}.json', m.ROOT/target['bindings']['file'],
                 Path(__file__).with_name('mod_arm32_elf.py'), Path(__file__).with_name('mod_arm32_sources.py'), Path(__file__).with_name('mod_arm32_layout.py'), Path(__file__).with_name('mod_arm32_calls.py')]:
        inputs[str(path)] = digest(path.read_bytes())
    if json.loads((m.MODS/'targets'/f'{target_name}.json').read_bytes()) != target:
        raise ValueError('target changed during source admission')
    inputs[str(m.ROOT/target['bindings']['file'])] = target['bindings']['sha256']
    return inputs


def compile_flags(cpu, build_mode, m):
    flags = [*cpu.compiler_arguments, *shlex.split(cpu.flags+' '+cpu.defaults),
             *shlex.split(m.compiler_mode_flags(build_mode, 'arm32')), '-std=c11', '-ffreestanding',
             '-fno-builtin', '-fno-common', '-fno-pic', '-fno-pie', '-fno-unwind-tables',
             '-fno-asynchronous-unwind-tables', '-ffunction-sections', '-fdata-sections',
             '-Wall', '-Wextra', '-Werror', '-nostdinc', '-DX70MOD_MODE_EMULATOR']
    return flags


def binding_header(bindings):
    headers = ['_Static_assert(sizeof(void*)==4 && sizeof(long)==4 && sizeof(int)==4, "AAPCS32");']
    headers += [b['prototype'] for b in bindings.values() if b['kind'] == 'function']
    headers += ['extern const unsigned int '+b['name']+';' for b in bindings.values() if b['kind'] == 'data-word']
    return '\n'.join(headers)+'\n'


def compile_facts(body, dependency_bytes, dependencies, bindings, arena, policy):
    fact = object_facts(body, bindings, arena,hook_kinds=policy['hooks'],allow_state=policy['owned_state'],allow_imports=policy['immutable_address_imports'])
    fact['dependencies'] = dependencies
    fact['dependency_file_sha256'] = digest(dependency_bytes)
    fact['dependency_file_text'] = dependency_bytes.decode()
    return fact


def record_definitions(defined, fact, owner, object_index):
    for name in fact['functions']:
        if name in defined:
            raise ValueError('duplicate/aliased compiled function')
        defined[name] = dict(mod=owner, object=object_index, section='.text.'+name)


def link_arguments(ld, cpu, script, output, objects, bindings, defined):
    provides = [f'--defsym={b["name"]}={b["address"]:#x}' for b in bindings.values() if b['name'] not in defined]
    return [ld, *cpu.linker_arguments, '--emit-relocs', '--no-relax', '-T', script,
            '--entry=0', *provides, '-o', output, *objects]


def arena_bounds(target, sources=None):
    arena = target['arena']['address'], target['arena']['size']
    interval(*arena)
    if arena[0] % 4096 or arena[1] != 65536 or arena[0]+arena[1] > target['isolated_ram_size']:
        raise ValueError('invalid isolated emulator arena')
    if sources is not None:
        disjoint([interval(s.address, len(s.data)) for s in sources.spans]+[interval(*arena)])
    return arena


def verify_link(body, object_bytes, facts, owners, defined, maps, arena, bindings, sources,
                inputs, entry, target, target_name, policy, cpu, flags, commands,
                removed_environment, m):
    """Apply the emulator-only ELF, relocation and original-byte proofs."""
    elf, functions, loads = inspect(body, final=True, arena=arena)
    if set(functions) != set(defined):
        raise ValueError('unowned/discarded/thunk executable function')
    merge_remaps=validate_relocated_words(object_bytes, facts, elf, maps, bindings)
    hooks, strings = (elf.get_section_by_name(n) for n in ('.x70mod.hooks', '.x70mod.strings'))
    if hooks is None or strings is None:
        raise ValueError('module must declare a standard hook record')
    records = m.parse_records((hooks['sh_addr'], hooks.data()), (strings['sh_addr'], strings.data()), owners)
    named = [name for f in facts for name in f['hook_bindings']]
    if len(named) != len(records):
        raise ValueError('record ownership changed at link')
    call_hooks=[]
    for r, name in zip(records, named):
        if r['kind']==3:
            binding=bindings[name]
            if binding.get('address_only') is True:raise ValueError('address-only imports cannot authorize WORD hooks')
            if r['address']!=binding['address']:raise ValueError('WORD address differs from exact named data binding')
            r['binding']=name
        else:
            if r['name']!=name or r['value']!=functions[name]['address'] or defined[name]['mod']!=r['mod']:
                raise ValueError('hook callback does not target declaring module function')
            if r['kind']==4:r['binding']=name
            elif r['kind']==8:
                site=encoded_call(sources,bindings,r['address'],r['expected'])
                hook=dict(**site,callback=name,target=r['value']);call_hooks.append(hook)
                r.update(kind=1,address=site['address'],expected=site['old'],binding=site['caller'],semantic_site=site)
            else:raise ValueError('unsupported linked hook kind')
    if any(n in bindings and not any(r['kind'] == 4 and r['name'] == n for r in records) for n in defined):
        raise ValueError('stock function definition requires FM_OVERRIDE')
    ends = {b['address']: b['address']+b['size'] for b in bindings.values() if b['kind'] == 'function'}
    overrides = m.plan_overrides(records, defined, {n:b['address'] for n,b in bindings.items()}, ends,
                                 {n:f['size'] for n,f in functions.items()}, 'emulator', False)
    for record in records:
        if record['kind'] == 4:
            record['stock_address'] = bindings[record['binding']]['address']
    from decomp.tools import mod_phase
    mod_phase.hook_phases(body, records, mod_phase.phase_ranges(entry, infer_kernel_bss=False))
    extents = [interval(o['stock'], o['extent']) for o in overrides]
    disjoint(extents)
    if any(r['kind'] in (1,3) and any(a <= r['address'] < z for a,z in extents) for r in records):
        raise ValueError('WORD conflicts with full original override extent')
    words = m.plan_words(records, overrides, sources.word, lambda a: hex(a))
    for w in words:
        record = next(r for r in records if (r['address'] if r['kind'] in (1,3) else bindings[r['binding']]['address']) == w['address'])
        w['binding'] = record['binding']
        w['source_span_id'] = sources.owner(w['address'], 4).identifier
        w.update(phase=record['phase'], site_kind=record['site_kind'])
    regions = []
    region = materialize(loads, arena[0])
    sections = []
    for section in elf.iter_sections():
        if section['sh_size'] and section['sh_flags'] & 2 and section.name not in METADATA:
            sections.append(dict(name=section.name, address=section['sh_addr'], size=section['sh_size'], flags=section['sh_flags']))
    if region:
        regions.append(dict(file='region.bin', address=arena[0], size=len(region), sha256=digest(region)))
    manifest = dict(schema='arm32-emulator-mod.v1', backend='arm32-emulator', mode='emulator',
        live_safe=False, ready_for_hardware=False, arch='arm32', abi='aapcs32-le', hook_record_version=1,
        target=target_name, firmware_sha256=sources.firmware_sha256,
        registry_entry_sha256=inputs[str(Path(entry['_dir'])/'firmware.json')],
        arena=dict(address=arena[0], size=arena[1], basis='Isolated caller only; no camera placement'),
        sources=sources.identities(), source_windows=target['source_windows'], bindings=list(bindings.values()),
        regions=regions, sections=sections, words=words,
        overrides=[dict(name=o['name'], stock=o['stock'], address=functions[o['name']]['address'],
                        size=functions[o['name']]['size'], phase=next(r['phase'] for r in records
                            if r['kind'] == 4 and r['name'] == o['name'])) for o in overrides],
        emulator_policy=policy, call_hooks=call_hooks, owned_state=elf_owned_state(elf,final=True),
        functions=functions, executable_ranges=instruction_ranges(elf,functions,final=True), merge_remaps=merge_remaps, elf_sha256=digest(body), input_sha256=inputs, cpu_profile=cpu.identifier,
        objects=[dict(sha256=digest(b), owner=owner[0], facts=f)
                 for b, owner, f in zip(object_bytes, owners, facts)],
        compile_flags=flags, commands=commands,
        include_environment_removed=removed_environment,
        limits=['Original source windows are static interpretations, not active-bank/full-boot evidence',
                'Integer C proof does not qualify arbitrary VFP/NEON use'])
    return manifest, region


def write_artifact(directory, manifest, body, region):
    directory.mkdir()
    (directory/'mods.elf').write_bytes(body)
    if region:
        (directory/'region.bin').write_bytes(region)
    (directory/'emulator-mod.json').write_text(json.dumps(manifest, indent=2)+'\n')


def load_artifact(directory, originals, *, backing, reserved=()):
    """Verify actual ELF/region files before pure application preparation.

    Structural integrity and actual original-byte authority are checked here;
    authenticity of the authored C still requires the reviewed input hashes.
    """
    from decomp.tools.mod_arm32_sources import prepare_application, validate_capabilities
    directory = Path(directory).resolve()
    manifest = json.loads((directory/'emulator-mod.json').read_bytes())
    validate_capabilities(manifest)
    if 'executable_ranges' not in manifest:
        raise ValueError('artifact lacks mapped executable ranges; rebuild with the current builder or use its pinned loader')
    def read(name):
        path = (directory/name).resolve()
        if path.parent != directory or path.name != name:
            raise ValueError('artifact path escapes its directory')
        return path.read_bytes()
    body = read('mods.elf')
    if digest(body) != manifest['elf_sha256']:
        raise ValueError('artifact ELF hash changed')
    arena = manifest['arena']['address'], manifest['arena']['size']
    elf, functions, loads = inspect(body, final=True, arena=arena)
    if functions != manifest['functions']:
        raise ValueError('artifact function extents changed')
    if instruction_ranges(elf,functions,final=True)!=manifest['executable_ranges']:
        raise ValueError('artifact mapped executable ranges changed')
    expected = materialize(loads, arena[0])
    regions = [read(r['file']) for r in manifest['regions']]
    if ((expected and (len(regions) != 1 or regions[0] != expected or manifest['regions'][0]['address'] != arena[0]))
            or (not expected and regions)):
        raise ValueError('artifact region differs from ELF materialization')
    policy=backend_policy(manifest.get('emulator_policy'))
    state=elf_owned_state(elf,final=True)
    if state!=manifest.get('owned_state',[]) or (state and not policy['owned_state']):
        raise ValueError('artifact owned RW object extents/permissions changed')
    bindings = validate_bindings(originals, manifest['bindings'])
    hooks, strings = (elf.get_section_by_name(n) for n in ('.x70mod.hooks', '.x70mod.strings'))
    if hooks is None or strings is None or hooks['sh_size'] % 20:
        raise ValueError('missing/malformed standard hook records')
    declarations, overrides, call_hooks = [], [], []
    symbols = {s.name:s['st_value'] for s in elf.get_section_by_name('.symtab').iter_symbols() if s.name}
    for offset in range(0, hooks['sh_size'], 20):
        kind, address, value, old, pointer = struct.unpack_from('<5I', hooks.data(), offset)
        at = pointer-strings['sh_addr']
        text = strings.data()
        if not 0 <= at < len(text) or b'\0' not in text[at:]:
            raise ValueError('invalid hook record name')
        name = text[at:text.index(b'\0', at)].decode()
        if kind not in policy['hooks']:raise ValueError('artifact hook lacks target opt-in')
        if kind == 3:
            matches = [b for b in bindings.values() if b['kind'] == 'data-word' and b['address'] == address and b.get('address_only') is not True]
            if len(matches) != 1:
                raise ValueError('artifact WORD lacks exact original data binding')
            binding = matches[0]['name']
            if symbols.get(binding) != address:
                raise ValueError('WORD lacks its actual named ELF source symbol')
            declarations.append((address, old, value, 'word', binding))
        elif kind == 4:
            if (address or old or name not in functions or name not in bindings
                    or value != functions[name]['address'] or bindings[name]['kind'] != 'function'):
                raise ValueError('artifact OVERRIDE is not its actual ARM function')
            b = bindings[name]
            declarations.append((b['address'], originals.word(b['address']), branch(b['address'], value), 'override-entry', name))
            overrides.append(dict(name=name, stock=b['address'], address=value, size=functions[name]['size']))
        elif kind==8:
            if name not in functions or value!=functions[name]['address']:
                raise ValueError('artifact CALL callback is not an actual owned ARM function')
            site=encoded_call(originals,bindings,address,old)
            if symbols.get(site['caller'])!=bindings[site['caller']]['address'] or symbols.get(site['callee'])!=bindings[site['callee']]['address']:
                raise ValueError('CALL original symbol identity changed')
            call_hooks.append(dict(**site,callback=name,target=value))
            declarations.append((site['address'],site['old'],call_word(site,value),'bl',site['caller']))
        else:
            raise ValueError('unsupported artifact hook kind')
    actual = [(w['address'], w['old'], w['new'], w['kind'], w['binding']) for w in manifest['words']]
    if sorted(actual) != sorted(declarations) or overrides != manifest['overrides'] or call_hooks!=manifest.get('call_hooks',[]):
        raise ValueError('artifact word/override plan differs from ELF declarations')
    return prepare_application(manifest, originals, regions, backing=backing, reserved=reserved)
