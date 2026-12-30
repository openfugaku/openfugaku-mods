"""Restrictive ARM32 ELF admission for emulator mods, independent of a board."""
import io
import struct

from elftools.elf.elffile import ELFFile
from elftools.common.exceptions import ELFError

from decomp.tools.mod_arm32_sources import disjoint, interval
from decomp.tools.build_cpu import ARM32_EMULATOR_ATTRIBUTES
from decomp.tools.mod_arm32_layout import instruction_ranges, merge_objects, mapping_kind, owned_state

RELOCATIONS = {2, 28, 29, 42, 43, 44}  # ABS32, CALL, JUMP24, PREL31, A32 MOVW/MOVT ABS
METADATA = {'.x70mod.hooks', '.x70mod.strings', '.x70mod.hook_phases'}


def materialize(loads, base):
    result = bytearray()
    for segment in sorted(loads, key=lambda s: s['p_vaddr']):
        start = segment['p_vaddr']-base
        end = start+segment['p_memsz']
        result.extend(bytes(max(0, end-len(result))))
        result[start:start+segment['p_filesz']] = segment.data()
    return bytes(result)


def branch(site, destination):
    interval(site, 4)
    interval(destination, 4)
    delta = destination - site - 8
    if site % 4 or destination % 4 or not -(1 << 25) <= delta <= (1 << 25)-4:
        raise ValueError('A32 branch outside aligned +/-32MiB range')
    return 0xea000000 | ((delta // 4) & 0xffffff)


def branch_destination(site, word):
    if word >> 28 == 15 or word & 0x0e000000 != 0x0a000000:
        raise ValueError('not an ARM-state B/BL instruction')
    offset = word & 0xffffff
    if offset & 0x800000:
        offset -= 1 << 24
    return site + 8 + 4*offset


def allowed_section(name):
    return (name in METADATA or name in ('', '.symtab', '.strtab', '.shstrtab',
            '.ARM.attributes', '.comment', '.note.GNU-stack', '.llvm_addrsig')
            or any(name == p or name.startswith(p+'.') for p in
                   ('.text', '.rodata', '.data', '.bss', '.ARM.exidx'))
            or name.startswith('.rel.'))


def inspect(data, *, final=False, arena=None):
    try:
        return _inspect(data, final=final, arena=arena)
    except (ELFError, struct.error) as error:
        raise ValueError('malformed ARM ELF: '+str(error)) from error


def _inspect(data, *, final=False, arena=None):
    elf = ELFFile(io.BytesIO(data))
    names = [s.name for s in elf.iter_sections()]
    if len(names) != len(set(names)):
        raise ValueError('duplicate ELF section names')
    if elf.elfclass != 32 or not elf.little_endian or elf['e_machine'] != 'EM_ARM':
        raise ValueError('requires little-endian ARM ELF32')
    if elf['e_type'] != ('ET_EXEC' if final else 'ET_REL') or elf['e_flags'] >> 24 != 5 or elf['e_flags'] & 0x400:
        raise ValueError('requires EABI5 base AAPCS ARM object/executable')
    attrs = elf.get_section_by_name('.ARM.attributes')
    if attrs is None:
        raise ValueError('missing ARM CPU/ABI attributes')
    values = {}
    for sub in attrs.iter_subsections():
        for scope in sub.iter_subsubsections():
            for attr in scope.iter_attributes():
                if attr.tag in values and values[attr.tag] != attr.value:
                    raise ValueError('conflicting ARM attributes')
                values[attr.tag] = attr.value
    if any(values.get(tag, 0 if tag == 'TAG_ABI_VFP_ARGS' else None) != expected
           for tag, expected in ARM32_EMULATOR_ATTRIBUTES):
        raise ValueError('requires ARMv7-A ARM-state base AAPCS attributes')
    symbols = elf.get_section_by_name('.symtab')
    if symbols is None:
        raise ValueError('missing symbol table')
    functions = {}
    for s in symbols.iter_symbols():
        if s.name.startswith('$t') or s['st_info']['type'] in ('STT_TLS', 'STT_GNU_IFUNC'):
            raise ValueError('Thumb/TLS/IFUNC not supported')
        if s['st_info']['type'] == 'STT_FUNC' and s['st_shndx'] != 'SHN_UNDEF':
            if s['st_value'] % 4 or s['st_size'] <= 0 or s['st_size'] % 4 or s.name in functions:
                raise ValueError('invalid/duplicate ARM function extent')
            section = elf.get_section(s['st_shndx'])
            offset = s['st_value'] - (section['sh_addr'] if final else 0)
            if not section['sh_flags'] & 4 or not 0 <= offset < offset+s['st_size'] <= section['sh_size']:
                raise ValueError('function is not inside executable section')
            functions[s.name] = dict(address=s['st_value'], size=s['st_size'], section=s['st_shndx'])
        if final and s.name and s['st_shndx'] == 'SHN_UNDEF':
            raise ValueError('unresolved final symbol')
    for section in elf.iter_sections():
        if not allowed_section(section.name) or section['sh_flags'] & 0x400:
            raise ValueError('unsupported ELF section: '+section.name)
        if section['sh_type'] not in ('SHT_NULL', 'SHT_PROGBITS', 'SHT_NOBITS', 'SHT_SYMTAB',
                'SHT_STRTAB', 'SHT_REL', 'SHT_ARM_ATTRIBUTES', 'SHT_ARM_EXIDX', 0x6fff4c03):
            raise ValueError('unsupported ELF section type')
        if section['sh_size']:
            expected_flags = None
            for prefix, flags in (('.text', 6), ('.rodata', 2), ('.data', 3), ('.bss', 3), ('.ARM.exidx', 2)):
                if section.name == prefix or section.name.startswith(prefix+'.'):
                    expected_flags = flags
            if section.name in METADATA:
                expected_flags = 2
            if expected_flags is None and section['sh_flags'] & 2:
                raise ValueError('nonprogram section is allocated')
            if expected_flags is not None and section['sh_flags'] & 7 != expected_flags:
                raise ValueError('unexpected program section permissions')
        if section['sh_flags'] & 5 == 5:
            raise ValueError('writable executable section')
        if section['sh_type'] == 'SHT_RELA':
            raise ValueError('ARM RELA not supported')
        if section['sh_type'] == 'SHT_REL':
            for r in section.iter_relocations():
                if r['r_info_type'] not in RELOCATIONS:
                    raise ValueError('unsupported ARM relocation')
        if section.name.startswith('.ARM.exidx') and section['sh_size']:
            raw = section.data()
            if len(raw) % 8 or any(struct.unpack_from('<I', raw, n+4)[0] != 1 for n in range(0, len(raw), 8)):
                raise ValueError('only cantunwind ARM exidx supported')
    loads, exidx_descriptors = [], []
    if final:
        if arena is None:
            raise ValueError('final ELF needs arena')
        lo, hi = interval(*arena)
        for segment in elf.iter_segments():
            if segment['p_type'] == 'PT_ARM_EXIDX':
                exidx_descriptors.append(segment)
                continue
            if segment['p_type'] == 'PT_GNU_STACK' and not segment['p_memsz'] and not segment['p_flags'] & 1:
                continue
            if segment['p_type'] != 'PT_LOAD':
                raise ValueError('unsupported ELF segment')
            if not segment['p_memsz']:
                continue
            a, z = interval(segment['p_vaddr'], segment['p_memsz'])
            alignment = max(1, segment['p_align'])
            if (segment['p_paddr'] != a or not lo <= a < z <= hi
                    or segment['p_filesz'] > segment['p_memsz'] or segment['p_flags'] not in (4, 5, 6)
                    or segment['p_offset']+segment['p_filesz'] > len(data)
                    or alignment & (alignment-1) or a % alignment != segment['p_offset'] % alignment):
                raise ValueError('invalid/outside-arena load segment')
            loads.append(segment)
        disjoint([(s['p_vaddr'], s['p_vaddr']+s['p_memsz']) for s in loads])
        allocated, metadata_ranges = [], []
        for section in elf.iter_sections():
            if not section['sh_size'] or not section['sh_flags'] & 2:
                continue
            a, z = interval(section['sh_addr'], section['sh_size'])
            matches = [s for s in loads if s['p_vaddr'] <= a < z <= s['p_vaddr']+s['p_memsz']]
            if section.name in METADATA:
                if matches or any(a < s['p_vaddr']+s['p_memsz'] and s['p_vaddr'] < z for s in loads):
                    raise ValueError('hook metadata is loaded')
                if not 0x7f000000 <= a < z <= 0x80000000 or section['sh_flags'] & 5:
                    raise ValueError('invalid nonloaded hook metadata')
                metadata_ranges.append((a, z))
                continue
            if len(matches) != 1:
                raise ValueError('section/PT_LOAD disagreement')
            segment = matches[0]
            if (bool(section['sh_flags'] & 4) != bool(segment['p_flags'] & 1)
                    or bool(section['sh_flags'] & 1) != bool(segment['p_flags'] & 2)):
                raise ValueError('section/load permissions disagree')
            if section['sh_type'] != 'SHT_NOBITS':
                expected_offset = segment['p_offset']+a-segment['p_vaddr']
                if section['sh_offset'] != expected_offset or a+section['sh_size'] > segment['p_vaddr']+segment['p_filesz']:
                    raise ValueError('section/load file bytes disagree')
            elif a < segment['p_vaddr']+segment['p_filesz']:
                raise ValueError('BSS overlaps initialized segment bytes')
            allocated.append((a, z))
            if section['sh_flags'] & 4:
                owned = bytearray(section['sh_size'])
                for fn in functions.values():
                    if fn['section'] == elf.get_section_index(section.name):
                        start = fn['address']-a
                        if any(owned[start:start+fn['size']]):
                            raise ValueError('overlapping function definitions')
                        owned[start:start+fn['size']] = b'\1'*fn['size']
                if any(b and not owned[i] for i, b in enumerate(section.data())):
                    raise ValueError('unexplained executable bytes/thunk')
        disjoint(allocated+metadata_ranges)
        if len(exidx_descriptors) > 1:
            raise ValueError('duplicate ARM exidx descriptor')
        if exidx_descriptors:
            indices = [s for s in elf.iter_sections() if s['sh_size'] and s.name.startswith('.ARM.exidx')]
            if len(indices) != 1 or indices[0].name != '.ARM.exidx':
                raise ValueError('dangling/ambiguous ARM exidx descriptor')
            section, descriptor = indices[0], exidx_descriptors[0]
            size, address, offset = section['sh_size'], section['sh_addr'], section['sh_offset']
            alignment = descriptor['p_align']
            if (descriptor['p_vaddr'] != address or descriptor['p_paddr'] != address
                    or descriptor['p_offset'] != offset or descriptor['p_filesz'] != size
                    or descriptor['p_memsz'] != size or descriptor['p_flags'] != 4
                    or address % 4 or offset % 4
                    or alignment < 4 or alignment & (alignment-1)
                    or address % alignment != offset % alignment
                    or not any(s['p_flags'] == 4 and s['p_vaddr'] <= address < address+size <= s['p_vaddr']+s['p_filesz']
                               for s in loads)):
                raise ValueError('ARM exidx descriptor differs from admitted readonly section')
        for section in elf.iter_sections():
            if section['sh_size'] and section.name.startswith('.ARM.exidx'):
                for offset in range(0, section['sh_size'], 8):
                    word = struct.unpack_from('<I', section.data(), offset)[0] & 0x7fffffff
                    if word & 0x40000000:
                        word -= 0x80000000
                    destination = section['sh_addr']+offset+word
                    if not any(f['address'] <= destination <= f['address']+f['size'] for f in functions.values()):
                        raise ValueError('ARM exidx target escapes admitted executable functions')
        for segment in loads:
            covered = bytearray(segment['p_filesz'])
            for section in elf.iter_sections():
                a, size = section['sh_addr'], section['sh_size']
                if (size and section['sh_flags'] & 2 and section.name not in METADATA
                        and section['sh_type'] != 'SHT_NOBITS'
                        and segment['p_vaddr'] <= a < a+size <= segment['p_vaddr']+segment['p_filesz']):
                    offset = a-segment['p_vaddr']
                    covered[offset:offset+size] = b'\1'*size
            if any(value and not covered[i] for i, value in enumerate(segment.data())):
                raise ValueError('unexplained bytes inside load segment')
    instruction_ranges(elf,functions,final=final)
    return elf, functions, loads


def mov_immediate(word, kind):
    """A32 AL MOVW/MOVT only; AAELF32 REL addend is signed16 for either."""
    if kind not in (43, 44) or word & 0xfff00000 != (0xe3000000 if kind == 43 else 0xe3400000):
        raise ValueError('MOV relocation opcode/state/condition mismatch')
    if ((word >> 12) & 15) in (13,15):
        raise ValueError('MOV address pair cannot target SP or PC')
    literal = ((word >> 4) & 0xf000) | (word & 0xfff)
    return literal - 0x10000 if literal & 0x8000 else literal


def mov_pairs(elf, relocations, functions, bindings=None, *, allow_state=False, allow_imports=False):
    """Initial subset: adjacent zero-addend pairs to local readonly objects.

    Pairing is our restrictive admission policy, not an AAELF requirement.
    Neither source MOVT addend is shifted nor combined with source MOVW.
    """
    table = elf.get_section(relocations['sh_link'])
    source = elf.get_section(relocations['sh_info'])
    records = list(relocations.iter_relocations())
    offsets = [r['r_offset'] for r in records]
    if len(offsets) != len(set(offsets)):
        raise ValueError('duplicate relocation source place')
    by_offset = {r['r_offset']:r for r in records}
    pairs, consumed = [], set()
    for r in records:
        kind, offset = r['r_info_type'], r['r_offset']
        if kind not in (43,44) or offset in consumed:
            continue
        other = by_offset.get(offset+4)
        if kind != 43 or other is None or other['r_info_type'] != 44 or other['r_info_sym'] != r['r_info_sym']:
            raise ValueError('MOV needs adjacent matching MOVW/MOVT relocation pair')
        if offset % 4 or offset+8 > source['sh_size'] or source['sh_flags'] != 6:
            raise ValueError('MOV pair source is not aligned executable code')
        low, high = struct.unpack_from('<2I', source.data(), offset)
        if mov_immediate(low,43) or mov_immediate(high,44):
            raise ValueError('initial MOV address pairs require zero independent addends')
        if (low >> 12) & 15 != (high >> 12) & 15:
            raise ValueError('MOV pair destination registers differ')
        owners = [name for name,f in functions.items() if f['section'] == relocations['sh_info']
                  and f['address'] <= offset and offset+8 <= f['address']+f['size']]
        if len(owners) != 1:
            raise ValueError('MOV pair escapes one owned function')
        symbol = table.get_symbol(r['r_info_sym'])
        index = symbol['st_shndx']
        target = elf.get_section(index) if isinstance(index,int) else None
        imported=(bindings or {}).get(symbol.name)
        if target is None:
            if (not allow_imports or symbol['st_shndx']!='SHN_UNDEF'
                    or imported is None or imported['kind']!='data-word'
                    or imported.get('address_only') is not True):
                raise ValueError('MOV import requires an exact immutable address-only data binding')
        elif target['sh_flags']==3:
            if not allow_state or not any(item['name']==symbol.name and item['section']==index
                    and item['address']==symbol['st_value'] for item in owned_state(elf)):
                raise ValueError('MOV writable target lacks exact owned RW object authority')
        else:
            if (symbol['st_info']['bind'] != 'STB_LOCAL' or symbol['st_info']['type'] != 'STT_OBJECT'
                    or not (target.name == '.rodata' or target.name.startswith('.rodata.'))
                    or target['sh_type'] != 'SHT_PROGBITS' or target['sh_flags'] not in (2,0x12)
                    or symbol['st_size'] <= 0 or symbol['st_value'] % 4
                    or not 0 <= symbol['st_value'] < symbol['st_value']+symbol['st_size'] <= target['sh_size']):
                raise ValueError('MOV target is not one owned bounded local readonly object')
            if target['sh_flags']==0x12:
                entries=merge_objects(elf,index)
                if not any(e['name']==symbol.name and e['offset']==symbol['st_value'] for e in entries):
                    raise ValueError('MOV merge target is not an exact local entry')
        consumed.update((offset,offset+4))
        pairs.append(dict(function=owners[0],offset=offset,target_section=index,
                          target_offset=symbol['st_value'],target_size=symbol['st_size']))
    return pairs


def validate_mov_word(old, new, kind, target):
    """Check final halfword and every non-immediate bit against original REL."""
    if mov_immediate(old,kind) != 0:
        raise ValueError('initial MOV address pairs require zero independent addends')
    mov_immediate(new,kind)
    mask = 0x000f0fff
    literal = (target & 0xffff) if kind == 43 else ((target >> 16) & 0xffff)
    encoded = ((literal & 0xf000) << 4) | (literal & 0xfff)
    if not 0 <= target <= 0xffffffff or new != (old & ~mask) | encoded:
        raise ValueError('MOV destination/addend/opcode changed')


def object_facts(data, bindings, arena, *, hook_kinds=(3,4), allow_state=False, allow_imports=False):
    elf, functions, _ = inspect(data)
    table = elf.get_section_by_name('.symtab')
    unresolved = {s.name for s in table.iter_symbols() if s.name and s['st_shndx'] == 'SHN_UNDEF'}
    if unresolved - bindings.keys():
        raise ValueError('unreviewed/compiler-helper import: '+','.join(sorted(unresolved-bindings.keys())))
    if any(s.name in bindings and s['st_info']['type'] == 'STT_OBJECT' and s['st_shndx'] != 'SHN_UNDEF'
           for s in table.iter_symbols()):
        raise ValueError('compiled data definition collides with a stock binding')
    hooks = elf.get_section_by_name('.x70mod.hooks')
    raw = hooks.data() if hooks else b''
    if len(raw) % 20 or any(struct.unpack_from('<I', raw, n)[0] not in hook_kinds for n in range(0, len(raw), 20)):
        raise ValueError('unsupported/malformed hook records')
    rw=owned_state(elf)
    if rw and not allow_state:raise ValueError('owned writable state requires explicit target opt-in')
    ranges=instruction_ranges(elf,functions)
    merges={index:merge_objects(elf,index) for index,section in enumerate(elf.iter_sections()) if section['sh_flags']&0x12==0x12}
    references, calls, address_pairs = {}, [], []
    for relocations in elf.iter_sections():
        if relocations['sh_type'] != 'SHT_REL':
            continue
        source = elf.get_section(relocations['sh_info'])
        address_pairs.extend(mov_pairs(elf,relocations,functions,bindings,allow_state=allow_state,allow_imports=allow_imports))
        for r in relocations.iter_relocations():
            symbol = table.get_symbol(r['r_info_sym'])
            offset, kind = r['r_offset'], r['r_info_type']
            if mapping_kind(symbol.name):
                raise ValueError('relocation must not reference a mapping symbol')
            if symbol['st_shndx'] in merges and kind not in (43,44):
                raise ValueError('merge entries support exact MOV address pairs only')
            if offset+4 > source['sh_size'] or offset % 4:
                raise ValueError('relocation escapes source section')
            value = struct.unpack_from('<I', source.data(), offset)[0]
            if kind == 42:
                target_section = elf.get_section(symbol['st_shndx']) if isinstance(symbol['st_shndx'], int) else None
                if not source.name.startswith('.ARM.exidx') or target_section is None or not target_section['sh_flags'] & 4:
                    raise ValueError('PREL31 requires a defined executable exidx target')
                addend = value & 0x7fffffff
                if addend & 0x40000000:
                    addend -= 0x80000000
                if offset % 8 or not any(f['section'] == symbol['st_shndx'] and f['address'] == symbol['st_value']+addend
                           for f in functions.values()):
                    raise ValueError('exidx target escapes an owned function')
            if source.name == '.x70mod.hooks':
                if kind != 2:
                    raise ValueError('hook needs ABS32 relocation')
                if offset in references:
                    raise ValueError('duplicate hook relocation field')
                references[offset] = (symbol.name, value)
            if kind in (28, 29):
                if bool(value & (1 << 24)) != (kind == 28):
                    raise ValueError('branch relocation opcode mismatch')
                target = bindings.get(symbol.name)
                addend = branch_destination(0, value)
                owners = [(name, f) for name, f in functions.items()
                          if f['section'] == relocations['sh_info'] and f['address'] <= offset < f['address']+f['size']]
                if len(owners) != 1 or (symbol.name not in functions and (not target or target['kind'] != 'function')):
                    raise ValueError('unowned branch relocation/function target')
                if symbol.name in functions and not any(a<=functions[symbol.name]['address']+addend<z for a,z in ranges[symbol.name]):
                    raise ValueError('branch target is not mapped ARM code')
                if target:
                    if addend:
                        raise ValueError('stock branch import must use its exact reviewed entry')
                    for site in (arena[0], arena[0]+arena[1]-4):
                        branch(site, target['address']+addend)
                calls.append(dict(function=owners[0][0], offset=offset-owners[0][1]['address'],
                                  target=symbol.name, addend=addend, kind=kind))
    hook_bindings, semantic_calls = [], []
    for offset in range(0, len(raw), 20):
        kind = struct.unpack_from('<I', raw, offset)[0]
        field = offset+(4 if kind == 3 else 8)
        reference = references.get(field)
        if not reference or reference[1] != 0:
            raise ValueError('hook must relocate an exact named symbol')
        name = reference[0]
        if kind == 3 and (name not in bindings or bindings[name]['kind'] != 'data-word' or bindings[name].get('address_only') is True):
            raise ValueError('WORD requires a reviewed named data binding')
        if kind == 4 and (name not in bindings or bindings[name]['kind'] != 'function' or name not in functions):
            raise ValueError('OVERRIDE needs owned function and reviewed ABI')
        if kind == 8:
            caller=references.get(offset+4);callee=references.get(offset+12)
            if (name not in functions or not caller or not callee or callee[1]!=0
                    or type(caller[1]) is not int or caller[1]<1
                    or caller[0] not in bindings or callee[0] not in bindings
                    or bindings[caller[0]]['kind']!='function' or bindings[callee[0]]['kind']!='function'):
                raise ValueError('CALL needs owned callback and named caller/callee entry relocations')
            semantic_calls.append(dict(caller=caller[0],callee=callee[0],ordinal=caller[1],callback=name))
        hook_bindings.append(name)
    return dict(functions=functions, hook_bytes=len(raw), hook_bindings=hook_bindings, calls=calls, address_pairs=address_pairs, executable_ranges=ranges, merge_sections=merges, owned_state=rw, semantic_calls=semantic_calls)
