"""Find direct calls to stock allocators made by linked mod code.

Only mod instructions are observed. The stock allocator is never probed.
"""
from functools import lru_cache
from pathlib import Path
import struct

from elftools.elf.elffile import ELFFile
from elftools.elf.enums import ENUM_ST_INFO_TYPE


# Elf32_Sym, checked against the linked symbol table's entry size below.
ELF32_SYMBOL = struct.Struct('<IIIBBH')
ARM_WORD = struct.Struct('<I')
THUMB_HALF = struct.Struct('<H')


def allocator_calls(path, targets, *, exclude=()):
    """Return {mod call address: (allocator name, tail call, condition)} for ARM and Thumb code."""
    path = Path(path)
    stat = path.stat()
    selected = tuple(sorted((name, int(address)) for name, address in targets.items() if address))
    return dict(_allocator_calls(str(path), stat.st_size, stat.st_mtime_ns, selected, tuple(sorted(exclude))))


@lru_cache(maxsize=8)
def _allocator_calls(path, size, modified, selected, exclude):
    del size, modified
    targets = {address: name for name, address in selected}
    calls = {}
    with open(path, 'rb') as stream:
        elf = ELFFile(stream)
        if elf['e_machine'] != 'EM_ARM' or elf.elfclass != 32 or not elf.little_endian:
            raise ValueError('Mod allocator observation requires little-endian ARM32')
        symbols = elf.get_section_by_name('.symtab')
        if symbols is None:
            raise ValueError('Mod allocator observation requires linked symbols')
        if symbols['sh_entsize'] != ELF32_SYMBOL.size:
            raise ValueError('Unexpected ELF32 symbol entry size')
        rows = list(ELF32_SYMBOL.iter_unpack(symbols.data()))
        # A Thumb tail call reaches stock (ARM) through ld's interworking stub.
        stubs = {f'__{name}_from_thumb': name for name in targets.values()}
        thumb_targets = dict(targets)
        for name_offset, start, _, _, _, _ in rows:
            name = stubs.get(symbols.stringtable.get_string(name_offset))
            if name is not None:
                thumb_targets[start & ~1] = name
        sections = {}
        for name_offset, start, size, info, _, section_index in rows:
            if info & 0xf != ENUM_ST_INFO_TYPE['STT_FUNC'] or not size:
                continue
            if section_index == 0 or section_index >= 0xff00:
                continue  # Undefined and reserved section indices have no code section.
            if exclude and symbols.stringtable.get_string(name_offset) in exclude:
                continue
            if section_index not in sections:
                section = elf.get_section(section_index)
                sections[section_index] = (section['sh_addr'], section.data()) if section['sh_flags'] & 4 else None
            executable = sections[section_index]
            if executable is None:
                continue
            section_start, data = executable
            thumb, start = start & 1, start & ~1
            code = memoryview(data)[start - section_start:start - section_start + size]
            if thumb:
                calls.update(_thumb_calls(start, code, thumb_targets))
            else:
                calls.update(_arm_calls(start, code, targets))
    return calls


def _arm_calls(start, code, targets):
    calls = {}
    for index, (word,) in enumerate(ARM_WORD.iter_unpack(code[:len(code) & ~3])):
        if word & 0x0e000000 != 0x0a000000 or word >> 28 == 15:
            continue
        displacement = (word & 0xffffff) << 2
        if displacement & 0x2000000:
            displacement -= 0x4000000
        address = start + index * ARM_WORD.size
        target = (address + 8 + displacement) & 0xffffffff
        if target in targets:
            calls[address] = (targets[target], not bool(word & 0x01000000), word >> 28)
    return calls


def _thumb_calls(start, code, targets):
    """Thumb-2 BL, BLX and B.W (encoding T4) to a target, with the condition an
    enclosing IT block gives the instruction (14 outside one)."""
    calls = {}
    halves = [value for (value,) in THUMB_HALF.iter_unpack(code[:len(code) & ~1])]
    index, state = 0, 0
    while index < len(halves):
        first = halves[index]
        wide = first >> 11 in (0x1d, 0x1e, 0x1f) and index + 1 < len(halves)
        condition = state >> 4 if state & 0xf else 14
        if state & 0xf:
            state = 0 if not state & 7 else (state & 0xe0) | ((state << 1) & 0x1f)
        if not wide and first & 0xff00 == 0xbf00 and first & 0xf:
            state = first & 0xff  # IT: first condition and mask
        if wide:
            second = halves[index + 1]
            if first & 0xf800 == 0xf000 and second & 0xc000 == 0xc000 or second & 0xd000 == 0x9000:
                sign = (first >> 10) & 1
                i1 = ~((second >> 13) ^ sign) & 1
                i2 = ~((second >> 11) ^ sign) & 1
                offset = (sign << 24 | i1 << 23 | i2 << 22 | (first & 0x3ff) << 12 | (second & 0x7ff) << 1)
                offset -= sign << 25
                address = start + 2 * index
                link = bool(second & 0x4000)
                if link and not second & 0x1000:  # BLX: to ARM, from the aligned PC
                    target = ((address + 4) & ~3) + offset
                else:
                    target = address + 4 + offset
                target &= 0xffffffff
                if target in targets:
                    calls[address] = (targets[target], not link, condition)
            index += 2
        else:
            index += 1
    return calls
