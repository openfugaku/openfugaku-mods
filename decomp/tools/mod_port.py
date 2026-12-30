#!/usr/bin/env python3
"""Offline link/stock checks for reviewed cross-firmware mod targets.

mod_port.py build --check --target xe2-411 --mod debug-overlay
Check output is a report and diagnostic ELF only: no image, region binary,
word-write manifest or runtime installer input. 0x02000000 is a diagnostic
link address, never a proposed RAM allocation. X70 builds use mod.py unchanged.
"""
import argparse
import json
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

from decomp.tools import mod
from decomp.tools import stock_code
from decomp.tools import mod_symbols as maps
from decomp.tools import mod_af
from decomp.tools import mod_card_selection
from decomp.tools import mod_photometry
from tools import stock_facts


# Independent entry point while mod.py is owned by another session.
def load_target(name, *, symbol_map=None):
    target = json.loads((mod.MODS / 'targets' / f'{name}.json').read_text())
    if symbol_map is not None:
        target['symbol_map'] = str(symbol_map)
    firmware = maps.registry.load(target['firmware'])
    if firmware['cpu']['arch'] != 'arm32':
        raise stock_code.SymbolError('mod targets support A32 only')
    if target['firmware_sha256'] != firmware['source']['sha256']:
        raise stock_code.SymbolError('target firmware hash mismatch')
    if not target.get('symbol_map'):
        if firmware['decomp']['matching']:
            target, stocks = mod.load_target(name)
            rows = maps.MatchingSymbolRows(firmware, mod.build.read_symbols(target['unit']))
            return target, stocks, rows, rows
        raise stock_code.SymbolError('target has no reviewed symbol map; use the normal matching-decomp build')
    units = target.get('stock_units', ['main'])
    if 'main' not in units or len(set(units)) != len(units):
        raise stock_code.SymbolError('stock_units must contain main and unique bank names')
    stocks = []
    for unit in units:
        manifest = maps.registry.mapped_manifest(firmware, unit=unit)
        stocks.extend(dict(name=s['name'], unit=unit, base=s['address'],
                           data=(mod.ROOT/s['file']).read_bytes(),
                           file=Path(s['file']).name, sha256=s['sha256'])
                      for s in manifest['sections'] if s.get('executable', True))
    # Numeric link addresses are usable only for explicitly selected,
    # nonoverlapping units. Independent banks are never chosen by list order.
    stock_code.reader([(s['base'], s['data']) for s in stocks])
    rows, all_rows = maps.load_map(mod.ROOT / target['symbol_map'], firmware, units=units)
    return target, stocks, rows, all_rows


def require_region(target, region=None):
    if not (target.get('regions') or target.get('region')):
        raise stock_code.SymbolError('target region unknown — needs camera capture; image/runtime build refused')
    if target.get('bss_clears') is None:
        raise stock_code.SymbolError('target BSS clears unknown — needs camera capture; image/runtime build refused')
    entry = (target.get('regions') or [target['region']])[0]
    return region or (int(entry['address'], 0), int(entry['size'], 0))


def object_inputs(path, *, payload=None):
    """Undefined names and per-hook relocations before linking loses provenance."""
    elf = mod.mod_elf.load_elf(path.read_bytes() if payload is None else payload)
    table = elf.get_section_by_name('.symtab')
    # An absent weak symbol links to zero. Combined mods still resolve it from
    # their real definitions; it is not a required stock firmware export.
    undefined = {s.name for s in elf.iter_symbols() if s['st_shndx'] == 'SHN_UNDEF'
                 and s.name and s['st_info']['bind'] != 'STB_WEAK'}
    hooks = elf.get_section_by_name('.x70mod.hooks')
    if not hooks:
        if elf.get_section_by_name('.x70mod.word_sites'):
            raise stock_code.SymbolError('paired word site has no hook section')
        return undefined, []
    data = hooks.data()
    if len(data) % mod.RECORD.size:
        raise stock_code.SymbolError(f'{path}: malformed hook section')
    relocs, unsupported = {}, {}
    for section in elf.iter_sections():
        if section['sh_type'] not in ('SHT_REL', 'SHT_RELA') or elf.get_section(section['sh_info']).name != hooks.name:
            continue
        if section['sh_type'] != 'SHT_REL':
            raise stock_code.SymbolError('A32 hooks require REL relocations')
        for relocation in section.iter_relocations():
            offset = relocation['r_offset']
            if relocation['r_info_type'] != 2:   # R_ARM_ABS32
                # Relocated replacement MOVW/MOVT instructions occupy only a
                # word hook's value field. Sites/expectations still require
                # ABS32 provenance, and malformed opcode/type pairs refuse.
                record = offset//mod.RECORD.size*mod.RECORD.size
                opcode = struct.unpack_from('<I',data,offset)[0] & 0x0ff00000
                if (offset-record == 8 and struct.unpack_from('<I',data,record)[0] == 3
                        and (relocation['r_info_type'],opcode) in ((43,0x03000000),(44,0x03400000))):
                    continue
                unsupported[offset] = relocation['r_info_type']
                continue
            s = elf.get_symbol(relocation['r_info_sym'])
            addend = struct.unpack_from('<I', data, offset)[0]
            relocs[offset] = (s.name, addend, s)
    result = []
    for offset in range(0, len(data), mod.RECORD.size):
        kind, address, value, expected, _ = mod.RECORD.unpack_from(data, offset)
        name = relocs.get(offset+16)
        if not name or not isinstance(name[2]['st_shndx'], int):
            raise stock_code.SymbolError('hook name needs a local string relocation')
        strings = elf.get_section(name[2]['st_shndx']).data()
        at = name[1]+name[2]['st_value']
        label = strings[at:strings.index(b'\0', at)].decode()
        error = ', '.join(f'field +{o-offset:#x} relocation type {t}' for o, t in unsupported.items() if offset <= o < offset+mod.RECORD.size)
        result.append(dict(kind=kind, name=label, address=address, value=value, expected=expected,
                           relocation_error=('unsupported hook relocation: '+error) if error else '',
                           site=relocs.get(offset+4, ())[:2],
                           expected_symbol=relocs.get(offset+12, ())[:2]))
    word_sites = elf.get_section_by_name('.x70mod.word_sites')
    if word_sites:
        if elf.elfclass != 32 or word_sites.data_size % 8:
            raise stock_code.SymbolError('paired word sites require complete A32 pointer pairs')
        data = word_sites.data()
        fields = {}
        for section in elf.iter_sections():
            if section['sh_type'] not in ('SHT_REL', 'SHT_RELA') or elf.get_section(section['sh_info']).name != word_sites.name:
                continue
            if section['sh_type'] != 'SHT_REL':
                raise stock_code.SymbolError('paired word sites require REL relocations')
            symbols = elf.get_section(section['sh_link'])
            for relocation in section.iter_relocations():
                at = relocation['r_offset']
                if relocation['r_info_type'] != 2 or at % 4 or at + 4 > len(data) or at in fields:
                    raise stock_code.SymbolError('invalid paired word site relocation')
                symbol = symbols.get_symbol(relocation['r_info_sym'])
                fields[at] = (symbol, struct.unpack_from('<I', data, at)[0])
        for at in range(0, len(data), 8):
            if at not in fields or at + 4 not in fields:
                raise stock_code.SymbolError('paired word site needs both stock and hook relocations')
            symbol, addend = fields[at]
            if symbol['st_shndx'] != elf.get_section_index(hooks.name):
                raise stock_code.SymbolError('paired word site must identify its hook record')
            offset = symbol['st_value'] + addend
            if offset % mod.RECORD.size or offset >= len(result) * mod.RECORD.size:
                raise stock_code.SymbolError('paired word site identifies an invalid hook')
            hook = result[offset // mod.RECORD.size]
            if hook['kind'] != 3 or 'target_site' in hook:
                raise stock_code.SymbolError('paired word site needs one ordinary word hook')
            target, addend = fields[at + 4]
            if not target.name:
                raise stock_code.SymbolError('paired word site needs a named stock data symbol')
            hook['target_site'] = (target.name, addend)
    insn_targets = elf.get_section_by_name('.x70mod.insn_targets')
    if insn_targets:
        if elf.elfclass != 32 or insn_targets.data_size % 8:
            raise stock_code.SymbolError('instruction target words require complete A32 pointer/word pairs')
        data = insn_targets.data()
        fields = {}
        for section in elf.iter_sections():
            if (section['sh_type'] not in ('SHT_REL', 'SHT_RELA')
                    or elf.get_section(section['sh_info']).name != insn_targets.name):
                continue
            if section['sh_type'] != 'SHT_REL':
                raise stock_code.SymbolError('instruction target words require REL relocations')
            symbols = elf.get_section(section['sh_link'])
            for relocation in section.iter_relocations():
                at = relocation['r_offset']
                if relocation['r_info_type'] != 2 or at % 4 or at + 4 > len(data) or at in fields:
                    raise stock_code.SymbolError('invalid instruction target word relocation')
                fields[at] = (symbols.get_symbol(relocation['r_info_sym']),
                              struct.unpack_from('<I', data, at)[0])
        for at in range(0, len(data), 8):
            if at not in fields:
                raise stock_code.SymbolError('instruction target word needs its hook relocation')
            symbol, addend = fields[at]
            if symbol['st_shndx'] != elf.get_section_index(hooks.name):
                raise stock_code.SymbolError('instruction target word must identify its hook record')
            offset = symbol['st_value'] + addend
            if offset % mod.RECORD.size or offset >= len(result) * mod.RECORD.size:
                raise stock_code.SymbolError('instruction target word identifies an invalid hook')
            hook = result[offset // mod.RECORD.size]
            if hook['kind'] not in (3, 5) or 'target_word' in hook:
                raise stock_code.SymbolError('target word needs one instruction or data word hook')
            hook['target_word'] = struct.unpack_from('<I', data, at + 4)[0]
    return undefined, result


def unresolved_reason(name, all_rows):
    row = all_rows.get(name)
    if row:
        if row['kind'] == 'function' and row['tier'] == 'weak' and not row['review'].strip():
            return f"weak function pair {row['x70_address']} -> {row['other_address']} has no review rationale"
        if row['tier'] in maps.FUNCTION_GRADES or row['kind'] == 'data':
            return f"mapped unit {row['other_unit']} is not selected by this target's stock_units"
        return f"unsupported map grade {row['tier']} ({row['x70_address']} -> {row['other_address']})"
    if name in mod.build.read_symbols('app'):
        return 'no resolved function pair or consistent exact-base literal derivation for this stock symbol'
    return 'not in the X70 stock symbol table (ABI helper or new external; final linker must resolve it)'


CALL_CONTEXT_WORDS = 2
CONTEXT_WIDTHS = (CALL_CONTEXT_WORDS, 4, 6, 8)


def _call_context(read, address, words=CALL_CONTEXT_WORDS):
    """The immediate argument setup before a call, or None when the window
    cannot be compared across bodies (a branch or a PC-relative literal)."""
    context = []
    for step in range(words, 0, -1):
        at = address - 4 * step
        try:
            word = int.from_bytes(read(at, 4), 'little')
        except (ValueError, stock_code.SymbolError):
            return None
        if mod.decode_branch(word, at):
            return None
        if word & 0x0f7f0000 == 0x051f0000 or word & 0x0fef0000 == 0x028f0000:
            return None
        context.append(word)
    return tuple(context)


def _context_call(caller, callee, source, target, lr, rr, ordinal):
    """Resolve an ordinal in a body whose call count differs from the X70 body.

    The declared call's two-instruction argument setup must occur exactly once
    in the target body, so a body that dropped an unrelated call elsewhere
    still resolves the site the X70 declaration names. Generic register moves
    alone never witness a call: the setup must carry an immediate.
    """
    site = source[ordinal - 1][0]
    ambiguous = None
    for words in CONTEXT_WIDTHS:
        declared = _call_context(lr, site, words)
        if declared is None or not any(word & 0x02000000 for word in declared):
            break
        matches = [address for address, _, _ in target if _call_context(rr, address, words) == declared]
        if len(matches) == 1:
            return declared, matches[0]
        ambiguous = (len(matches), words) if len(matches) > 1 else ambiguous
    if ambiguous is None:
        raise stock_code.SymbolError(f'{caller} -> {callee}: declared call has no comparable argument setup')
    if ambiguous[1] == CALL_CONTEXT_WORDS:
        raise stock_code.SymbolError(
            f'{caller} -> {callee}: target has {ambiguous[0]} calls with the declared argument setup')
    raise stock_code.SymbolError(f'{caller} -> {callee}: target has {ambiguous[0]} calls with '
                           f'the declared {ambiguous[1]}-word argument setup')


def _materialized(read, ranges, value):
    """MOVW/MOVT pairs that build exactly `value`, with their conditions."""
    sites = []
    for lo, hi in ranges:
        for address in range(lo, hi - 4, 4):
            word = int.from_bytes(read(address, 4), 'little')
            if word & 0x0ff00000 != 0x03000000:
                continue
            register = (word >> 12) & 0xf
            high = int.from_bytes(read(address + 4, 4), 'little')
            if high & 0x0ff0f000 != 0x03400000 | register << 12:
                continue
            low_half = ((word >> 16) & 0xf) << 12 | word & 0xfff
            high_half = ((high >> 16) & 0xf) << 12 | high & 0xfff
            if low_half | high_half << 16 == value:
                sites.append((address, word, word >> 28))
    return sites


def _hooked_materialization(read, ranges, value):
    """The unconditional pointer materialization that its conditional twin guards.

    The hooked site is the second build of the same address: a conditional
    MOVW/MOVT pair loads through a register and the unconditional pair then
    builds the same address for the shared path. This is the checked shape the
    metering hook names; it never selects by offset or neighbours alone.
    """
    hooked = []
    for address, word, condition in _materialized(read, ranges, value):
        if condition != 0xe:
            continue
        previous = [int.from_bytes(read(address - 4 * step, 4), 'little')
                    for step in range(1, 5)]
        if any(word_prev & 0x0ff00000 == 0x03000000 and word_prev >> 28 == 0
               for word_prev in previous):
            hooked.append((address, word, condition))
    return hooked


def verify_insn_call(hook, rows, lr, rr):
    """A BL-returning instruction hook at a paired data-pointer materialization.

    The hook names its caller and the data symbol whose address the caller
    builds. Each paired body must contain exactly one unconditional MOVW/MOVT
    materialization of that symbol's address; the target is patched with a BL
    so the thunk can resume through its own link register.
    """
    if not hook['site'] or not hook['expected_symbol']:
        raise stock_code.SymbolError('instruction pointer selector requires caller and data symbols')
    caller, offset = hook['site']
    data, addend = hook['expected_symbol']
    if offset or addend:
        raise stock_code.SymbolError('instruction pointer selector requires entry symbols without addends')
    for name in (caller, data):
        if name not in rows:
            raise stock_code.SymbolError(f'{name}: instruction pointer selector requires a resolved symbol')
    cr, dr = rows[caller], rows[data]
    if cr['kind'] != 'function' or dr['kind'] != 'data':
        raise stock_code.SymbolError('instruction pointer selector requires a function and a data symbol')
    if cr.get('tier') == maps.NATIVE_FUNCTION_GRADE:
        raise stock_code.SymbolError('target-native functions cannot authorize paired instruction hooks')
    source = _hooked_materialization(lr, json.loads(cr['x70_ranges']), int(dr['x70_address'], 0))
    target = _hooked_materialization(rr, json.loads(cr['other_ranges']), int(dr['other_address'], 0))
    if len(source) != 1:
        raise stock_code.SymbolError(f'{caller} -> {data}: source has {len(source)} pointer materializations')
    if len(target) != 1:
        raise stock_code.SymbolError(f'{caller} -> {data}: target has {len(target)} pointer materializations')
    a, aw = source[0][:2]
    b, bw = target[0][:2]
    return dict(name=hook['name'], symbol=caller, kind=11,
                offset=b - int(cr['other_address'], 0), x70_address=a, address=b,
                other_unit=cr.get('other_unit', 'main'), x70_word=aw, stock_word=bw,
                expected_word=bw, normalized=None,
                semantic_site=dict(insn_pointer=dict(data_symbol=data,
                                                     reference_site=hex(a), site=hex(b))))


def verify_call(hook, rows, lr, rr, *, target_firmware=None):
    """Nth direct BL in the reviewed instruction ranges, in address order.

    Source bytes and complete paired bodies are pinned by load_map. No BLX,
    indirect calls, guessed offsets or out-of-body pool words are selected.
    The immutable X70 body supplies the expected count, including duplicates.
    A body whose count differs resolves the declared call by its unique
    argument-setup witness (_context_call).
    """
    if not hook['site'] or not hook['expected_symbol']:
        raise stock_code.SymbolError('call selector requires caller and callee symbol relocations')
    caller, ordinal = hook['site']
    callee, addend = hook['expected_symbol']
    if addend or not ordinal:
        raise stock_code.SymbolError('call selector requires a callee entry and one-based ordinal')
    for name in (caller, callee):
        if name not in rows or rows[name]['kind'] != 'function':
            raise stock_code.SymbolError(f'{name}: call selector requires an eligible function pair')
        if rows[name].get('tier') == maps.NATIVE_FUNCTION_GRADE:
            raise stock_code.SymbolError(f'{name}: target-native functions cannot authorize paired call hooks')
    cr, dr = rows[caller], rows[callee]
    def calls(prefix, read):
        destination = int(dr[prefix+'_address'], 0)
        found = []
        for lo, hi in json.loads(cr[prefix+'_ranges']):
            if lo % 4 or hi % 4:
                raise stock_code.SymbolError('call selector requires aligned A32 body ranges')
            for address in range(lo, hi, 4):
                word = int.from_bytes(read(address, 4), 'little')
                branch = mod.decode_branch(word, address)
                if branch and branch['link'] and branch['target'] == destination:
                    found.append((address, word, branch['cond']))
        return sorted(set(found))
    source, target = calls('x70', lr), calls('other', rr)
    count = len(source)
    if not 1 <= ordinal <= count:
        raise stock_code.SymbolError(f'{caller} -> {callee}: ordinal {ordinal} outside source call count {count}')
    # X70 is its own other body: the base ordinal proof applies, no card-report contract.
    if target_firmware != 'x70-110' and mod_card_selection.matches(hook):
        return mod_card_selection.select(
            hook, rows, lr, rr, source, target, target_firmware=target_firmware)
    if target_firmware != 'x70-110' and mod_photometry.matches(hook):
        return mod_photometry.select(
            hook, rows, lr, rr, source, target, target_firmware=target_firmware)
    if target_firmware == 'x100t-111' and mod_af.matches(hook):
        return mod_af.select(
            hook, rows, lr, rr, source, target, target_firmware=target_firmware)
    if len(target) != count:
        context, b = _context_call(caller, callee, source, target, lr, rr, ordinal)
        a, aw, ac = source[ordinal-1]
        bc = next(condition for address, _, condition in target if address == b)
        bw = next(word for address, word, _ in target if address == b)
        if ac != bc:
            raise stock_code.SymbolError('selected call branch condition changed')
        selector = dict(caller=caller, callee=callee, ordinal=ordinal,
                        expected_count=count, target_count=len(target),
                        x70_address=hex(a), address=hex(b),
                        x70_unit=cr.get('x70_unit', 'main'), other_unit=cr.get('other_unit', 'main'),
                        x70_body_sha256=stock_code.range_hash(lr, json.loads(cr['x70_ranges'])),
                        other_body_sha256=stock_code.range_hash(rr, json.loads(cr['other_ranges'])),
                        contract='argument-setup',
                        argument_setup=[f'0x{word:08x}' for word in context])
        return dict(name=hook['name'], symbol=caller, offset=b-int(cr['other_address'], 0),
                    x70_address=a, address=b, other_unit=cr.get('other_unit', 'main'),
                    x70_word=aw, stock_word=bw, expected_word=bw,
                    normalized=None, kind=1, semantic_site=selector)
    a, aw, ac = source[ordinal-1]
    b, bw, bc = target[ordinal-1]
    if ac != bc:
        raise stock_code.SymbolError('selected call branch condition changed')
    selector = dict(caller=caller, callee=callee, ordinal=ordinal,
                    expected_count=count, target_count=len(target),
                    x70_address=hex(a), address=hex(b),
                    x70_unit=cr.get('x70_unit', 'main'), other_unit=cr.get('other_unit', 'main'),
                    x70_body_sha256=stock_code.range_hash(lr, json.loads(cr['x70_ranges'])),
                    other_body_sha256=stock_code.range_hash(rr, json.loads(cr['other_ranges'])))
    return dict(name=hook['name'], symbol=caller, offset=b-int(cr['other_address'], 0),
                x70_address=a, address=b, other_unit=cr.get('other_unit', 'main'),
                x70_word=aw, stock_word=bw, expected_word=bw,
                normalized=None, kind=1, semantic_site=selector)


def reference_rows(rows, address, kind):
    """Use an indexed verification snapshot, or the equivalent Mapping query."""
    if isinstance(rows, maps.SymbolRows):
        return rows.at_reference_address(address, kind)
    return tuple(row for row in rows.values() if row['kind'] == kind
                 and row.get('x70_address') and int(row['x70_address'], 0) == address)


def pointer_expectation(row, rows, lr, rr, a):
    """Locate a unique complete named pointer use inside the paired body."""
    opcode = int.from_bytes(lr(a,4),'little') & 0x0ff00000
    if opcode not in (0x03000000,0x03400000):return None
    delta = 4 if opcode == 0x03400000 else 0
    start = a-delta
    if not any(lo <= start and start+8 <= hi for lo,hi in json.loads(row['x70_ranges'])):
        raise stock_code.SymbolError('MOVW/MOVT pointer pair outside paired function body')
    source = stock_code.mov_pointer(lr,start)
    if not source:return None
    paired_start = int(row['other_address'],0) + start - int(row['x70_address'],0)
    if not any(lo <= paired_start and paired_start+8 <= hi
               for lo,hi in json.loads(row['other_ranges'])):
        raise stock_code.SymbolError('MOVW/MOVT pointer pair outside paired function body on target')
    candidates = [r for r in reference_rows(rows, source[3], 'data') if
                  r.get('x70_unit','main') in ('main',row.get('x70_unit','main')) and
                  r.get('other_unit','main') in ('main',row.get('other_unit','main'))]
    if not candidates:
        raise stock_code.SymbolError('MOVW/MOVT pointer has no eligible named data mapping')
    destinations = {int(r['other_address'],0) for r in candidates}
    if len(destinations) != 1:
        raise stock_code.SymbolError('MOVW/MOVT pointer has conflicting named data mappings')
    destination, = destinations
    targets = {}
    for lo,hi in json.loads(row['other_ranges']):
        if lo % 4 or hi % 4:
            raise stock_code.SymbolError('MOVW/MOVT selector requires aligned paired body ranges')
        for at in range(lo,hi-7,4):
            target = stock_code.mov_pointer(rr,at)
            if target and source[:2] == target[:2] and target[3] == destination:
                targets[at] = target
    if len(targets) != 1:
        raise stock_code.SymbolError(f'MOVW/MOVT pointer needs one named register/condition use, found {len(targets)}')
    target_start,target = next(iter(targets.items()))
    return dict(data_symbols=sorted(r['name'] for r in candidates),
                reference_address=hex(source[3]),address=hex(target[3]),
                reference_pair=hex(start),target_pair=hex(target_start),
                target_site=target_start+delta,
                reference_pair_sha256=stock_code.digest(lr(start,8)),
                target_pair_sha256=stock_code.digest(rr(target_start,8)))


def verify_hook(hook, rows, lr, rr, *, word_policy=None, site_policy=None,
                target_firmware=None):
    """Validate source expected word, symbol+offset instruction, then target word.

    Branch expected constants relocate only after the original word matches and
    its exact callee maps to the target branch's callee. MOVW/MOVT pointers
    require a complete register/condition pair and eligible named data mapping.
    Other numeric expectations stay exact. Data slots never masquerade as code.
    """
    kind = hook['kind']
    if hook.get('relocation_error'):
        raise stock_code.SymbolError(hook['relocation_error'])
    if kind in mod.TABLE_KINDS:
        return None
    if kind == 8:
        return verify_call(hook, rows, lr, rr, target_firmware=target_firmware)
    if kind == 11:
        return verify_insn_call(hook, rows, lr, rr)
    site = (hook['name'], 0) if kind == 4 else hook['site']
    if not site:
        raise stock_code.SymbolError('raw hook address has no stock symbol relocation')
    name, offset = site
    row = rows.get(name)
    if not row:
        raise stock_code.SymbolError(f'{name}: hook symbol unresolved')
    if kind == mod.mod_entry.ENTRY_KIND:
        if row['kind'] != 'function':
            raise stock_code.SymbolError(f'{name}: typed entry hook requires a stock function')
        address = int(row['other_address'], 0)
        return mod.mod_entry.arm32_site(hook, address, lambda at: int.from_bytes(rr(at, 4), 'little'))
    if row.get('tier') == maps.NATIVE_FUNCTION_GRADE:
        word = json.loads(row.get('evidence') or '{}').get('insn_hooks', {}).get(hex(offset))
        if kind != 5 or word is None or hook['expected_symbol'] or hook.get('target_site') or hook.get('target_word') is not None:
            raise stock_code.SymbolError('target-native functions cannot authorize paired instruction hooks or overrides')
        address, word = int(row['other_address'], 0)+offset, int(word, 0)
        old = int.from_bytes(rr(address, 4), 'little')
        if not old == word == hook['expected']:
            raise stock_code.SymbolError(f'{name}+{offset:#x}: expected {hook["expected"]:#010x}, reviewed {word:#010x}, stock {old:#010x}')
        return dict(name=hook['name'], symbol=name, offset=offset, x70_address=None, address=address,
                    other_unit=row['other_unit'], x70_word=None, stock_word=old, expected_word=old,
                    normalized=None, kind=kind, reference='target-only reviewed instruction site')
    if row.get('tier') == 'reviewed-native-data':
        if kind != 3 or offset != 0 or not hook['expected_symbol'] or hook.get('target_site'):
            raise stock_code.SymbolError('native data permits only an exact-slot word hook with symbolic expectation')
        ename, eoffset = hook['expected_symbol']
        expected_row = rows.get(ename)
        if not expected_row or expected_row['kind'] != 'function' or eoffset:
            raise stock_code.SymbolError('native data slot expectation needs an eligible function entry')
        address = int(row['other_address'], 0)
        old = int.from_bytes(rr(address, 4), 'little')
        expected = int(expected_row['other_address'], 0)
        if address % 4 or old != expected:
            raise stock_code.SymbolError('native data slot stock pointer differs from symbolic expectation')
        return dict(name=hook['name'], symbol=name, offset=0, x70_address=None, address=address,
                    other_unit=row['other_unit'], x70_word=None, stock_word=old,
                    expected_word=expected, normalized=None, kind=kind,
                    reference='target-only reviewed data derivation')
    target_offset = offset
    paired_site = None
    if hook.get('target_site'):
        target_name, target_offset = hook['target_site']
        if kind != 3 or row['kind'] != 'data' or target_name != name:
            raise stock_code.SymbolError('paired word sites require the same mapped data symbol')
        paired_site = dict(data_symbol=name, source_offset=offset, target_offset=target_offset)
    elif kind == 3 and row['kind'] == 'data' and offset:
        source_address = int(row['x70_address'],0)+offset
        slots = [r for r in reference_rows(rows, source_address, 'data')
                 if r.get('x70_unit','main')==row.get('x70_unit','main')
                 and r.get('other_unit','main')==row.get('other_unit','main')]
        destinations = {int(r['other_address'],0) for r in slots}
        if len(destinations)>1:
            raise stock_code.SymbolError('Exact named data slot has conflicting target mappings')
        if destinations:
            destination, = destinations
            target_offset=destination-int(row['other_address'],0)
            paired_site=dict(data_symbol=name,source_offset=offset,target_offset=target_offset,
                             exact_slot_symbols=sorted(r['name'] for r in slots))
    a, b = int(row['x70_address'], 0)+offset, int(row['other_address'], 0)+target_offset
    if a % 4 or b % 4:
        raise stock_code.SymbolError('unaligned hook')
    old_a = int.from_bytes(lr(a, 4), 'little')
    expected = hook['expected']
    if hook['expected_symbol']:
        ename, eoffset = hook['expected_symbol']
        erow = rows.get(ename)
        if not erow:
            raise stock_code.SymbolError(f'{ename}: expected stock symbol unresolved')
        if erow.get('tier') == maps.NATIVE_FUNCTION_GRADE:
            raise stock_code.SymbolError('target-native functions cannot provide paired hook expectations')
        expected_a = int(erow['x70_address'], 0)+eoffset
        expected_b = int(erow['other_address'], 0)+eoffset
    else:
        expected_a = expected_b = expected
    target_word = hook.get('target_word')
    if target_word is not None:
        if kind not in (3, 5) or hook['expected_symbol']:
            raise stock_code.SymbolError('target stock word belongs to an instruction or data word hook')
        expected_b = target_word
    if kind in (3, 5) or (kind in (1, 2) and expected_a):
        if expected_a != old_a:
            raise stock_code.SymbolError(f'X70 expected {expected_a:#010x}, stock {old_a:#010x} at {a:#x}')
    if site_policy is not None:
        selected = site_policy(hook,row,lr,rr,a)
        if selected is not None:return selected
    normalized = None
    pointer_input = None
    policy_result = None
    if row['kind'] == 'function':
        if kind == 3 and not hook['expected_symbol']:
            pointer_input = pointer_expectation(row,rows,lr,rr,a)
            if pointer_input is not None:
                b = pointer_input['target_site']
                target_offset = b-int(row['other_address'],0)
        old_b = int.from_bytes(rr(b,4),'little')
        for prefix, address in (('x70', a), ('other', b)):
            if not any(lo <= address and address+4 <= hi for lo, hi in json.loads(row[prefix+'_ranges'])):
                raise stock_code.SymbolError(f'{name}+{offset:#x}: outside {prefix} paired function body')
        normalized = maps.normalized(lr, a)
        other = maps.normalized(rr, b)
        if kind in (3, 5) and not hook['expected_symbol'] and expected_b != old_b:
            if kind == 3 and pointer_input is not None:expected_b = old_b
            elif word_policy is not None:
                policy_result = word_policy(hook,row,lr,rr,a,b)
                if policy_result is not None:
                    expected_b = policy_result['expected_word']
                    if 'target_site' in policy_result:
                        b = policy_result['target_site']
                        target_offset = b - int(row['other_address'], 0)
                        old_b = int.from_bytes(rr(b, 4), 'little')
        if normalized != other and pointer_input is None and target_word is None and policy_result is None:
            raise stock_code.SymbolError(f'{name}+{offset:#x}: instruction changed: {normalized!r} -> {other!r}')
        branch_a, branch_b = mod.decode_branch(old_a, a), mod.decode_branch(old_b, b)
        if branch_a or branch_b:
            if not branch_a or not branch_b or branch_a['cond'] != branch_b['cond'] or branch_a['link'] != branch_b['link']:
                raise stock_code.SymbolError('branch instruction changed')
            # Internal branch: same paired function offset. External: exact paired entry.
            callee = next(iter(reference_rows(rows, branch_a['target'], 'function')), None)
            if callee:
                destination = int(callee['other_address'], 0)
            elif any(lo <= branch_a['target'] < hi for lo, hi in json.loads(row['x70_ranges'])):
                destination = int(row['other_address'], 0)+branch_a['target']-int(row['x70_address'], 0)
            else:
                raise stock_code.SymbolError(f"branch callee {branch_a['target']:#x} has no eligible symbol map entry")
            if branch_b['target'] != destination:
                raise stock_code.SymbolError(f'branch callee changed: expected {destination:#x}, got {branch_b["target"]:#x}')
            if not hook['expected_symbol'] and expected_a == old_a:
                expected_b = mod.encode_branch(b, destination, branch_a['link'], branch_a['cond'])
    elif kind != 3:
        raise stock_code.SymbolError('instruction hook requires a function symbol')
    else:
        old_b = int.from_bytes(rr(b,4),'little')
    if kind in (3, 5) or (kind in (1, 2) and expected_a):
        if expected_b != old_b:
            raise stock_code.SymbolError(f'target expected {expected_b:#010x}, stock {old_b:#010x} at {b:#x}')
    if kind in (1, 2):
        branch = mod.decode_branch(old_b, b)
        if not branch or branch['link'] != (kind == 1):
            raise stock_code.SymbolError('stock word is not the declared branch kind')
    return dict(name=hook['name'], symbol=name, offset=target_offset, x70_address=a, address=b,
                other_unit=row.get('other_unit', 'main'),
                x70_word=old_a, stock_word=old_b,
                expected_word=old_b if kind in (1, 2, 4) and not expected_a else expected_b,
                normalized=normalized, kind=kind,
                **(dict(semantic_site=dict(paired_word=paired_site)) if paired_site else
                   dict(semantic_site=dict(pointer_input=pointer_input)) if pointer_input else {}),
                **(dict(semantic_site=policy_result['semantic_site']) if policy_result else {}))


def stock_symbols(target):
    firmware = maps.registry.load(target['firmware'])
    rows, _ = maps.load_map(mod.ROOT/target['symbol_map'], firmware,
                            units=target.get('stock_units', ['main']))
    return {n: int(r['other_address'], 0) for n, r in rows.items()}


_BITMAP_VARIANT_HOOK_PREFIX = 'x70_bitmap_variants_admit_'


def _bitmap_variant_workspace(objects):
    roots = set()
    for owner, object_path in objects:
        if owner != 'lib-resources':
            continue
        parts = Path(object_path).resolve().parts
        matches = [index for index in range(len(parts) - 1)
                   if parts[index:index + 2] == ('obj', 'lib-resources')]
        if len(matches) != 1 or not matches[0]:
            raise stock_code.SymbolError('lib-resources object is outside its generated build workspace')
        roots.add(Path(*parts[:matches[0]]))
    if len(roots) > 1:
        raise stock_code.SymbolError('lib-resources objects come from different build workspaces')
    return next(iter(roots), None)


def _bitmap_variant_inputs(objects, target, generated=None):
    """Load target-selected variant metadata only for resource-bearing builds."""
    resource_objects = [Path(path) for owner, path in objects if owner == 'lib-resources']
    if not resource_objects:
        return None
    firmware_id = target.get('firmware')
    if not isinstance(firmware_id, str) or not firmware_id:
        raise stock_code.SymbolError('bitmap variant target firmware identity is missing')
    try:
        firmware = maps.registry.load(firmware_id)
    except maps.registry.RegistryError as error:
        raise stock_code.SymbolError(f'bitmap variant target firmware is unavailable: {error}') from error
    policy_path = stock_facts.registered_ledger_file(firmware, 'bitmap-variant-admission.policy.json')
    if generated is None:
        workspace = _bitmap_variant_workspace(objects)
        generated = workspace / 'src' / 'lib-resources' / 'gen' if workspace is not None else None
    if not policy_path.is_file():
        if generated is not None:
            if any((generated / name).exists() for name in
                   ('bitmap_variant_discovery.json', 'bitmap_variant_plan.json')):
                raise stock_code.SymbolError('generated bitmap variant proof has no selected target policy')
        return None
    if generated is None:
        raise stock_code.SymbolError('selected bitmap variant policy has no lib-resources build workspace')
    discovery_path = generated / 'bitmap_variant_discovery.json'
    plan_path = generated / 'bitmap_variant_plan.json'
    try:
        policy = json.loads(policy_path.read_text())
        discovery = json.loads(discovery_path.read_text())
        plan = json.loads(plan_path.read_text())
    except FileNotFoundError as error:
        missing = Path(error.filename) if error.filename else error
        raise stock_code.SymbolError(f'bitmap variant build input is missing: {missing}') from error
    except json.JSONDecodeError as error:
        raise stock_code.SymbolError(f'bitmap variant build input is invalid JSON: {error}') from error
    if not isinstance(plan, dict) or not isinstance(plan.get('hooks'), list):
        raise stock_code.SymbolError('generated bitmap variant plan has no hook list')
    names = [hook.get('name') for hook in plan['hooks'] if isinstance(hook, dict)]
    if (not names or len(names) != len(plan['hooks'])
            or any(not isinstance(name, str) or not name.startswith(_BITMAP_VARIANT_HOOK_PREFIX)
                   for name in names)
            or len(names) != len(set(names))):
        raise stock_code.SymbolError('generated bitmap variant plan has an invalid hook set')
    return dict(firmware=firmware, policy=policy, discovery=discovery, plan=plan,
                names=frozenset(names))


def _bitmap_variant_readers(inputs, target):
    target_units = target.get('stock_units', ['main'])
    if not isinstance(target_units, list) or len(target_units) != len(set(target_units)):
        raise stock_code.SymbolError('bitmap variant target stock units are malformed')
    discovery = inputs['discovery']
    candidates = discovery.get('candidates') if isinstance(discovery, dict) else None
    if not isinstance(candidates, list) or not candidates:
        raise stock_code.SymbolError('bitmap variant discovery has no target candidates')
    units = set()
    for candidate in candidates:
        function = candidate.get('function') if isinstance(candidate, dict) else None
        if not isinstance(function, dict) or not isinstance(function.get('unit'), str):
            raise stock_code.SymbolError('bitmap variant candidate has no target unit')
        units.add(function['unit'])
        callers = candidate.get('callers')
        if not isinstance(callers, list) or not callers:
            raise stock_code.SymbolError('bitmap variant candidate has no callers')
        for caller in callers:
            body = caller.get('function') if isinstance(caller, dict) else None
            if not isinstance(body, dict) or not isinstance(body.get('unit'), str):
                raise stock_code.SymbolError('bitmap variant caller has no target unit')
            units.add(body['unit'])
    if not units <= set(target_units):
        raise stock_code.SymbolError('bitmap variant discovery uses a unit outside target stock_units')
    try:
        target_readers = {
            unit: stock_code.reader(maps.unit_images(inputs['firmware'], unit))
            for unit in sorted(units)
        }
        source_reader = stock_code.reader(maps.registry.regions(maps.registry.load('x70-110')))
    except (maps.registry.RegistryError, stock_code.SymbolError) as error:
        raise stock_code.SymbolError(f'cannot create unit-specific bitmap variant readers: {error}') from error
    return source_reader, target_readers


def verify_bitmap_variant_records(records, objects, target, elf, *, generated=None):
    """Verify generated variant records when a target policy owns resources.

    Builds without a target policy or lib-resources object are unaffected.
    Once both select this feature, missing generated JSON or records is an
    error rather than an implicit no-op.
    """
    inputs = _bitmap_variant_inputs(objects, target, generated)
    if inputs is None:
        if any(isinstance(record, dict)
               and isinstance(record.get('name'), str)
               and record['name'].startswith(_BITMAP_VARIANT_HOOK_PREFIX)
               for record in records):
            raise stock_code.SymbolError('generated bitmap variant records have no selected policy and resource owner')
        return None
    if elf is None:
        raise stock_code.SymbolError('linked ELF is required for bitmap variant record verification')
    expected_names = inputs['names']
    if not any(isinstance(record, dict) and record.get('name') in expected_names
               for record in records):
        raise stock_code.SymbolError('selected bitmap variant policy and lib-resources object produced no generated records')
    source_reader, target_readers = _bitmap_variant_readers(inputs, target)
    try:
        from decomp.tools.mod_bitmap_variant_records import verify as verify_variant_records
        return verify_variant_records(
            discovery=inputs['discovery'], policy=inputs['policy'],
            firmware_id=target['firmware'], plan=inputs['plan'], elf=elf,
            records=records, source_read=source_reader,
            target_readers=target_readers)
    except (ValueError, TypeError, KeyError) as error:
        raise stock_code.SymbolError(f'bitmap variant record verification failed: {error}') from error


def _bitmap_admission_inputs(objects, target, generated=None):
    if not any(owner == 'lib-resources' for owner, _ in objects):
        return None
    firmware = maps.registry.load(target['firmware'])
    policy_path = stock_facts.registered_ledger_file(firmware, 'bitmap-admission-sites.policy.json')
    if generated is None:
        generated = _bitmap_variant_workspace(objects)/'src/lib-resources/gen'
    plan_path = generated/'bitmap_admission_plan.json'
    proof_path = generated/'bitmap_admission_proof.json'
    if not policy_path.is_file():
        if plan_path.exists() or proof_path.exists():
            raise stock_code.SymbolError('generated bitmap admission proof has no selected target policy')
        return None
    try:
        policy = json.loads(policy_path.read_text())
        plan = json.loads(plan_path.read_text())
        proof = json.loads(proof_path.read_text())
    except (OSError, ValueError) as error:
        raise stock_code.SymbolError(f'bitmap admission build input is missing or invalid: {error}') from error
    if not isinstance(plan, dict) or plan.get('proof') != proof or not isinstance(plan.get('hooks'), list):
        raise stock_code.SymbolError('generated bitmap admission plan and proof disagree')
    names = [hook.get('name') for hook in plan['hooks'] if isinstance(hook, dict)]
    if not names or len(names) != len(plan['hooks']) or len(names) != len(set(names)):
        raise stock_code.SymbolError('generated bitmap admission plan has an invalid hook set')
    return dict(firmware=firmware, policy=policy, plan=plan, names=frozenset(names))


def verify_bitmap_admission_records(records, objects, target, elf, *, generated=None):
    """Recompute selected admission sites and verify their linked records."""
    inputs = _bitmap_admission_inputs(objects, target, generated)
    if inputs is None:
        return None
    if elf is None:
        raise stock_code.SymbolError('linked ELF is required for bitmap admission verification')
    try:
        from decomp.tools.mod_bitmap_admission_hooks import generate
        from decomp.tools.mod_bitmap_admission_records import verify
        firmware, policy = inputs['firmware'], inputs['policy']
        unit = policy['unit']
        manifest = maps.registry.mapped_manifest(firmware, unit=unit)
        sections = [section for section in manifest['sections']
                    if section.get('executable') and section['sha256'] == policy['unit_sha256']]
        if len(sections) != 1:
            raise ValueError('bitmap admission policy does not select one executable stock section')
        section = sections[0]
        data = (mod.ROOT/section['file']).read_bytes()
        source = maps.registry.load('x70-110')
        if target.get('symbol_map'):
            rows, _ = maps.load_map(mod.ROOT/target['symbol_map'], firmware,
                                    units=target.get('stock_units', ['main']))
        else:
            _, _, rows, _ = load_target(target['name'])
        source_read = stock_code.reader(maps.registry.regions(source))
        fresh = generate(target, rows, source_read,
                         dict(unit=unit, base=section['address'], data=data),
                         source_symbols=mod.build.read_symbols('app'),
                         source_functions=maps.corpus_functions(source, 'main'),
                         target_functions=maps.corpus_functions(firmware, unit), graph=policy)
        target_readers = {unit: stock_code.reader(maps.unit_images(firmware, unit))}
        return verify(fresh_plan=fresh, emitted_plan=inputs['plan'],
                      target_readers=target_readers, elf=elf, records=records)
    except (OSError, ValueError, KeyError, TypeError) as error:
        raise stock_code.SymbolError(f'bitmap admission record verification failed: {error}') from error


def verify_records(records, objects, target, stocks, *, aliases=None, elf=None, resource_generated=None):
    """Integration hook for mod.py: verify provenance before planning writes."""
    if target.get('symbol_map'):
        rows, _ = maps.load_map(mod.ROOT/target['symbol_map'], maps.registry.load(target['firmware']),
                               units=target.get('stock_units', ['main']))
    else:
        _, _, rows, _ = load_target(target['name'])
    if aliases:
        from decomp.tools import mod_availability
        rows=mod_availability.with_aliases(rows,aliases)
    lr = stock_code.reader(maps.registry.regions(maps.registry.load('x70-110')))
    rr = stock_code.reader([(s['base'], s['data']) for s in stocks])
    hooks = []
    for owner, obj in objects:
        _, source = object_inputs(obj)
        for hook in source:
            hook['mod'] = owner
        hooks += source
    if len(records) != len(hooks):
        raise stock_code.SymbolError('hook count changed during link')
    bitmap_variant_proof = verify_bitmap_variant_records(records, objects, target, elf, generated=resource_generated)
    bitmap_variant_names = ({item['name'] for item in bitmap_variant_proof['variants']}
                            if bitmap_variant_proof is not None else set())
    bitmap_admission_proof = verify_bitmap_admission_records(records, objects, target, elf, generated=resource_generated)
    bitmap_admission_names = ({item['name'] for item in bitmap_admission_proof['hooks']}
                              if bitmap_admission_proof is not None else set())
    native = not target.get('symbol_map')     # the decomp's own firmware: no port map
    from decomp.tools import mod_catalog
    from decomp.tools import mod_film
    from decomp.tools import mod_image_size
    from decomp.tools import mod_hdmi
    from decomp.tools import mod_drive
    from decomp.tools import mod_menu_read_return
    from decomp.tools import mod_photometry
    from decomp.tools import mod_af_bl
    menu_return_policy=mod_menu_read_return.site_policy(target,rows)
    catalog_policy=mod_catalog.bound_policy(target,rows)
    film_policy=mod_film.site_policy(target,rows)
    image_size_policy=mod_image_size.site_policy(target,rows)
    hdmi_policy=mod_hdmi.site_policy(target,rows)
    drive_policy=mod_drive.site_policy(target,rows)
    photometry_policy=mod_photometry.site_policy(target,rows)
    af_bl_policy=mod_af_bl.site_policy(target,rows)
    for rec, hook in zip(records, hooks):
        if rec['kind'] != hook['kind'] or rec['name'] != hook['name'] or rec['mod'] != hook['mod']:
            raise stock_code.SymbolError('linked hook identity differs from source object')
        if hook['name'] in bitmap_variant_names or hook['name'] in bitmap_admission_names:
            continue
        image_size_hook = (hook.get('mod') == 'lib-menu-stock-choices/image-size-xt3'
                           and hook.get('name') == 'shape_image_size_current'
                           and hook['kind'] == 5)
        if (native and hook['kind'] not in (8, 11, mod.mod_entry.ENTRY_KIND) and not hook.get('target_site')
                and not image_size_hook):
            # On X70 itself only call hooks need resolving here (as before they
            # existed, native builds skipped this check); raw addresses and
            # movw/movt immediates link directly and plan_words verifies every
            # stock word.
            continue
        result = verify_hook(hook, rows, lr, rr, target_firmware=target['firmware'], word_policy=(
            catalog_policy if hook['mod']=='lib-resources/catalog' else None),
            site_policy=(film_policy if hook['mod']=='lib-films/picker' else
                         image_size_policy if image_size_hook else
                         hdmi_policy if hook['mod']=='lib-screen/exr2/panel-mirror' else
                         drive_policy if str(hook['mod']).startswith('lib-drive-modes') else
                         menu_return_policy if hook['mod']=='lib-menu' else
                         photometry_policy if hook['mod']=='lib-exposure/exr2/added-photometry' else
                         af_bl_policy if str(hook.get('mod')).startswith('lib-focus/exr2/') else None))
        if result is None:
            continue
        if hook['kind'] == mod.mod_entry.ENTRY_KIND:
            if rec['address'] != result['address']:
                raise stock_code.SymbolError(f"{rec['name']}: linked entry address differs from its checked symbol")
            continue
        address = int(rows[rec['name']]['other_address'], 0) if rec['kind'] == 4 else rec['address']
        expected = hook['expected']
        if hook['expected_symbol']:
            name, offset = hook['expected_symbol']
            expected = int(rows[name]['other_address'], 0)+offset
        selected_pointer = 'pointer_input' in result.get('semantic_site',{})
        selected_insn = 'insn_pointer' in result.get('semantic_site',{})
        selected_data = 'exact_slot_symbols' in result.get('semantic_site',{}).get('paired_word',{})
        selected_film = any(key in result.get('semantic_site',{})
                            for key in ('film_enum','film_compatibility_columns'))
        selected_image_size = 'image_size_current_value' in result.get('semantic_site',{})
        selected_hdmi = 'hdmi_through_panel' in result.get('semantic_site',{})
        selected_event = 'event_handler_slot' in result.get('semantic_site',{})
        selected_menu_return = 'menu_read_return' in result.get('semantic_site',{})
        selected_photometry = ('photometry_availability' in result.get('semantic_site',{})
                               or 'photometry_status' in result.get('semantic_site',{}))
        selected_photometry_insn = 'photometry_availability_insn' in result.get('semantic_site',{})
        selected_photometry_exif = 'photometry_exif' in result.get('semantic_site',{})
        selected_catalog_bound = 'catalog_bound' in result.get('semantic_site',{})
        selected_af_bl = 'af_bl' in result.get('semantic_site',{})
        if (selected_image_size or selected_hdmi or selected_menu_return
                or selected_photometry or selected_photometry_insn or selected_photometry_exif or selected_catalog_bound):
            # The record relocation preserves the X70 source offset. Its
            # target address is replaced below with the checked target-local
            # case selected from stock bytes.
            linked_address = int(rows[hook['site'][0]]['other_address'], 0)+hook['site'][1]
        else:
            linked_address = (int(rows[hook['site'][0]]['other_address'], 0)+hook['site'][1]
                              if hook['kind'] in (8, 11) or hook.get('target_site') or selected_pointer or selected_data or selected_film or selected_event or selected_photometry or selected_photometry_insn or selected_photometry_exif or selected_af_bl else result['address'])
        if address != linked_address or rec['expected'] != expected:
            raise stock_code.SymbolError(
                f"{rec['mod']} {rec['name']}: linked hook address/expectation differs from relocation provenance: "
                f"{address:#x} expects {rec['expected']:#x}, checked {linked_address:#x} {expected:#x}")
        rec['expected'] = result['expected_word']
        if 'replacement_word' in result:
            delta = hook['value'] ^ hook['expected']
            if (result.get('replacement_delta') != delta
                    or result['stock_word'] ^ result['replacement_word'] != delta):
                raise stock_code.SymbolError('target replacement differs from the declared change')
            rec['value'] = result['replacement_word']
        mask = result.get('replacement_register_mask',0)
        if mask:
            if rec['value'] & mask != result['x70_word'] & mask:
                raise stock_code.SymbolError('Film replacement comparison uses a different source register')
            rec['value'] = (rec['value'] & ~mask) | (result['stock_word'] & mask)
        if 'semantic_site' in result:rec['semantic_site']=result['semantic_site']
        if hook['kind'] == 8:
            rec.update(kind=1, address=result['address'], semantic_site=result['semantic_site'])
        elif hook['kind'] == 11:
            rec['address'] = result['address']
        elif hook.get('target_site') or selected_pointer or selected_data or selected_film or selected_image_size or selected_hdmi or selected_menu_return or selected_event or selected_photometry or selected_photometry_insn or selected_photometry_exif or selected_catalog_bound or selected_af_bl:
            rec['address'] = result['address']
    return bitmap_variant_proof


def print_report(result):
    if result.get('symbol_coverage_available') is False:
        print(f"{result['target']}: FAIL; compilation failed; symbol/hook coverage unavailable")
        for error in result['target_layout']['errors']:
            print(f'  layout: {error}')
        print(result['compile_error'])
        print(result.get('compile_diagnostics', ''))
        return
    print(f"{result['target']}: {'PASS' if result['ok'] else 'FAIL'}; "
          f"{len(result['resolved_symbols'])}/{len(result['required_symbols'])} symbols; "
          f"{len(result['hooks'])} stock hooks checked; {len(result['hook_failures'])} failed")
    for name, reason in result['unresolved'].items():
        print(f'  unresolved {name}: {reason}')
    for failure in result['hook_failures']:
        print(f"  hook {failure['name']}: {failure['error']}")
    for error in result.get('target_layout', {}).get('errors', []):
        print(f'  layout: {error}')
    if result.get('link_error'):
        print(result['link_error'])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest='command', required=True)
    b = commands.add_parser('build')
    b.add_argument('--mod', action='append', required=True)
    b.add_argument('--target', required=True)
    b.add_argument('--check', action='store_true')
    b.add_argument('--mode', choices=('image', 'runtime'), default='image')
    b.add_argument('--region', type=mod.parse_region)
    b.add_argument('--out', type=Path)
    args = parser.parse_args()
    try:
        if not args.check:
            target, *_ = load_target(args.target)
            require_region(target, args.region)
            raise stock_code.SymbolError('use mod.py for placement builds; this standalone entry point supports --check')
        from decomp.tools import mod_ninja_check

        # A port check diagnoses every requested mod; selecting a supported subset
        # would hide the missing imports this command is meant to report.
        generation = mod_ninja_check.build(mod_ninja_check.Request(
            tuple(args.mod), target=args.target, mode=args.mode, select_available=False))
        out = mod._ninja_cli_export(generation, args.out)
        result = json.loads((out / 'check.json').read_text())
        print(f'published {out}')
        print_report(result)
        return 0 if result['ok'] else 1
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(1, f'mod_port.py: {error}\n')


if __name__ == '__main__':
    sys.exit(main())
