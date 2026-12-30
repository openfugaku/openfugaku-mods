#!/usr/bin/env python3
"""Hash-pinned mod symbols from whole-corpus families; static analysis only.

Generate: mod_symbols.py generate ID [--reviews TSV] [--manual-pairs TSV]
Reviews have name, x70_address, other_address, review columns. Unreviewed weak
function pairs remain available to transfer inventory but are not mod exports.
Static mappings never claim execution confirmation.
Missing pairs can be supplied in ledger/mod-pairs-reviewed.tsv (or
--manual-pairs): those also require both full-body hashes and evidence.
The TSV and its .json sidecar are durable inputs, not a matching decomp.
"""
import argparse
import threading
import csv
import hashlib
import io
import json
import re
import struct
import sys
from collections import defaultdict
from collections.abc import Mapping
from functools import cache, cached_property
from pathlib import Path
from types import MappingProxyType

from decomp.tools import build
from decomp.tools import stock_code
from decomp.tools import stock_symbols
from tools import firmware_registry as registry
from tools.code_shape import Shape
from tools import corpus as family_corpus
from decomp.tools.arm_switches import decode_switch
from tools import prepared_inputs
from tools import stock_facts

ROOT = build.ROOT
FIELDS_V1 = ('name', 'x70_address', 'other_address', 'kind', 'tier', 'review',
          'x70_ranges', 'other_ranges', 'x70_sha256', 'other_sha256', 'evidence')
FIELDS = FIELDS_V1 + ('x70_unit', 'other_unit')
FUNCTION_GRADES = {'identical', 'same-code', 'call-site', 'weak'}
NATIVE_FUNCTION_GRADE = 'reviewed-native-function'
# Imports, then bodies that also declare reviewed instruction hook sites.
NATIVE_FUNCTION_LEDGERS = ('mod-native-functions.json', 'mod-native-hook-sites.json')
# One MiB bounds an identical-table proof; a longer object is not a table.
IDENTICAL_TABLE_LIMIT = 0x100000


def unit_images(entry, unit):
    """One bank plus resident code, never a flattened union of overlay banks."""
    images = registry.regions(entry) if unit == 'main' else registry.regions(entry, unit)
    return images if unit == 'main' else images + registry.regions(entry)


class SymbolRows(Mapping):
    """An immutable verification snapshot with name and reference-address lookup."""

    def __init__(self, rows, aliases=()):
        if isinstance(rows, MatchingSymbolRows):
            self._rows = _MatchingAliasRows(rows, aliases)
        else:
            self._rows = dict(rows)
            self._rows.update({name: rows[stock] for name, stock in dict(aliases).items() if stock in rows})

    def __iter__(self):
        return iter(self._rows)

    def __len__(self):
        return len(self._rows)

    def __getitem__(self, name):
        return self._rows[name]

    @cached_property
    def _reference_addresses(self):
        result = defaultdict(list)
        for row in self._rows.values():
            if row.get('x70_address'):
                result[row['kind'], int(row['x70_address'], 0)].append(row)
        return {key: tuple(values) for key, values in result.items()}

    def at_reference_address(self, address, kind):
        return self._reference_addresses.get((kind, address), ())


class MatchingSymbolRows(Mapping):
    """Matching firmware needs port metadata only for symbols a consumer reads."""

    def __init__(self, entry, symbols):
        self.entry = entry
        self.symbols = MappingProxyType(dict(symbols))
        self.records = {}

    @cached_property
    def bodies(self):
        return _corpus_function_ranges(self.entry)

    @cached_property
    def names(self):
        identifier = re.compile(r'[A-Za-z_]\w*(?::[A-Za-z_]\w*)?')
        return tuple(name for name in self.symbols if identifier.fullmatch(name))

    def __iter__(self):
        return iter(self.names)

    def __len__(self):
        return len(self.names)

    def __getitem__(self, name):
        if not re.fullmatch(r'[A-Za-z_]\w*(?::[A-Za-z_]\w*)?', name):
            raise KeyError(name)
        address = self.symbols[name]
        if name not in self.records:
            ranges = json.dumps(self.bodies.get(address, []))
            self.records[name] = dict(
                name=name, x70_address=hex(address), other_address=hex(address),
                kind='function' if address in self.bodies else 'data',
                tier='identical', review='', x70_ranges=ranges, other_ranges=ranges,
                x70_unit='main', other_unit='main')
        return self.records[name]


class _MatchingAliasRows(Mapping):
    """Add aliases without expanding every matching symbol's verification row."""

    def __init__(self, rows, aliases):
        self._rows = rows
        self._aliases = {name: rows[stock] for name, stock in dict(aliases).items() if stock in rows}
        self._added = tuple(name for name in self._aliases if name not in rows)

    def __iter__(self):
        yield from self._rows
        yield from self._added

    def __len__(self):
        return len(self._rows) + len(self._added)

    def __getitem__(self, name):
        if name in self._aliases:
            return self._aliases[name]
        return self._rows[name]


_CORPUS_FUNCTION_CACHE = {}
_CORPUS_FUNCTION_LOCK = threading.Lock()


def corpus_functions(entry, unit='main'):
    """Reuse parsed boundaries while every corpus, ledger, and image input matches."""
    return {address: [list(pair) for pair in ranges]
            for address, ranges in _corpus_function_ranges(entry, unit).items()}


def _function_bound_rows(entry, unit='main'):
    """(address, body_ranges) rows from the firmware's committed slice."""
    from tools import function_bounds

    return [(row.entry, row.body_ranges) for row in function_bounds.read(entry, unit)]


def _function_bound_signature_paths(entry):
    """Files whose change invalidates the parsed-bound cache."""
    from tools import function_bounds

    return [function_bounds.slice_path(entry)]


def _corpus_function_ranges(entry, unit='main'):
    if stock_symbols.facts() is not None:
        return stock_symbols.bodies(entry, unit)
    corrections = _boundary_corrections_path(entry)
    paths = _function_bound_signature_paths(entry)
    paths.append(registry.path(entry, 'ledger') / 'symbols.tsv')
    if corrections is not None:
        paths.append(corrections)
    for selected in (unit,) if unit == 'main' else (unit, 'main'):
        manifest_path = registry.unit_path(entry, 'mapped', selected) / 'manifest.json'
        paths.append(manifest_path)
        manifest = registry.mapped_manifest(entry, unit=selected)
        paths.extend(registry.ROOT / section['file'] for section in manifest['sections'])
    signatures = []
    for path in paths:
        try:
            state = path.stat()
            signature = (state.st_dev, state.st_ino, state.st_size, state.st_mtime_ns, state.st_ctime_ns)
        except FileNotFoundError:
            signature = None
        signatures.append((str(path), signature))
    identity = entry['id'], unit
    with _CORPUS_FUNCTION_LOCK:
        cached = _CORPUS_FUNCTION_CACHE.get(identity)
        if cached is None or cached[0] != signatures:
            result = MappingProxyType({address: tuple(tuple(pair) for pair in ranges)
                                       for address, ranges in _read_corpus_functions(entry, unit).items()})
            # A target's units plus the X70 reference must fit, or every call reparses.
            if len(_CORPUS_FUNCTION_CACHE) >= 16:
                _CORPUS_FUNCTION_CACHE.pop(next(iter(_CORPUS_FUNCTION_CACHE)))
            _CORPUS_FUNCTION_CACHE[identity] = signatures, result
        else:
            result = cached[1]
        return result


def corrected_bodies(entry, unit='main'):
    """The reviewed corrected bodies of one unit, verified against its stock bytes.

    Static locators read raw corpus boundaries; they overlay these entries so a
    switch body that automatic analysis split matches the boundaries mods use.
    """
    path = _boundary_corrections_path(entry)
    if path is None or not path.is_file():
        return {}
    addresses = [int(row['address'], 0) for row in json.loads(path.read_text())['functions']
                 if row['unit'] == unit]
    if not addresses:
        return {}
    functions = _corpus_function_ranges(entry, unit)
    return {address: [list(pair) for pair in functions[address]] for address in addresses}


def _boundary_corrections_path(entry):
    """Reviewed corrections for a registered firmware, or None for an entry the
    registry did not load: a synthesized entry that reuses a body's id is not
    that body's firmware."""
    if '_dir' not in entry:
        return None
    return stock_facts.ledger_file(entry['id'], 'function-boundary-corrections.json')


def _correct_function_boundaries(entry, unit, images, functions):
    """Apply reviewed corrections only while their complete stock bytes match."""
    path = _boundary_corrections_path(entry)
    if path is None or not path.is_file():
        return
    document = json.loads(path.read_text())
    if document['firmware_sha256'] != entry['source']['sha256']:
        raise stock_code.SymbolError(f'{path}: firmware hash mismatch')
    read = stock_code.reader(images)
    for row in document['functions']:
        if row['unit'] != unit:
            continue
        address = int(row['address'], 0)
        start, end = (int(value, 0) for value in row['witness'])
        ranges = [[int(a, 0), int(b, 0)] for a, b in row['ranges']]
        previous = functions.get(address)
        if (not previous or not row.get('evidence') or not ranges or
                start != address or end <= start or start % 4 or end % 4):
            raise stock_code.SymbolError(f'{path}: invalid correction for {address:#x}')
        if any(a < start or b > end or a >= b or a % 4 or b % 4
               for a, b in ranges) or any(a[1] > b[0] for a, b in zip(ranges, ranges[1:])):
            raise stock_code.SymbolError(f'{path}: invalid corrected ranges for {address:#x}')
        if not all(any(a <= lo and hi <= b for a, b in ranges) for lo, hi in previous):
            raise stock_code.SymbolError(f'{path}: corrected ranges omit corpus code for {address:#x}')
        if stock_code.digest(read(start, end-start)) != row['sha256']:
            raise stock_code.SymbolError(f'{path}: correction bytes/hash mismatch for {address:#x}')
        dispatch = int(row['switch']['dispatch'], 0)
        if not any(a <= dispatch and dispatch + 4 <= b for a, b in previous):
            raise stock_code.SymbolError(f'{path}: switch dispatch is outside original body')
        switch = decode_switch(dispatch, read, end, read(dispatch, 4))
        targets = tuple(int(target, 0) for target in row['switch']['targets'])
        if (switch is None or switch.targets != targets or
                not any(a <= switch.guard and switch.guard + 4 <= b for a, b in previous) or
                any(not any(a <= target and target + 4 <= b for a, b in ranges)
                    for target in targets) or
                any(a <= slot < b for slot in switch.table_words for a, b in ranges)):
            raise stock_code.SymbolError(f'{path}: bounded switch proof failed for {address:#x}')
        for other, other_ranges in functions.items():
            if other == address:
                continue
            if any(a < hi and lo < b for a, b in ranges for lo, hi in other_ranges):
                raise stock_code.SymbolError(f'{path}: correction overlaps function {other:#x}')
        functions[address] = ranges


def _read_corpus_functions(entry, unit='main'):
    result = {}
    for address, body_ranges in _function_bound_rows(entry, unit):
        ranges = [[int(a, 16), int(b, 16)+1] for a, b in
                  (item.split('-') for item in body_ranges.split(',') if '-' in item)]
        if ranges:
            result[address] = ranges
    try:
        for row in family_corpus.curated_extents(entry,unit,unit_images(entry,unit),result):
            result[row['address']] = [[row['address'],row['end']]]
    except ValueError as error:
        raise stock_code.SymbolError(str(error)) from error
    _correct_function_boundaries(entry, unit, unit_images(entry, unit), result)
    return result


def stale_corpus_note(entry, unit):
    """Name a corpus exported before its unit gained or changed sections."""
    def sections(kind):
        path = registry.unit_path(entry, kind, unit) / 'manifest.json'
        return sorted((s['name'], s['address'], s.get('sha256'))
                      for s in json.loads(path.read_text())['sections'])
    try:
        if sections('corpus') == sections('mapped'):
            return ''
    except (OSError, KeyError, json.JSONDecodeError, registry.RegistryError):
        return ''
    flag = '' if unit == 'main' else f' --unit {unit}'
    return (f'; the {entry["id"]} {unit} corpus predates its mapped sections, '
            f're-export it (tools/export_arm_corpus.py --firmware {entry["id"]}{flag})')


def normalized(read, address):
    from decomp.tools import normalized_code
    i = stock_code.instruction(read, address)
    return normalized_code.normalize(address, i.mnemonic, i.op_str, read, normalized_code.is_address_or_alias)


def references_data(read, ranges, addresses, alias):
    """Cheap exact A32 literal/MOVW+MOVT filter before full normalization."""
    wanted=set(addresses) | {a+alias for a in addresses if alias}
    for lo,hi in ranges:
        if lo % 4 or (hi-lo) % 4:
            return True  # Leave unusual corpus geometry to the full decoder.
        words=struct.unpack('<'+'I'*((hi-lo)//4),read(lo,hi-lo))
        for offset,word in enumerate(words):
            address=lo+offset*4
            if word & 0x0f7f0000 == 0x051f0000 and word >> 28 != 15:
                displacement=word & 0xfff
                pool=address+8+(displacement if word & 0x800000 else -displacement)
                try:value=int.from_bytes(read(pool,4),'little')
                except stock_code.SymbolError:continue
                if value in wanted:return True
            if (word & 0x0ff00000 == 0x03000000 and word >> 28 != 15
                    and offset+1 < len(words)):
                high=words[offset+1]
                if high & 0x0ff00000 == 0x03400000 and not (word ^ high) & 0xf000f000:
                    register=(word>>12)&15
                    value=(word & 0xfff)|((word>>4)&0xf000)|((high & 0xfff)<<16)|((high>>4 & 0xf000)<<16)
                    if register != 15 and value in wanted:return True
    return False


def derive_data(pairs, left_funcs, right_funcs, left_read, right_read, symbols,
                aliases=(0x40000000, 0x40000000), right_units=None, data_unit=None, minimum_witnesses=2):
    """Exact symbol bases in identical paired code, with no conflicting targets.

    Never infer a field from a nearby pointer. No MMIO transfer, size/layout or
    initialization claim. Consistency of pointer uses is evidence of an address,
    not proof that a C struct or hardware meaning transfers.
    """
    import capstone
    from decomp.tools import normalized_code
    md = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_ARM)
    data = defaultdict(list)
    for name, address in symbols.items():
        if address not in left_funcs and re.fullmatch(r'[A-Za-z_]\w*(?::[A-Za-z_]\w*)?', name):
            data[address].append(name)
    if not data:return {}
    votes = defaultdict(lambda: defaultdict(dict))
    for index, p in enumerate(pairs):
        if index % 2000 == 0:
            print(f'literal evidence: {index}/{len(pairs)} pairs', file=sys.stderr, flush=True)
        if p['grade'] != 'identical':
            continue
        a, b = int(p['x70_entry'], 16), int(p['other_entry'], 16)
        unit = p.get('other_unit', 'main')
        rf, rr = right_units[unit] if right_units else (right_funcs, right_read)
        if a not in left_funcs or b not in rf:
            continue
        if not references_data(left_read,left_funcs[a],data,aliases[0]):
            continue
        l = normalized_code.disassemble(left_read, left_funcs[a], md, normalized_code.is_address_or_alias)
        r = normalized_code.disassemble(rr, rf[b], md, normalized_code.is_address_or_alias)
        if not l or not r or [v[1] for v in l] != [v[1] for v in r]:
            continue
        for x, y in zip(l, r):
            if x[1] is None:
                continue
            mnemonic = x[1].split(' ', 1)[0]
            form = 'movw-movt' if mnemonic.startswith('movw') else 'ldr-pc'
            if form == 'movw-movt':
                if not any(lo <= x[0] and x[0]+8 <= hi for lo,hi in left_funcs[a]) or not any(lo <= y[0] and y[0]+8 <= hi for lo,hi in rf[b]):
                    continue
                lx, ly = stock_code.mov_pointer(left_read, x[0]), stock_code.mov_pointer(rr, y[0])
            elif mnemonic.startswith('ldr'):
                lx, ly = stock_code.literal(left_read, x[0]), stock_code.literal(rr, y[0])
            else:
                continue
            if not lx or not ly or lx[:2] != ly[:2]:
                continue
            # Preserve cached/uncached choice; aliases come from each registry.
            lv, rv = lx[3], ly[3]
            la = aliases[0] if aliases[0] and lv >= aliases[0] else 0
            ra = aliases[1] if aliases[1] and rv >= aliases[1] else 0
            if bool(la) != bool(ra):
                continue
            source, target = lv-la, rv-ra
            if source not in data or not 0x40000 <= target < 0x10000000 or target in rf:
                continue
            owner = data_unit(unit, target) if data_unit else 'main'
            if owner is None:
                continue  # resident literal cannot select an overlapping bank
            evidence = dict(x70_function=f'{a:#010x}', other_function=f'{b:#010x}',
                            x70_load=f'{x[0]:#010x}', other_load=f'{y[0]:#010x}',
                            x70_pool=f'{lx[2]:#010x}', other_pool=f'{ly[2]:#010x}',
                            x70_value=f'{lv:#010x}', other_value=f'{rv:#010x}')
            if form != 'ldr-pc':
                evidence['form'] = form
            if right_units:
                evidence.update(other_unit=unit, other_data_unit=owner)
            votes[source][(owner, target)][a] = evidence
    result = {}
    for source, candidates in votes.items():
        if len(candidates) != 1:
            continue
        (_, target), witnesses = next(iter(candidates.items()))
        if len(witnesses) >= minimum_witnesses:
            for name in data[source]:
                result[name] = (target, [witnesses[k] for k in sorted(witnesses)[:2]])
    return result


def manual_functions(path, symbols, lf, rf, lr, rr, existing, right_units=None, reviews=None):
    """Explicitly reviewed new pairs; never overwrite a published pairing."""
    rows = []
    names = set()
    if reviews is None:
        reviews = csv.DictReader(io.StringIO(path.read_text()), delimiter='\t')
    for review in reviews:
        name = review['name']
        a, b = int(review['x70_address'], 0), int(review['other_address'], 0)
        unit = review.get('other_unit') or 'main'
        if right_units is not None:
            if unit not in right_units:
                raise stock_code.SymbolError(f'{name}: manual pair unit lacks a corpus')
            target_funcs, target_read = right_units[unit]
        elif unit != 'main':
            raise stock_code.SymbolError(f'{name}: manual pair requires a unit reader')
        else:
            target_funcs, target_read = rf, rr
        if name in names:
            raise stock_code.SymbolError(f'{name}: manual pair duplicates a name')
        if name in existing:
            previous = existing[name] if isinstance(existing, dict) else None
            if not previous or (int(previous['x70_address'], 0), int(previous['other_address'], 0),
                                previous.get('other_unit', 'main')) != (a, b, unit):
                # A byte-verified manual pair corrects an uncertain auto pairing:
                #   - a same-code/call-site/weak twin setter, where byte similarity
                #     picked the wrong instruction-identical sibling (the manual
                #     review disambiguates by trace string), or
                #   - a semantic-role query (reviewed_body.QUERY_ROLES) whose numeric
                #     literal moved roles (e.g. ov48_query_kind4_code_9a's 0x9a body
                #     is FUNC_CONT on x100t while the role is CUSTOM_SET_CALL).
                # An `identical` auto pairing is only overridden for a role shift.
                from tools.bringup.locators import reviewed_body
                # Only a known auto pairing can be corrected; an existing
                # name with no pairing details is still a duplicate.
                auto_tier = previous.get('tier') if previous else None
                if not previous or (auto_tier == 'identical' and name not in reviewed_body.QUERY_ROLES):
                    raise stock_code.SymbolError(f'{name}: manual pair duplicates a different existing pair')
        if symbols.get(name) != a or a not in lf or b not in target_funcs:
            raise stock_code.SymbolError(f'{name}: manual pair needs exact stock symbol and corpus entries')
        if not review['review'].strip() or not review['evidence'].strip():
            raise stock_code.SymbolError(f'{name}: manual pair needs review and evidence')
        for prefix, read, ranges in (('x70', lr, lf[a]), ('other', target_read, target_funcs[b])):
            if stock_code.range_hash(read, ranges) != review[prefix+'_sha256']:
                raise stock_code.SymbolError(f'{name}: manual {prefix} bytes/hash mismatch')
        rows.append(dict(name=name, x70_address=f'{a:#010x}', other_address=f'{b:#010x}',
                         kind='function', tier='call-site', review=review['review'],
                         x70_ranges=json.dumps(lf[a], separators=(',', ':')),
                         other_ranges=json.dumps(target_funcs[b], separators=(',', ':')),
                         x70_sha256=review['x70_sha256'], other_sha256=review['other_sha256'],
                         evidence=review['evidence'], x70_unit='main', other_unit=unit))
        names.add(name)
    return rows


def reviewed_layout_data(path, firmware, symbols):
    """Explicit reviewed data bases, separate from automatic literal evidence.

    Both image proofs, exact source symbol, target unit and layout digest are
    required. A manual review never weakens the two-identical-witness rule.
    """
    from decomp.tools import mod_layout
    target = dict(firmware=firmware['id'], firmware_sha256=firmware['source']['sha256'],
                  layout_map=str(path.relative_to(ROOT)))
    try:
        identity, fields = mod_layout.load(target)
    except mod_layout.LayoutError as error:
        raise stock_code.SymbolError(str(error)) from error
    data = json.loads(path.read_text())
    result = []
    for name, field in fields.items():
        values = field['constants']
        if field['status'] != 'reviewed' or not {'SOURCE_BASE', 'BASE'} <= values.keys():
            continue
        symbol = field.get('base_symbol')
        unit = field.get('symbol_unit')
        if symbols.get(symbol) != values['SOURCE_BASE'] or unit not in registry.unit_names(firmware):
            raise stock_code.SymbolError(f'{name}: reviewed base needs exact source symbol and registered target unit')
        proof_firmwares = {data['proofs'][p]['firmware'] for p in field['proofs']}
        if not {'x70-110', firmware['id']} <= proof_firmwares:
            raise stock_code.SymbolError(f'{name}: reviewed data needs both firmware proofs')
        result.append(dict(name=symbol, x70_address=hex(values['SOURCE_BASE']), other_address=hex(values['BASE']),
                           kind='data', tier='reviewed-data', review=field['review'],
                           x70_ranges='[]', other_ranges='[]', x70_sha256='', other_sha256='',
                           evidence=json.dumps(dict(layout_map=target['layout_map'], field=name,
                                                    map_sha256=identity['map_sha256']), separators=(',', ':')),
                           x70_unit='main', other_unit=unit))
    if len({r['name'] for r in result}) != len(result):
        raise stock_code.SymbolError('duplicate reviewed data symbol')
    return result


def reviewed_native_data(path, firmware):
    """Target-only data exports with reviewed, byte-pinned pointer derivations.

    These have no X70 counterpart. They cannot authorize instruction hooks.
    """
    document = json.loads(path.read_text())
    if document.get('schema') != 1 or document.get('firmware') != firmware['id'] or \
            document.get('firmware_sha256') != firmware['source']['sha256']:
        raise stock_code.SymbolError('native data firmware identity mismatch')
    result = []
    for export in document['exports']:
        name, unit = export['name'], export['unit']
        if not re.fullmatch(r'[A-Za-z_]\w*', name) or unit not in registry.unit_names(firmware):
            raise stock_code.SymbolError('native data needs a valid name and registered unit')
        if not export['review'].strip() or not export['evidence'].strip():
            raise stock_code.SymbolError('native data needs review and evidence')
        read = stock_code.reader(unit_images(firmware, unit))
        ranges = [[int(a, 0), int(b, 0)] for a, b in export['ranges']]
        address = int(export['address'], 0)
        derivation = export['derivation']
        root, base = int(derivation['pointer_address'], 0), int(derivation['base'], 0)
        offset, expected = int(derivation['offset'], 0), int(derivation['expected'], 0)
        if not ranges or any(a >= b for a, b in ranges) or address % 4 or root % 4 or offset % 4 or \
                not all(any(a <= v and v+4 <= b for a, b in ranges) for v in (root, address)):
            raise stock_code.SymbolError('native data derivation requires aligned, covered pointer words')
        if stock_code.range_hash(read, ranges) != export['sha256']:
            raise stock_code.SymbolError('native data proof bytes/hash mismatch')
        if int.from_bytes(read(root, 4), 'little') != base or base+offset != address or \
                int.from_bytes(read(address, 4), 'little') != expected:
            raise stock_code.SymbolError('native data pointer derivation mismatch')
        result.append(dict(name=name, x70_address='', other_address=hex(address), kind='data',
                           tier='reviewed-native-data', review=export['review'], x70_ranges='[]',
                           other_ranges=json.dumps(ranges, separators=(',', ':')), x70_sha256='',
                           other_sha256=export['sha256'], x70_unit='', other_unit=unit,
                           evidence=json.dumps(dict(native_review=str(path.relative_to(ROOT)),
                                                    sha256=stock_code.digest(path.read_bytes())), separators=(',', ':'))))
    if len({r['name'] for r in result}) != len(result):
        raise stock_code.SymbolError('duplicate native data export')
    return result


def reviewed_native_functions(facts, firmware):
    """Load narrowly reviewed XT1-native imports without inventing X70 pairs."""
    if firmware.get('id') != 'xt1-552':
        return {}
    try:
        ledger_path = stock_facts.registered_ledger_file(firmware, 'mod-native-functions.json')
    except registry.RegistryError:
        return {}
    if not ledger_path.is_file():
        return {}
    try:
        ledger = json.loads(ledger_path.read_text())
    except (OSError, json.JSONDecodeError) as error:
        raise stock_code.SymbolError(f'{ledger_path}: invalid native function ledger: {error}') from error
    if (ledger.get('schema') != 1 or ledger.get('firmware') != firmware['id'] or
            ledger.get('firmware_sha256') != firmware['source']['sha256']):
        raise stock_code.SymbolError('native function firmware identity mismatch')
    exports = ledger.get('exports')
    expected_names = {'xt1_cfgdata_read_byte_direct', 'xt1_stock_text_draw_bytes'}
    if (not isinstance(exports, list) or len(exports) != len(expected_names) or
            any(not isinstance(export, dict) for export in exports)):
        raise stock_code.SymbolError('native function ledger requires the exact reviewed XT1 exports')
    export_names = [export.get('name') for export in exports]
    if (any(not isinstance(name, str) for name in export_names) or
            set(export_names) != expected_names):
        raise stock_code.SymbolError('native function ledger requires the exact reviewed XT1 exports')
    by_name = {export['name']: export for export in exports}
    # This export deliberately has a fixed, reviewed contract. It may not
    # silently become a generic configuration reader for another target.
    export = by_name['xt1_cfgdata_read_byte_direct']
    cfgdata_fields = {'name', 'unit', 'address_fact', 'locator', 'address',
                      'ranges', 'sha256', 'semantics', 'review'}
    if set(export) != cfgdata_fields:
        raise stock_code.SymbolError('native CFGDATA export fields changed')
    name = export['name']
    try:
        address = int(export['address'], 0) if isinstance(export['address'], str) else export['address']
    except (TypeError, ValueError) as error:
        raise stock_code.SymbolError('native CFGDATA export address is invalid') from error
    if (name != 'xt1_cfgdata_read_byte_direct' or export['unit'] != 'main' or
            export['address_fact'] != 'cfgdata_reader' or
            export['locator'] != 'remote_menu.cfgdata_reader' or
            export['semantics'] != 'xt1-direct-cfgdata-byte-read' or
            not isinstance(export['review'], str) or not export['review'].strip()):
        raise stock_code.SymbolError('native CFGDATA export declaration changed')
    if type(address) is not int or address != 0x00875310:
        raise stock_code.SymbolError('native CFGDATA export address changed')

    target_facts = facts.get('facts', {})
    reader_fact = target_facts.get('cfgdata_reader', {})
    location_fact = target_facts.get('cfgdata_location', {})
    if (reader_fact.get('locator') != export['locator'] or
            reader_fact.get('emulator_confirmed') != 'strict' or
            reader_fact.get('value') != address or
            location_fact.get('locator') != 'remote_menu.cfgdata_location' or
            location_fact.get('emulator_confirmed') != 'strict' or
            location_fact.get('value') != {'kind': 'pointer', 'address': 0x00c285bc}):
        raise stock_code.SymbolError('native CFGDATA export differs from strict target facts')

    functions = corpus_functions(firmware, export['unit'])
    ranges = functions.get(address)
    expected_ranges = [[address, address + 36]]
    try:
        declared_ranges = [[int(start, 0), int(stop, 0)] for start, stop in export['ranges']]
    except (TypeError, ValueError) as error:
        raise stock_code.SymbolError('native CFGDATA function ranges are invalid') from error
    if ranges != expected_ranges or declared_ranges != expected_ranges:
        raise stock_code.SymbolError('native CFGDATA function range differs from the complete corpus body')
    read = stock_code.reader(unit_images(firmware, export['unit']))
    if stock_code.range_hash(read, ranges) != export['sha256']:
        raise stock_code.SymbolError('native CFGDATA function bytes/hash mismatch')

    # Exact checked A32 words establish the target-specific direct semantics:
    # construct 0xc285bc, load the pointer, then ldrb [base, offset] into r0.
    words = struct.unpack('<9I', read(address, 36))
    if not Shape(9, (), 'd310ef8dc4d97d9bd668a3c22a544de5c671ebf9fbcd5cdd84c4337b17ee1a4c').matches(words):
        raise stock_code.SymbolError('native CFGDATA function no longer has direct indexed-read semantics')

    rows = {name: dict(name=name, x70_address='', other_address=hex(address),
                       kind='function', tier=NATIVE_FUNCTION_GRADE,
                       review=export['review'], x70_unit='', other_unit=export['unit'],
                       x70_ranges='[]', other_ranges=json.dumps(ranges, separators=(',', ':')),
                       x70_sha256='', other_sha256=export['sha256'],
                       evidence=json.dumps(dict(locator=export['locator'], address_fact=export['address_fact'],
                                                firmware=firmware['id'],
                                                pointer_fact='cfgdata_location',
                                                semantics=export['semantics']), separators=(',', ':')))}
    if name in build.read_symbols('app'):
        raise stock_code.SymbolError('native CFGDATA export collides with an X70 stock symbol')

    # The renderer is an overlay46-only native import. Pin both the overlay
    # unit identity and the complete corpus body so a same-address main-unit
    # function or a changed overlay cannot satisfy this declaration.
    text = by_name['xt1_stock_text_draw_bytes']
    text_fields = {'name', 'proof', 'semantics', 'review'}
    proof_fields = {'type', 'unit', 'entry', 'ranges', 'sha256'}
    if (set(text) != text_fields or not isinstance(text.get('proof'), dict) or
            set(text['proof']) != proof_fields):
        raise stock_code.SymbolError('native XT1 text wrapper corpus-body proof fields changed')
    proof = text['proof']
    try:
        text_address = int(proof['entry'], 0) if isinstance(proof['entry'], str) else proof['entry']
        text_ranges = [[int(start, 0), int(stop, 0)] for start, stop in proof['ranges']]
    except (TypeError, ValueError) as error:
        raise stock_code.SymbolError('native XT1 text wrapper corpus-body entry or ranges are invalid') from error
    if (proof['type'] != 'corpus-function-body-v1' or proof['unit'] != 'overlay46' or
            text['semantics'] != 'xt1-overlay46-byte-text-draw' or
            not isinstance(text['review'], str) or not text['review'].strip()):
        raise stock_code.SymbolError('native XT1 text wrapper corpus-body proof declaration changed')
    if type(text_address) is not int or text_address != 0x01976180:
        raise stock_code.SymbolError('native XT1 text wrapper address changed')

    expected_text_ranges = [[0x01976180, 0x019761dc]]
    expected_text_sha256 = '22a4d0fd18a63b1eb0f3fea9e1a9038882d2cea839c28fa3978a983c57f21f8b'
    expected_overlay = (0x01940000, 0x149f20,
                        'ece9179ea64a8350d2ee587b490b9a618246badb2150a599bd26b313c8d6ffb0')
    if expected_text_ranges != text_ranges:
        raise stock_code.SymbolError('native XT1 text wrapper range differs from the complete overlay46 corpus body')
    try:
        manifest = registry.mapped_manifest(firmware, unit='overlay46')
        overlay_sections = [section for section in manifest['sections']
                            if section.get('name') == 'overlay46' and section.get('executable', True)]
        if (manifest.get('unit') != 'overlay46' or len(overlay_sections) != 1 or
                (overlay_sections[0].get('address'), overlay_sections[0].get('size'),
                 overlay_sections[0].get('sha256')) != expected_overlay):
            raise stock_code.SymbolError('native XT1 text wrapper overlay46 unit identity changed')
        overlay_regions = registry.regions(firmware, 'overlay46')
    except (OSError, KeyError, TypeError, registry.RegistryError) as error:
        raise stock_code.SymbolError(f'native XT1 text wrapper overlay46 unit could not be verified: {error}') from error
    if (len(overlay_regions) != 1 or overlay_regions[0][0] != expected_overlay[0] or
            len(overlay_regions[0][1]) != expected_overlay[1] or
            stock_code.digest(overlay_regions[0][1]) != expected_overlay[2]):
        raise stock_code.SymbolError('native XT1 text wrapper overlay46 unit bytes/hash mismatch')

    text_functions = corpus_functions(firmware, 'overlay46')
    if text_functions.get(text_address) != expected_text_ranges or text_ranges != expected_text_ranges:
        raise stock_code.SymbolError('native XT1 text wrapper range differs from the complete overlay46 corpus body')
    text_read = stock_code.reader(unit_images(firmware, 'overlay46'))
    if stock_code.range_hash(text_read, expected_text_ranges) != expected_text_sha256 or proof['sha256'] != expected_text_sha256:
        raise stock_code.SymbolError('native XT1 text wrapper bytes/hash mismatch')
    if text['name'] in build.read_symbols('app'):
        raise stock_code.SymbolError('native XT1 text wrapper collides with an X70 stock symbol')

    rows[text['name']] = dict(name=text['name'], x70_address='',
                              other_address=hex(text_address), kind='function',
                              tier=NATIVE_FUNCTION_GRADE, review=text['review'],
                              x70_unit='', other_unit='overlay46', x70_ranges='[]',
                              other_ranges=json.dumps(expected_text_ranges, separators=(',', ':')),
                              x70_sha256='', other_sha256=expected_text_sha256,
                              evidence=json.dumps(dict(proof_type=proof['type'],
                                                       corpus_unit=proof['unit'],
                                                       corpus_entry=hex(text_address),
                                                       corpus_ranges=expected_text_ranges,
                                                       body_sha256=expected_text_sha256,
                                                       firmware=firmware['id'],
                                                       overlay_sha256=expected_overlay[2],
                                                       semantics=text['semantics']), separators=(',', ':')))
    return rows


def generate(firmware_id, reviews_path=None, out=None, manual_pairs_path=None):
    left, right = registry.load('x70-110'), registry.load(firmware_id)
    if right['cpu']['arch'] != 'arm32':
        raise stock_code.SymbolError('mod symbol maps support A32 only')
    pairs = family_corpus.pair_rows(firmware_id)
    pair_payload = json.dumps(pairs, sort_keys=True, separators=(',', ':')).encode()
    lf = corpus_functions(left)
    lr = stock_code.reader(registry.regions(left))
    units = sorted({p.get('other_unit', 'main') for p in pairs} | {'main'})
    mapped_units = registry.unit_names(right)
    images = {u: registry.regions(right, u) for u in mapped_units}
    contexts = {u: (corpus_functions(right, u), stock_code.reader(unit_images(right, u))) for u in units}
    rf, rr = contexts['main']
    symbols = build.read_symbols('app')
    if reviews_path is None:
        candidate = registry.path(right, 'ledger') / 'mod-symbol-reviews.tsv'
        reviews_path = candidate if candidate.is_file() else None
    if manual_pairs_path is None:
        candidate = registry.path(right, 'ledger') / 'mod-pairs-reviewed.tsv'
        manual_pairs_path = candidate if candidate.is_file() else None
    out = out or registry.path(right, 'ledger') / 'mod-symbols.tsv'
    layout_path = registry.path(right, 'ledger') / 'mod-layout.json'
    inputs = dict(layout_map_sha256=stock_code.digest(layout_path.read_bytes()) if layout_path.exists() else None,
                  generator_sha256=stock_code.digest(Path(__file__).read_bytes()),
                  normalizer_sha256=stock_code.digest((ROOT/'fujimod/crates/corpus/src/decode.rs').read_bytes()),
                  data_normalizer_sha256=stock_code.digest((Path(__file__).parent/'clones.py').read_bytes()),
                  family_projection_sha256=stock_code.digest(pair_payload),
                  symbols_sha256=stock_code.digest(json.dumps(symbols, sort_keys=True).encode()),
                  reference_corpus_sha256=stock_code.digest((registry.path(left, 'corpus')/'functions.tsv').read_bytes()),
                  corpus_sha256=stock_code.digest((registry.path(right, 'corpus')/'functions.tsv').read_bytes()),
                  unit_corpora_sha256={u: stock_code.digest((registry.unit_path(right, 'corpus', u)/'functions.tsv').read_bytes()) for u in units},
                  unit_manifests_sha256={u: stock_code.digest((registry.unit_path(right, 'mapped', u)/'manifest.json').read_bytes()) for u in mapped_units},
                  reviews_sha256=stock_code.digest(reviews_path.read_bytes()) if reviews_path else None,
                  manual_pairs_sha256=stock_code.digest(manual_pairs_path.read_bytes()) if manual_pairs_path else None,
                  firmware_sha256=right['source']['sha256'])
    native_path = registry.path(right, 'ledger') / 'mod-native-reviewed.json'
    if native_path.exists():
        inputs['native_reviews_sha256'] = stock_code.digest(native_path.read_bytes())
    if out.is_file() and out.with_suffix('.json').is_file():
        saved = json.loads(out.with_suffix('.json').read_text())
        if saved.get('inputs') == inputs and saved['map_sha256'] == stock_code.digest(out.read_bytes()):
            print(f'{out}: unchanged (content-hash cache)')
            return list(csv.DictReader(io.StringIO(out.read_text()), delimiter='\t'))
    reviews = {}
    if reviews_path:
        for row in csv.DictReader(io.StringIO(reviews_path.read_text()), delimiter='\t'):
            if row['name'] in reviews or not row['review'].strip():
                raise stock_code.SymbolError('reviews require unique names and nonempty rationale')
            reviews[row['name']] = row
    by_address = {int(p['x70_entry'], 16): p for p in pairs}
    rows = []
    for name, address in sorted(symbols.items()):
        if not re.fullmatch(r'[A-Za-z_]\w*', name) or address not in by_address:
            continue
        p = by_address[address]
        target = int(p['other_entry'], 16)
        unit = p.get('other_unit', 'main')
        if p.get('reference_unit', 'main') != 'main':
            raise stock_code.SymbolError('X70 reference pairs must use the main mapped view')
        target_funcs, target_read = contexts[unit]
        review = reviews.pop(name, None)
        if review and (int(review['x70_address'], 0) != address or
                       int(review['other_address'], 0) != target):
            raise stock_code.SymbolError(f'{name}: review does not pin this pair')
        if review:
            if review.get('other_unit', unit) != unit:
                raise stock_code.SymbolError(f'{name}: review unit changed')
            for prefix, read, ranges in [('x70', lr, lf[address]), ('other', target_read, target_funcs[target])]:
                if review.get(prefix+'_sha256') and stock_code.range_hash(read, ranges) != review[prefix+'_sha256']:
                    raise stock_code.SymbolError(f'{name}: review {prefix} bytes/hash mismatch')
        if p['grade'] not in FUNCTION_GRADES:
            continue
        rows.append(dict(name=name, x70_address=f'{address:#010x}', other_address=f'{target:#010x}',
                         kind='function', tier=p['grade'], review=review['review'] if review else '',
                         x70_ranges=json.dumps(lf[address], separators=(',', ':')),
                         other_ranges=json.dumps(target_funcs[target], separators=(',', ':')),
                         x70_sha256=stock_code.range_hash(lr, lf[address]), other_sha256=stock_code.range_hash(target_read, target_funcs[target]),
                         evidence=review.get('evidence', 'corpus families '+firmware_id) if review else 'corpus families '+firmware_id,
                         x70_unit='main', other_unit=unit))
    if reviews:
        raise stock_code.SymbolError('reviews for absent pairs: '+', '.join(sorted(reviews)))
    if manual_pairs_path:
        manual = manual_functions(manual_pairs_path, symbols, lf, rf, lr, rr,
                                  {r['name']: r for r in rows}, contexts)
        names = {r['name'] for r in manual}
        rows = [r for r in rows if r['name'] not in names] + manual
    def data_owner(unit, address):
        owners = [u for u in mapped_units if u != 'main' and
                  any(a <= address < a+len(d) for a, d in images[u])]
        return unit if unit in owners else owners[0] if len(owners) == 1 else None if owners else 'main'
    published_pairs = {(int(row['x70_address'], 0), row['other_unit'], int(row['other_address'], 0))
                       for row in rows}
    witnesses = [pair for pair in pairs if
                 (int(pair['x70_entry'], 16), pair.get('other_unit', 'main'),
                  int(pair['other_entry'], 16)) in published_pairs]
    data = derive_data(witnesses, lf, rf, lr, rr, symbols,
                       (registry.number(left['cpu'].get('uncached_alias')),
                        registry.number(right['cpu'].get('uncached_alias'))), contexts, data_owner)
    for name, (target, evidence) in data.items():
        rows.append(dict(name=name, x70_address=f'{symbols[name]:#010x}', other_address=f'{target:#010x}',
                         kind='data', tier='literal-identical', review='', x70_ranges='[]', other_ranges='[]',
                         x70_sha256='', other_sha256='', evidence=json.dumps(evidence, separators=(',', ':')),
                         x70_unit='main', other_unit=evidence[0]['other_data_unit']))
    if layout_path.exists():
        manual_data = reviewed_layout_data(layout_path, right, symbols)
        automatic = {r['name']: r for r in rows}
        for row in manual_data:
            previous = automatic.get(row['name'])
            if previous and (previous['kind'] != 'data' or
                    int(previous['other_address'], 0) != int(row['other_address'], 0) or
                    previous['other_unit'] != row['other_unit']):
                raise stock_code.SymbolError(f"{row['name']}: reviewed base conflicts with existing derivation")
        names = {r['name'] for r in manual_data}
        rows = [r for r in rows if r['name'] not in names] + manual_data
    if native_path.exists():
        native_data = reviewed_native_data(native_path, right)
        if {r['name'] for r in rows} & {r['name'] for r in native_data}:
            raise stock_code.SymbolError('native data export duplicates a paired name')
        rows += native_data
    out = out or registry.path(right, 'ledger') / 'mod-symbols.tsv'
    out.parent.mkdir(parents=True, exist_ok=True)
    buf = io.StringIO()
    writer = csv.DictWriter(buf, fieldnames=FIELDS, delimiter='\t', lineterminator='\n')
    writer.writeheader()
    writer.writerows(sorted(rows, key=lambda r: (int(r['x70_address'] or '0', 0), r['name'])))
    payload = buf.getvalue().encode()
    metadata = dict(schema=2, mapped_units=mapped_units, firmware=firmware_id, firmware_sha256=right['source']['sha256'],
                    reference='x70-110', reference_sha256=left['source']['sha256'],
                    map_sha256=stock_code.digest(payload), family_projection_sha256=stock_code.digest(pair_payload), inputs=inputs,
                    limits='Static A32 pairs; inferred names/ABI. LDR-PC or adjacent MOVW/MOVT data: exact bases, >=2 distinct '
                    'identical callers, no conflicting target; no object size/layout or hardware validation.')
    out.write_bytes(payload)
    out.with_suffix('.json').write_text(json.dumps(metadata, indent=2)+'\n')
    print(f'{out}: {len(rows)} rows, {len(data)} data symbols; sha256 {stock_code.digest(payload)}')
    return rows


def fact_field(value,path):
    if not isinstance(path,str) or not path:raise stock_code.SymbolError('invalid semantic fact path')
    for key in path.split('.'):
        if not isinstance(value,dict) or key not in value:
            raise stock_code.SymbolError('semantic fact path is unresolved: '+path)
        value=value[key]
    return value


@cache
def _parse_reference_facts(data):
    return json.loads(data)


def reference_facts(path):
    """Reload changed facts and reuse the parsed document for identical bytes."""
    return _parse_reference_facts(prepared_inputs.reload_bytes(path))


def semantic_binding(document,value,name,a,b,unit,reference):
    linked=document['facts'].get(value.get('fact'),{})
    field=value.get('field');fact=value.get('fact')
    tables={
        'ov48b_supplementary_resources':('menu_supplementary_resources','table','supplementary_resources.locate'),
        'ov48b_final_bitmap_resource':('menu_resources','final_table','menu_layout.resources'),
    }
    theme={
        'ov48u_tree_primary_icons':'MENU_TREE_PRIMARY_ICONS',
        'ov48u_tree_secondary_icons':'MENU_TREE_SECONDARY_ICONS',
        'ov48u_tree_footer_icon_rows':'MENU_TREE_FOOTER_ICON_ROWS',
        'ov48u_tree_render_state':'MENU_TREE_STATE',
    }
    valid=False
    if name in tables:
        valid=((fact,field,linked.get('locator'))==tables[name] and unit=='main'
            and isinstance(linked.get('value'),dict) and linked['value'].get(field)==b)
    elif fact=='mod_layouts' and name in theme:
        data=linked.get('value')
        layout=data.get('fields',{}).get(field,{}) if isinstance(data,dict) else {}
        constants=layout.get('constants',{})
        valid=(field==theme[name] and linked.get('locator')=='mod_target.layouts'
            and layout.get('status')=='reviewed' and constants.get('BASE')==b
            and constants.get('SOURCE_BASE')==a)
    elif fact in ('menu_tree','menu_data_graph','menu_symbol_tables'):
        source=reference_facts(stock_facts.firmware_file(reference, 'facts.json'))
        original=source['facts'].get(fact,{})
        left=value.get('reference_field','');right=field or ''
        paths=[p.split('.') for p in (left,right)]
        graph_paths=(unit=='main' and all(len(p)==3 and p[0]=='nodes' and p[1].isdigit()
                and p[2] in ('address','children','records') for p in paths)
                and paths[0][2]==paths[1][2])
        table_paths=(all(len(p)==3 and p[0] in ('code','flags') and p[1]
                         and p[2] in ('address','slot') for p in paths)
                     and paths[0][0]==paths[1][0] and paths[0][-1]==paths[1][-1])
        table_paths=table_paths or (left==right and left in ('code_base','flags_base'))
        # Row keys are per-body item IDs (X70 QUICK/22 is X30 QUICK/21); the
        # menu kind and field must still agree and both facts must hold the values.
        semantic_paths=(unit=='main' and all(len(p)==3 and p[1]
            and all(part for part in p[1].split('/')) and (
                (p[0]=='nodes' and p[2] in ('address','children','records'))
                or (p[0]=='slots' and p[2]=='address')) for p in paths)
            and paths[0][0]==paths[1][0] and paths[0][2]==paths[1][2]
            and paths[0][1].split('/')[0]==paths[1][1].split('/')[0])
        locator={'menu_tree':'menu_layout.tree','menu_data_graph':'menu_data.graph',
                 'menu_symbol_tables':'menu_data.tables'}[fact]
        path_valid={'menu_tree':graph_paths,'menu_data_graph':semantic_paths,
                    'menu_symbol_tables':table_paths}[fact]
        if fact!='menu_tree':
            path_valid=(path_valid and isinstance(linked.get('value'),dict)
                and linked['value'].get('unit')==unit
                and isinstance(original.get('value'),dict) and original['value'].get('unit')=='main')
        if (path_valid
                and source.get('firmware_id')==reference['id']
                and source.get('firmware_sha256')==reference['source']['sha256']
                and original.get('locator')==linked.get('locator')==locator):
            try:
                valid=(fact_field(original.get('value'),left)==a
                       and fact_field(linked.get('value'),right)==b)
            except stock_code.SymbolError as error:
                raise stock_code.SymbolError(f'{name}: semantic data is not bound to its verified table fact: {error}') from error
    if not valid:raise stock_code.SymbolError(f'{name}: semantic data is not bound to its verified table fact')


def _containing_ranges(functions, address):
    """The ranges of the one function whose body holds an address, else []."""
    found = [ranges for ranges in functions.values() if any(lo <= address < hi for lo, hi in ranges)]
    return found[0] if len(found) == 1 else []


# Structural X-Processor 4 locators whose sibling rows may carry an X70 name. Such a name normally
# binds through its X70 reference; these locators bind names the X70 route cannot, because the X70
# code differs from the XP4 bodies' (xp4_state_names: the X70 UI mode commit copies words, the XP4
# bodies rotate bytes), and each reproduces its reviewed X-T3 5.11 oracle before it publishes.
X70_NAME_SIBLING_LOCATORS = frozenset({'xp4_state_names'})
XPP_PROCESSOR = 'X-Processor Pro'
XPP_REVIEWED_SIBLINGS = ('xt20-211', 'xt2-441')
XPP_SIBLING_LOCATORS = frozenset({'xpp_sibling_symbols', 'xpp_menu_tables'})


def explicit_target_ranges(name, value, firmware, unit, address):
    """The exact target ranges a pinned locator published for a function in a raw unit or region
    with no committed corpus slice, checked against their recorded byte hash.

    The entry must be the first exact range start and every range must live in the declared unit
    alone, so neither a shifted entry nor a body borrowed from another bank can reuse a pinned
    range proof."""
    try:
        ranges = [[int(lo, 0) if isinstance(lo, str) else int(lo),
                   int(hi, 0) if isinstance(hi, str) else int(hi)]
                  for lo, hi in value['other_ranges']]
    except (TypeError, ValueError) as error:
        raise stock_code.SymbolError(f'{name}: explicit target ranges are malformed') from error
    try:
        explicit_read = stock_code.reader(registry.regions(firmware, unit))
    except (KeyError, registry.RegistryError) as error:
        raise stock_code.SymbolError(f'{name}: explicit target unit is not mapped: {error}') from error
    if (not ranges or any(lo % 4 or hi % 4 or lo >= hi for lo, hi in ranges)
            or address != ranges[0][0]
            or stock_code.range_hash(explicit_read, ranges) != value.get('other_sha256')):
        raise stock_code.SymbolError(f'{name}: explicit target ranges differ from their recorded proof')
    return ranges


def sibling_row(name, value, firmware, contexts, source_symbols, references):
    """A row located from a reviewed X-Processor 4 or X-Processor Pro sibling.

    X-Processor Pro locators publish main-unit functions and data under their
    original reference names. The sibling units extension serves X-Processor 4.

    The sibling's hand-qualified target must still declare the row's reference
    name (`reference_name`, else the name) at the row's reference address, in
    the row's `reference_unit` (default main). A renamed row must carry the
    body-neutral name of its reference name. X70 names keep their X70
    reference, so a sibling row never carries one; it has no X70 address and
    pins the target body only. A `code` row is an instruction inside a
    function on both bodies; it binds as an address, as data does.

    `references` holds each (reference firmware, unit)'s function bounds and
    reader once per load, as `contexts` does for the target's units: checking
    them again for every row runs the reference's unpack checks each time.
    """
    from tools.bringup.locators import xp4_sibling_symbols as siblings
    from tools.bringup.locators import xp4_sibling_units as unit_siblings
    reference_id = value['reference_firmware']
    a, b, unit = value['reference_address'], value['address'], value['unit']
    grade, kind = value['grade'], value['kind']
    reference_name = value.get('reference_name', name)
    reference_unit = value.get('reference_unit', 'main')
    if not re.fullmatch(r'[A-Za-z_]\w*', name) or kind not in ('function', 'data', unit_siblings.SITE_KIND):
        raise stock_code.SymbolError(f'{name}: invalid sibling symbol kind/name')
    if name in source_symbols and value.get('locator') not in X70_NAME_SIBLING_LOCATORS:
        raise stock_code.SymbolError(f'{name}: an X70 name binds through its X70 reference, not a sibling')
    processor = (firmware.get('generation') or {}).get('processor')
    if reference_id == firmware['id'] or processor not in (siblings.PROCESSOR, XPP_PROCESSOR):
        raise stock_code.SymbolError(f'{name}: sibling rows serve another reviewed X-Processor 4 or X-Processor Pro body')
    xpp = processor == XPP_PROCESSOR
    if xpp:
        if unit != 'main' or reference_unit != 'main' or kind not in ('function', 'data'):
            raise stock_code.SymbolError(f'{name}: X-Processor Pro sibling rows are main-unit functions or data')
        if value.get('locator') not in XPP_SIBLING_LOCATORS:
            raise stock_code.SymbolError(f'{name}: unsupported X-Processor Pro sibling locator')
        if value.get('variant') is True:
            raise stock_code.SymbolError(f'{name}: X-Processor Pro sibling rows keep their reference name')
    try:
        if xpp:
            declared = siblings.read_reviewed_symbols(
                reference_id, processor=XPP_PROCESSOR, backend='xpp', reviewed_siblings=XPP_REVIEWED_SIBLINGS)
        else:
            declared = siblings.reviewed_symbols(reference_id)
    except (ValueError, OSError, registry.RegistryError) as error:
        raise stock_code.SymbolError(f'{name}: {error}') from error
    if declared.get(reference_name) != a:
        raise stock_code.SymbolError(f'{name}: {reference_id} does not declare {reference_name} at {a:#x}')
    neutral = reference_name if xpp else unit_siblings.neutral_name(reference_name, reference_id, a)
    again_of = value.get('evidence', {}).get('again_of') if kind == unit_siblings.SITE_KIND else None
    if again_of is not None:
        # A further compare of a rewritten-bound site (xp4_sibling_units.published_again_rows): it keeps its
        # site's reference and carries the site's name with an `_again` suffix.
        if again_of != neutral or not re.fullmatch(re.escape(neutral) + r'_again\d*', name):
            raise stock_code.SymbolError(f'{name}: not an `_again` site of {reference_id} {reference_name}')
    elif reference_name != name and name != neutral and value.get('variant') is not True:
        raise stock_code.SymbolError(f'{name}: not the body-neutral name of {reference_id} {reference_name}')
    evidence = dict(reference_firmware=reference_id, reference_address=hex(a), locator=value.get('locator'))
    if reference_name != name or reference_unit != 'main':
        evidence.update(reference_name=reference_name, reference_unit=reference_unit)
    if value.get('variant') is True:
        # A second entry the target body has for the reference function: it keeps the reference's shape
        # (the grade's similarity check below) and its own name.
        evidence['variant'] = True
    rf, rr = contexts[unit]
    right = []
    if kind in ('function', unit_siblings.SITE_KIND):
        grades = siblings.FUNCTION_GRADES
        if not xpp:
            grades = ((*grades, unit_siblings.VENEER_GRADE) if kind == 'function' else (unit_siblings.SITE_GRADE,))
        if grade not in grades:
            raise stock_code.SymbolError(f'{name}: unsupported sibling {kind} grade')
        key = reference_id, reference_unit
        if key not in references:
            reference = registry.load(reference_id)
            try:
                references[key] = reference, corpus_functions(reference, reference_unit), None
            except registry.RegistryError as error:
                raise stock_code.SymbolError(f'{name}: {error}') from error
        reference, functions, reference_read = references[key]
        if kind == 'function':
            left, right = functions.get(a, []), rf.get(b, [])
            if not right and value.get('other_ranges'):
                right = explicit_target_ranges(name, value, firmware, unit, b)
        else:
            left, right = _containing_ranges(functions, a), _containing_ranges(rf, b)
        if not left or not right:
            raise stock_code.SymbolError(f'{name}: located sibling {kind} is absent from corpus'
                              + stale_corpus_note(firmware if left else reference, unit if left else reference_unit))
        if reference_read is None:
            reference_read = stock_code.reader(unit_images(reference, reference_unit))
            references[key] = reference, functions, reference_read
        evidence.update(reference_ranges=left, reference_sha256=stock_code.range_hash(reference_read, left))
    elif grade != siblings.DATA_GRADE and (xpp or grade != unit_siblings.SLOT_GRADE):
        raise stock_code.SymbolError(f'{name}: unsupported sibling data grade')
    return dict(name=name, x70_address='', other_address=hex(b), kind='data' if kind == unit_siblings.SITE_KIND else kind,
                tier=grade, review=f'Located from {reference_id} by {value.get("locator")}', x70_unit='', other_unit=unit,
                x70_ranges='[]', other_ranges=json.dumps(right),
                x70_sha256='', other_sha256=stock_code.range_hash(rr, right) if right else '',
                evidence=json.dumps(evidence, separators=(',', ':')))


def load_facts(path, firmware, units=None):
    """Materialize mod-port rows from located values, never a transcript table."""
    document = json.loads(path.read_text())
    if (document.get('format_version') != 2 or document.get('firmware_id') != firmware['id']
            or document.get('firmware_sha256') != firmware['source']['sha256']):
        raise stock_code.SymbolError('mod symbol facts identity mismatch')
    located = document['facts']['mod_symbols']['value']['symbols']
    reference = registry.load('x70-110')
    source_symbols = build.read_symbols('app')
    lf, lr = corpus_functions(reference), stock_code.reader(registry.regions(reference))
    contexts = {u: (corpus_functions(firmware,u), stock_code.reader(unit_images(firmware,u)))
                for u in {v['unit'] for v in located.values()}}
    # Committed function peers name target functions the generated facts may
    # omit. They are the same evidence the static locators read.
    from tools import function_peers
    names_at_reference = {}
    for name, address in sorted(source_symbols.items()):
        names_at_reference.setdefault(address, []).append(name)
    try:
        peers = function_peers.read(firmware)
    except (KeyError, FileNotFoundError, OSError):
        peers = ()
    generated = dict(located)
    for peer in peers:
        for name in names_at_reference.get(peer.reference_entry, ()):
            if name in located or not re.fullmatch(r'[A-Za-z_]\w*', name):
                continue
            located[name] = dict(reference_address=peer.reference_entry, address=peer.other_entry,
                                 unit=peer.other_unit, grade='call-site', kind='function')
    # Facts located before a function was named know it by its address.
    for placeholder in [name for name, value in located.items()
                        if value['kind'] == 'function' and value.get('reference_address') is not None
                        and name == f"FUN_{value['reference_address']:08x}"]:
        for name in names_at_reference.get(located[placeholder]['reference_address'], ()):
            if re.fullmatch(r'[A-Za-z_]\w*', name):
                located.setdefault(name, located[placeholder])
    contexts = {u: (corpus_functions(firmware,u), stock_code.reader(unit_images(firmware,u)))
                for u in {v['unit'] for v in located.values()}}
    # A profile-copy routine has no frozen family pair on every body. Its two
    # checked setting helpers identify the unique caller directly.
    name = 'ui_backup_copy_profile_settings'
    if name not in located and name in source_symbols:
        helpers = (located.get('ui_profile_setting_read'), located.get('ui_profile_setting_write'))
        if all(helper is not None for helper in helpers):
            entry = _unique_caller_of(contexts['main'], [helper['address'] for helper in helpers])
            if entry is not None:
                located[name] = dict(reference_address=source_symbols[name], address=entry,
                                     unit='main', grade='call-site', kind='function')
    rows, references = {}, {}
    for name, value in located.items():
        if value.get('reference_firmware') is not None:
            rows[name] = sibling_row(name, value, firmware, contexts, source_symbols, references)
            continue
        a, b, unit = value['reference_address'], value['address'], value['unit']
        grade, kind = value['grade'], value['kind']
        pattern = r'[A-Za-z_]\w*(?::[A-Za-z_]\w*)?'
        if kind == 'function' and ':' in name and not value.get('other_ranges'):
            # A file-qualified static is not a cross-body export unless the
            # locator pins its target body with explicit ranges.
            pattern = r'[A-Za-z_]\w*'
        if kind not in ('function','data') or not re.fullmatch(pattern,name):
            raise stock_code.SymbolError('invalid located symbol kind/name')
        if source_symbols.get(name) != a:
            raise stock_code.SymbolError(f'{name}: reference symbol differs from located facts')
        if kind=='function' and grade not in FUNCTION_GRADES:
            raise stock_code.SymbolError(f'{name}: unsupported function grade')
        if kind == 'data' and grade == 'semantic-data':
            semantic_binding(document,value,name,a,b,unit,reference)
        elif kind == 'data' and grade == 'checked-table-base':
            # A located table base carries its own rows and extent proofs; the
            # mapping is accepted when they name this symbol's two addresses.
            table = value.get('table_rows')
            proof, reference_proof = value.get('table_proof') or {}, value.get('reference_table_proof') or {}
            if (not isinstance(table,list) or not table
                    or not all(isinstance(row,dict) and {'mode','group','count'} <= set(row) for row in table)
                    or proof.get('address') != b or reference_proof.get('address') != a):
                raise stock_code.SymbolError(f'{name}: checked table base lacks its row and extent proofs')
        elif kind == 'data' and grade == 'identical-table':
            # A table one body only materializes binds through that body's
            # pairing; the bound object is the identical bytes up to the next
            # named range in the reference map.
            proof = value.get('paired_table') or {}
            size = proof.get('size')
            if (not isinstance(size,int) or not 0 < size <= IDENTICAL_TABLE_LIMIT
                    or proof.get('source_address') != a or proof.get('target_address') != b):
                raise stock_code.SymbolError(f'{name}: identical table proof does not name its bounded range')
            _, rr = contexts[unit]
            try:
                left, right = lr(a, size), rr(b, size)
            except stock_code.SymbolError as error:
                raise stock_code.SymbolError(f'{name}: identical table range is unmapped: {error}') from error
            if (left != right or proof.get('source_sha256') != hashlib.sha256(left).hexdigest()
                    or proof.get('target_sha256') != hashlib.sha256(right).hexdigest()):
                raise stock_code.SymbolError(f'{name}: identical table bytes differ from their recorded proof')
        elif kind == 'data' and grade not in ('literal-identical','reference-verified'):
            raise stock_code.SymbolError(f'{name}: data needs identical-code literal derivation or a semantic table fact')
        rf, rr = contexts[unit]
        left, right = lf.get(a, []), rf.get(b, [])
        if kind == 'function' and not right and value.get('other_ranges'):
            right = explicit_target_ranges(name, value, firmware, unit, b)
        if kind == 'function' and (not left or not right):
            raise stock_code.SymbolError(f'{name}: located function is absent from corpus'
                              + stale_corpus_note(firmware if left else reference, unit if left else 'main'))
        rows[name] = dict(name=name,x70_address=hex(a),other_address=hex(b),kind=kind,tier=grade,
            review='Located by mod_target.symbols',x70_unit='main',other_unit=unit,
            x70_ranges=json.dumps(left if kind=='function' else []),
            other_ranges=json.dumps(right if kind=='function' else []),
            x70_sha256=stock_code.range_hash(lr,left) if kind=='function' else '',
            other_sha256=stock_code.range_hash(rr,right) if kind=='function' else '',evidence='mod_target.symbols')
    # An automatic call-site match never outranks a reviewed body pair.
    rows.update(reviewed_pair_rows(firmware, source_symbols, lf, lr, generated))
    native = reviewed_native_functions(document, firmware)
    ledger = native_function_ledger(firmware)
    if set(native) & set(ledger):
        raise stock_code.SymbolError('native function exports are declared twice: '
                          + ', '.join(sorted(set(native) & set(ledger))))
    native.update(ledger)
    collisions = set(native) & set(rows)
    if collisions:
        raise stock_code.SymbolError('native function exports collide with paired symbols: ' + ', '.join(sorted(collisions)))
    rows.update(native)
    all_rows = dict(rows)
    return ({n:r for n,r in rows.items() if units is None or r['other_unit'] in units},all_rows)


def reviewed_pair_rows(firmware, symbols, lf, lr, generated):
    """Reviewed pairs that add to or correct the located facts of a target.

    Regenerating facts consumes the same ledger. Reading it here lets a pair
    take effect with its review, checked against both complete bodies. A name
    the facts already locate keeps that row unless it is an automatic
    call-site match at another address. A row whose X70 name has since changed
    cannot be imported by any mod.
    """
    def needed(row):
        value = generated.get(row['name'])
        return row['name'] in symbols and (value is None or (
            value['grade'] == 'call-site' and value['kind'] == 'function' and
            value.get('reference_firmware') is None and
            (value['unit'], value['address']) != (row.get('other_unit') or 'main', int(row['other_address'], 0))))
    if not (firmware.get('paths') or {}).get('ledger'):
        return {}
    path = registry.path(firmware, 'ledger') / 'mod-pairs-reviewed.tsv'
    if not path.is_file():
        return {}
    reviews = [row for row in csv.DictReader(io.StringIO(path.read_text()), delimiter='\t')
               if needed(row)]
    if not reviews:
        return {}
    units = {'main'} | {row.get('other_unit') or 'main' for row in reviews}
    contexts = {unit: (corpus_functions(firmware, unit), stock_code.reader(unit_images(firmware, unit)))
                for unit in units}
    pairs = manual_functions(path, symbols, lf, contexts['main'][0], lr, contexts['main'][1],
                             {}, contexts, reviews=reviews)
    return {row['name']: row for row in pairs}


def _unique_caller_of(context, callees):
    """The one function whose body branches to every listed address."""
    ranges, read = context
    targets = set(callees)
    found = []
    for entry, spans in ranges.items():
        calls = set()
        for start, end in spans:
            try:
                data = read(start, end - start)
            except stock_code.SymbolError:
                continue
            for offset in range(0, len(data) & ~3, 4):
                word = int.from_bytes(data[offset:offset + 4], 'little')
                if word & 0x0f000000 != 0x0b000000:
                    continue
                immediate = word & 0xffffff
                if immediate & 0x800000:
                    immediate -= 1 << 24
                target = start + offset + 8 + immediate * 4
                if target in targets:
                    calls.add(target)
        if calls == targets:
            found.append(entry)
    return found[0] if len(found) == 1 else None


def native_insn_sites(name, declared, address, ranges, read):
    """Reviewed instruction hook sites of one native body: {offset: stock word}.

    The complete body is pinned already; each site is one aligned word of it.
    A native function without a declared site authorizes no hook at all.
    """
    if not isinstance(declared, dict):
        raise stock_code.SymbolError(f'{name}: native instruction sites must map an offset to its stock word')
    sites = {}
    for offset, word in declared.items():
        try:
            at, expected = int(offset, 0), int(word, 0)
        except (TypeError, ValueError) as error:
            raise stock_code.SymbolError(f'{name}: invalid native instruction site') from error
        site = address + at
        if at % 4 or not any(low <= site and site + 4 <= high for low, high in ranges):
            raise stock_code.SymbolError(f'{name}+{at:#x}: native instruction site is outside the reviewed body')
        if int.from_bytes(read(site, 4), 'little') != expected:
            raise stock_code.SymbolError(f'{name}+{at:#x}: native instruction site stock word differs')
        sites[hex(at)] = hex(expected)
    return sites


def load_native_function_map(path, firmware, units=None):
    """Load firmware-native imports pinned to complete corpus function bodies."""
    document = json.loads(path.read_text())
    if (document.get('format') != 'native-mod-symbols-v1' or
            document.get('firmware') != firmware['id'] or
            document.get('firmware_sha256') != firmware['source']['sha256']):
        raise stock_code.SymbolError('native mod symbol map firmware identity mismatch')
    exports = document.get('exports')
    if not isinstance(exports, list) or not exports:
        raise stock_code.SymbolError('native mod symbol map requires exports')
    rows = {}
    for export in exports:
        fields = {'name', 'unit', 'address', 'ranges', 'sha256', 'semantics', 'review'}
        if not isinstance(export, dict) or set(export) - {'insn_hooks'} != fields:
            raise stock_code.SymbolError('native mod function export fields changed')
        name, unit = export['name'], export['unit']
        if (not isinstance(name, str) or not re.fullmatch(r'[A-Za-z_]\w*', name) or
                unit not in registry.unit_names(firmware) or
                not isinstance(export['semantics'], str) or not export['semantics'].strip() or
                not isinstance(export['review'], str) or not export['review'].strip()):
            raise stock_code.SymbolError('native mod function export needs a name, unit, semantics, and review')
        if name in rows or name in build.read_symbols('app'):
            raise stock_code.SymbolError(f'{name}: native mod import duplicates an existing symbol')
        try:
            address = int(export['address'], 0) if isinstance(export['address'], str) else export['address']
            ranges = [[int(start, 0), int(end, 0)] for start, end in export['ranges']]
        except (TypeError, ValueError) as error:
            raise stock_code.SymbolError(f'{name}: invalid native mod function address or ranges') from error
        if type(address) is not int or not isinstance(export['sha256'], str):
            raise stock_code.SymbolError(f'{name}: invalid native mod function identity')
        corpus = corpus_functions(firmware, unit)
        if not ranges or corpus.get(address) != ranges:
            raise stock_code.SymbolError(f'{name}: native mod ranges differ from the complete corpus body')
        if stock_code.range_hash(stock_code.reader(unit_images(firmware, unit)), ranges) != export['sha256']:
            raise stock_code.SymbolError(f'{name}: native mod function bytes/hash mismatch')
        sites = native_insn_sites(name, export.get('insn_hooks', {}), address, ranges,
                                  stock_code.reader(unit_images(firmware, unit)))
        rows[name] = dict(
            name=name, x70_address='', other_address=hex(address), kind='function',
            tier=NATIVE_FUNCTION_GRADE, review=export['review'], x70_unit='',
            other_unit=unit, x70_ranges='[]',
            other_ranges=json.dumps(ranges, separators=(',', ':')),
            x70_sha256='', other_sha256=export['sha256'],
            evidence=json.dumps(dict(format=document['format'], firmware=firmware['id'],
                                     semantics=export['semantics'],
                                     **(dict(insn_hooks=sites) if sites else {})), separators=(',', ':')))
    selected = {name: row for name, row in rows.items()
                if units is None or row['other_unit'] in units}
    return selected, rows


def native_function_ledger(firmware):
    """Firmware-native imports from the body's native-mod-symbols-v1 ledger, if it has one.

    A target whose symbol map is its located facts keeps the native exports it would
    have loaded from the ledger directly. XT1's reviewed schema-1 ledger is not this
    format; its fixed contracts stay in `reviewed_native_functions`.
    """
    if not (firmware.get('paths') or {}).get('ledger'):
        return {}
    rows = {}
    for filename in NATIVE_FUNCTION_LEDGERS:
        path = stock_facts.registered_ledger_file(firmware, filename)
        if not path.is_file():
            continue
        try:
            document = json.loads(path.read_text())
        except (OSError, json.JSONDecodeError) as error:
            raise stock_code.SymbolError(f'{path}: invalid native function ledger: {error}') from error
        if document.get('format') != 'native-mod-symbols-v1':
            continue
        added = load_native_function_map(path, firmware)[1]
        if set(rows) & set(added):
            raise stock_code.SymbolError(f'{path}: native function exports are declared twice')
        rows.update(added)
    return rows


def _published_rows(firmware, units):
    """The selected lists' rows, with body hashes taken from the supplied firmware."""
    reference = registry.load(stock_symbols.REFERENCE)
    rows, all_rows = stock_symbols.rows(firmware, reference, units)
    source = stock_code.reader(registry.regions(reference))
    readers = {unit: stock_code.reader(unit_images(firmware, unit))
               for unit in {row['other_unit'] for row in rows.values()}}
    for row in rows.values():
        for prefix, read in (('x70', source), ('other', readers[row['other_unit']])):
            ranges = json.loads(row[prefix + '_ranges'])
            row[prefix + '_sha256'] = stock_code.range_hash(read, ranges) if ranges else ''
    return rows, all_rows


def ledger_map(firmware):
    """The map `mod_symbols` writes for a firmware, or the published list that replaces it."""
    if stock_symbols.facts() is not None:
        return stock_symbols.path(firmware['id'])
    return registry.path(firmware, 'ledger') / 'mod-symbols.tsv'


def load_map(path, firmware, verify=True, units=None):
    """Verify target inputs, then return eligible rows by name. The selected
    published lists (stock_facts.ENV) replace the map at `path`."""
    if stock_symbols.facts() is not None:
        return _published_rows(firmware, units)
    if path.suffix == '.json':
        document = json.loads(path.read_text())
        if document.get('format') == 'native-mod-symbols-v1':
            return load_native_function_map(path, firmware, units)
        return load_facts(path, firmware, units)
    if not path.is_file() or not path.with_suffix('.json').is_file():
        raise stock_code.SymbolError(f'{path}: missing symbol map or hash sidecar; generate it after pairing')
    metadata = json.loads(path.with_suffix('.json').read_text())
    payload = path.read_bytes()
    left = registry.load('x70-110')
    if (metadata['schema'] not in (1, 2) or metadata['firmware'] != firmware['id'] or
            metadata['firmware_sha256'] != firmware['source']['sha256'] or
            metadata['reference'] != 'x70-110' or metadata['reference_sha256'] != left['source']['sha256'] or
            metadata['map_sha256'] != stock_code.digest(payload)):
        raise stock_code.SymbolError('symbol map identity/hash mismatch')
    all_rows = {}
    table = csv.DictReader(io.StringIO(payload.decode()), delimiter='\t')
    expected_fields = FIELDS if metadata['schema'] == 2 else FIELDS_V1
    if table.fieldnames != list(expected_fields):
        raise stock_code.SymbolError('symbol map columns do not match schema')
    for row in table:
        if metadata['schema'] == 1:
            row.update(x70_unit='main', other_unit='main')
        name = row['name']
        if not re.fullmatch(r'[A-Za-z_]\w*(?::[A-Za-z_]\w*)?' if row['kind'] == 'data' else r'[A-Za-z_]\w*', name):
            raise stock_code.SymbolError(f'invalid symbol name {name!r}')
        if name in all_rows:
            raise stock_code.SymbolError(f'duplicate symbol {name}')
        if (row['kind'] == 'function' and row['tier'] not in FUNCTION_GRADES) or (row['kind'] == 'data' and row['tier'] not in ('literal-identical', 'reviewed-data', 'reviewed-native-data')) or row['kind'] not in ('function', 'data'):
            raise stock_code.SymbolError(f'{name}: unknown kind/tier')
        all_rows[name] = row
    if metadata['schema'] == 2:
        declared = set(metadata['mapped_units'])
        if not declared <= set(registry.unit_names(firmware)) or not {r['other_unit'] for r in all_rows.values()} <= declared:
            raise stock_code.SymbolError('symbol map unit identities mismatch')
    rows = {n: r for n, r in all_rows.items() if
            (r['kind'] == 'function' and r['tier'] in FUNCTION_GRADES and
             (r['tier'] != 'weak' or r['review'].strip())) or
            (r['kind'] == 'data' and (r['tier'] == 'literal-identical' or r['tier'] in ('reviewed-data', 'reviewed-native-data') and r['review'].strip()))}
    if verify:
        lr = stock_code.reader(registry.regions(left))
        readers = {u: stock_code.reader(unit_images(firmware, u)) for u in {r['other_unit'] for r in all_rows.values()}}
        symbols = build.read_symbols('app')
        by_function = {}
        for r in rows.values():
            if r['kind'] != 'function':
                continue
            address = int(r['x70_address'], 0)
            previous = by_function.get(address)
            # A reviewed manual pair (call-site) may share an x70_address with a
            # whole-corpus `identical` pairing under a different name; data-row
            # witnesses must resolve to the identical body, so an identical tier
            # always wins, while lower tiers keep last-wins among themselves.
            if previous is None or r['tier'] == 'identical' or previous['tier'] != 'identical':
                by_function[address] = r
        reviewed_data = {}
        native_data = {}
        for row in rows.values():
            if row['tier'] == 'reviewed-data':
                evidence = json.loads(row['evidence'])
                path = ROOT / evidence['layout_map']
                if stock_code.digest(path.read_bytes()) != evidence['map_sha256']:
                    raise stock_code.SymbolError('reviewed data layout digest mismatch')
                if str(path) not in reviewed_data:
                    reviewed_data[str(path)] = {r['name']: r for r in reviewed_layout_data(path, firmware, symbols)}
                if reviewed_data[str(path)].get(row['name']) != row:
                    raise stock_code.SymbolError('reviewed data row differs from its layout evidence')
        for n, row in rows.items():
            if row['tier'] == 'reviewed-native-data':
                path = stock_facts.registered_ledger_file(firmware, 'mod-native-reviewed.json')
                if metadata['inputs'].get('native_reviews_sha256') != stock_code.digest(path.read_bytes()):
                    raise stock_code.SymbolError('native data review digest mismatch')
                if not native_data:
                    native_data = {r['name']: r for r in reviewed_native_data(path, firmware)}
                if native_data.get(n) != row:
                    raise stock_code.SymbolError('native data row differs from reviewed derivation')
                continue
            if row['x70_unit'] != 'main':
                raise stock_code.SymbolError(f'{n}: unknown X70 reference unit')
            rr = readers[row['other_unit']]
            if symbols.get(n) != int(row['x70_address'], 0):
                raise stock_code.SymbolError(f'{n}: X70 symbol moved/renamed')
            if row['kind'] == 'function':
                for prefix, read in (('x70', lr), ('other', rr)):
                    ranges = json.loads(row[prefix+'_ranges'])
                    address = int(row[prefix+'_address'], 0)
                    if not ranges or not any(a <= address < b for a, b in ranges) or stock_code.range_hash(read, ranges) != row[prefix+'_sha256']:
                        raise stock_code.SymbolError(f'{n}: {prefix} function bytes/hash mismatch')
            elif row['tier'] != 'reviewed-data':
                evidence = json.loads(row['evidence'])
                witnesses = set()
                for e in evidence:
                    f = by_function.get(int(e['x70_function'], 0))
                    unit = e.get('other_unit', 'main')
                    if not f or f['tier'] != 'identical' or f['other_unit'] != unit or int(f['other_address'], 0) != int(e['other_function'], 0):
                        raise stock_code.SymbolError(f'{n}: literal witness is not an identical pair')
                    la, ra = int(e['x70_load'], 0), int(e['other_load'], 0)
                    form = e.get('form', 'ldr-pc')
                    if form not in ('ldr-pc', 'movw-movt'):
                        raise stock_code.SymbolError(f'{n}: unknown pointer witness form')
                    size = 8 if form == 'movw-movt' else 4
                    if not any(a <= la and la+size <= b for a, b in json.loads(f['x70_ranges'])) or not any(a <= ra and ra+size <= b for a, b in json.loads(f['other_ranges'])):
                        raise stock_code.SymbolError(f'{n}: literal load outside paired body')
                    witness_read = readers[unit]
                    decode = stock_code.mov_pointer if form == 'movw-movt' else stock_code.literal
                    x, y = decode(lr, la), decode(witness_read, ra)
                    if not x or not y or x[:2] != y[:2] or normalized(lr, la) != normalized(witness_read, ra):
                        raise stock_code.SymbolError(f'{n}: literal instruction mismatch')
                    for prefix, val in (('x70', x), ('other', y)):
                        if val[2] != int(e[prefix+'_pool'], 0) or val[3] != int(e[prefix+'_value'], 0):
                            raise stock_code.SymbolError(f'{n}: literal value changed')
                        alias = registry.number((left if prefix == 'x70' else firmware)['cpu'].get('uncached_alias')) or 0
                        canonical = val[3]-alias if alias and val[3] >= alias else val[3]
                        if canonical != int(row[prefix+'_address'], 0):
                            raise stock_code.SymbolError(f'{n}: literal is not the exact symbol base')
                    witnesses.add(e['x70_function'])
                if len(witnesses) < 2:
                    raise stock_code.SymbolError(f'{n}: fewer than two literal witnesses')
    if units is not None:
        rows = {n: r for n, r in rows.items() if r['other_unit'] in units}
    return rows, all_rows


def rename_exports(firmware_id, renames, out=None):
    """Rename pinned exports without regenerating unrelated pairing evidence.

    Each replacement must resolve to the same X70 address in today's source
    symbol table. All pair addresses, hashes, review evidence and row order
    remain unchanged; this is not a new cross-firmware pairing run.
    """
    entry = registry.load(firmware_id)
    path = out or registry.path(entry, 'ledger') / 'mod-symbols.tsv'
    before = path.read_bytes()
    metadata_path = path.with_suffix('.json')
    metadata = json.loads(metadata_path.read_bytes())
    if (metadata['firmware'] != firmware_id or metadata['firmware_sha256'] != entry['source']['sha256']
            or metadata['reference'] != 'x70-110'):
        raise stock_code.SymbolError('export map firmware identity differs')
    if metadata['map_sha256'] != stock_code.digest(before):
        raise stock_code.SymbolError('export map hash changed before rename')
    table = csv.DictReader(io.StringIO(before.decode()), delimiter='\t')
    columns, rows = table.fieldnames, list(table)
    symbols = build.read_symbols('app')
    names, changed = set(), 0
    for row in rows:
        old = row['name']
        new = renames.get(old, old)
        if new != old:
            if not re.fullmatch(r'[A-Za-z_]\w*', new) or symbols.get(new) != int(row['x70_address'], 0):
                raise stock_code.SymbolError(f'{old}: renamed symbol must keep its X70 address')
            row['name'] = new
            changed += 1
        if new in names:
            raise stock_code.SymbolError(f'{new}: duplicate renamed export')
        names.add(new)
    if not changed:
        return 0
    stream = io.StringIO()
    writer = csv.DictWriter(stream, fieldnames=columns, delimiter='\t', lineterminator='\n')
    writer.writeheader()
    writer.writerows(rows)
    payload = stream.getvalue().encode()
    metadata['map_sha256'] = stock_code.digest(payload)
    metadata['name_revision'] = dict(previous_map_sha256=stock_code.digest(before), count=changed,
                                   renames_sha256=stock_code.digest(json.dumps(renames, sort_keys=True).encode()))
    path.write_bytes(payload)
    metadata_path.write_text(json.dumps(metadata, indent=2) + '\n')
    return changed


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest='cmd', required=True)
    gen = sub.add_parser('generate')
    gen.add_argument('firmware')
    gen.add_argument('--reviews', type=Path)
    gen.add_argument('--manual-pairs', type=Path)
    gen.add_argument('--out', type=Path)
    names = sub.add_parser('rename', help='Rename existing exports, preserving pinned pairing evidence')
    names.add_argument('firmware')
    names.add_argument('--renames', type=Path, required=True, help='JSON mapping of old to current source names')
    args = parser.parse_args()
    try:
        if args.cmd == 'rename':
            count = rename_exports(args.firmware, json.loads(args.renames.read_bytes()))
            print(f'{args.firmware}: renamed {count} pinned exports')
        else:
            generate(args.firmware, args.reviews, args.out, args.manual_pairs)
    except (stock_code.SymbolError, registry.RegistryError) as error:
        parser.exit(1, f'mod_symbols.py: {error}\n')


if __name__ == '__main__':
    main()
