"""Normalize AArch64 ELF RELA facts for the Rust runtime installer.

Relocation validation follows the ELF ABI and Tal Shiri's X-Turbo
(src/fuji/jig_relocations.py), used with permission. No instruction encoding
or address placement is performed here.
"""
from hashlib import sha256
import io
from pathlib import Path

from elftools.elf.elffile import ELFFile
from elftools.elf.relocation import RelocationSection

from decomp.tools.mod_entry import ENTRY_KIND

KINDS = {257: 'aarch64_abs64', 258: 'aarch64_abs32',
    275: 'aarch64_adrp', 277: 'aarch64_add_lo12', 278: 'aarch64_ldst8_lo12',
    282: 'aarch64_jump26', 283: 'aarch64_call26', 284: 'aarch64_ldst16_lo12',
    285: 'aarch64_ldst32_lo12', 286: 'aarch64_ldst64_lo12', 299: 'aarch64_ldst128_lo12'}
# ADR_GOT_PAGE and LD64_GOT_LO12_NC address a GOT slot, which moves with the
# region like any other image address; the installer re-encodes them as the
# ADRP and 64-bit load of that slot.
GOT_KINDS = {311: 'aarch64_adrp', 312: 'aarch64_ldst64_lo12'}


def got_slot(kind, word, place, slots, value):
    """The GOT slot holding value that the linked instruction at place addresses."""
    if kind == 311:
        imm = ((word >> 5) & 0x7ffff) << 2 | (word >> 29) & 3
        imm -= (imm & 1 << 20) << 1
        page = (place & ~0xfff) + (imm << 12)
        matches = [a for a, v in slots.items() if v == value and a & ~0xfff == page]
    else:
        low = ((word >> 10) & 0xfff) * 8
        matches = [a for a, v in slots.items() if v == value and a & 0xfff == low]
    if not matches:
        raise ValueError(f'GOT relocation at {place:#x} addresses no slot holding {value:#x}')
    return min(matches)


def metadata(build_dir, manifest):
    source = Path(build_dir)
    region = manifest['regions'][0]
    base = int(region['address'], 16)
    data = (source / region['file']).read_bytes()
    raw = (source / 'mods.elf').read_bytes()
    rt = manifest['runtime']
    if (sha256(data).hexdigest() != region['sha256']
            or sha256(raw).hexdigest() != rt['elf_sha256']):
        raise ValueError('Runtime image/ELF hash mismatch')
    elf = ELFFile(io.BytesIO(raw))
    if (elf['e_machine'] != 'EM_AARCH64' or elf.elfclass != 64 or not elf.little_endian
            or manifest['mode'] != 'runtime' or len(manifest['regions']) != 1):
        raise ValueError('Runtime artifact requires one little-endian AArch64 runtime region')
    def moves(value):
        return base <= value <= base + len(data)
    records, hook_values = [], {}
    def record(destination, kind, value, moving):
        records.append(dict(destination=destination, kind=kind, value=value, moves=moving, pair=None))
    got = elf.get_section_by_name('.got')
    slots = {}
    if got is not None:
        if not moves(got['sh_addr']) or got['sh_addr'] + got['sh_size'] > base + len(data) or got['sh_size'] % 8:
            raise ValueError('GOT outside runtime image')
        for index in range(got['sh_size'] // 8):
            address = got['sh_addr'] + 8 * index
            slots[address] = int.from_bytes(got.data()[8 * index:8 * index + 8], 'little')
            # No ELF record covers a slot's contents: a region address in a
            # slot moves like an ABS64 word.
            if moves(slots[address]):
                record(dict(image=address - base), 'aarch64_abs64', slots[address], True)
    for section in elf.iter_sections():
        if not isinstance(section, RelocationSection):
            continue
        target = elf.get_section(section['sh_info'])
        if not (target.name == '.x70mod.hooks' or target['sh_flags'] & 2 and moves(target['sh_addr'])):
            continue
        if not section.is_RELA():
            raise ValueError('AArch64 runtime requires RELA records')
        symbols = elf.get_section(section['sh_link'])
        for relocation in section.iter_relocations():
            kind = relocation['r_info_type']
            if kind not in KINDS and kind not in GOT_KINDS:
                raise ValueError(f'Unsupported AArch64 relocation {kind}')
            symbol = symbols.get_symbol(relocation['r_info_sym'])
            value = symbol['st_value'] + relocation['r_addend']
            moving = isinstance(symbol['st_shndx'], int) and moves(symbol['st_value'])
            if kind in GOT_KINDS:
                place = relocation['r_offset']
                if target.name == '.x70mod.hooks' or place % 4 or not 0 <= place - base <= len(data) - 4:
                    raise ValueError('Relocation outside runtime image')
                word = int.from_bytes(data[place - base:place - base + 4], 'little')
                record(dict(image=place - base), GOT_KINDS[kind], got_slot(kind, word, place, slots, value), True)
                continue
            offset = relocation['r_offset'] - target['sh_addr']
            if target.name == '.x70mod.hooks':
                # LP64 records: kind/reserved, site, replacement, expected, name.
                if offset % 40 == 16:
                    if kind != 257:
                        raise ValueError('Hook value must have an ABS64 relocation')
                    hook_values[offset // 40] = (value, moving)
                continue
            offset = relocation['r_offset'] - base
            width = 8 if kind == 257 else 4
            if offset % 4 or not 0 <= offset <= len(data) - width:
                raise ValueError('Relocation outside runtime image')
            record(dict(image=offset), KINDS[kind], value, moving)
    # Hook metadata records preserve link order.
    hooks_section = elf.get_section_by_name('.x70mod.hooks')
    import struct
    word_index = 0
    if hooks_section is not None:
        for index, (kind, _, site, value, _, _) in enumerate(struct.iter_unpack('<IIQQQQ', hooks_section.data())):
            linked_value, moving = hook_values.get(index, (value, False))
            if (kind == ENTRY_KIND and word_index < len(manifest['words'])
                    and manifest['words'][word_index]['kind'] == 'entry-long'):
                # LDR/BR stays fixed. Only the following two words, which
                # hold the absolute handler address, move with the image.
                record(dict(hook=word_index + 2), 'aarch64_abs64', linked_value, moving)
                word_index += 4
                continue
            if kind in (1, 2, 4, 5, 8, ENTRY_KIND):
                # FM_HOOK_CALL (8) resolves to a BL like kind 1.
                record(dict(hook=word_index), 'aarch64_call26' if kind in (1, 8) else 'aarch64_jump26', linked_value, moving)
            elif kind in (3, 9):
                record(dict(hook=word_index), 'aarch64_abs64' if kind == 9 else 'aarch64_abs32', linked_value, moving)
            else:
                raise ValueError(f'Unsupported runtime hook kind {kind}')
            word_index += 2 if kind == 9 else 1
    if word_index != len(manifest['words']):
        raise ValueError('Runtime hook record count mismatch')
    layout = rt['state_layout']
    return dict(version=1, link_base=base, alignment=manifest['region']['alignment'],
        capacity=int(manifest['region']['size'], 16),
        hooks=[dict(address=int(w['address'], 16), old=int(w['old'], 16), new=int(w['new'], 16)) for w in manifest['words']],
        relocations=records, hook_table=dict(offset=rt['words_offset'], address_bytes=8),
        control=dict(control_offset=rt['control_offset'], state_offset=rt['state_offset'],
            magic_offset=layout['magic'], nonce_offset=layout['nonce'], token_offset=layout['token'],
            operation_offset=layout['operation'], inits_done_offset=layout['inits_done'],
            installed_offset=layout['installed'], magic=int(rt['magic'], 16), nonce=int(rt['nonce'], 16),
            core=rt['core'], init_count=rt['inits_count'],
            operations=rt['operations'], read_alias=0,
            code_size=rt['code_size'], mailbox=dict(offset=64, size=44, nonce=0, operation=4,
                status=8, result=12, words_new=16, words_old=20, core=24, token=28, inits_done=32,
                finis_done=36, live=40)))
