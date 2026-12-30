"""Select and generate target-local stubs for bitmap admission CMP sites.

Checked function rows select mapped target bodies. Per-firmware local-site
graphs select roles without a usable whole-function mapping. None of these
hooks calls a target function: each replaces one CMP and preserves its local
register/flags contract.
"""
import hashlib
import json
import re
from pathlib import Path

from decomp.tools import mod_symbols
from decomp.tools.mod_bitmap_admission import (
                 ADMISSION_HOOKS,
                 COMPARE_WORD,
                 BitmapAdmissionError,
                 _contains,
                 _number,
                 _ranges,
                 locate,
                 site_policy,
             )


LOCAL_GRAPH_KIND = 'bitmap-admission-local-site-graph'
NON_VARIANT_HOOKS = tuple(
    name for name in ADMISSION_HOOKS
    if name != 'x70_bitmap_variants_admit'
)
_HEX_BYTES = re.compile(r'(?:[0-9a-fA-F]{2})+\Z')


class BitmapAdmissionHooksError(ValueError):
    """The selected target lacks the checked bitmap-site evidence."""


def load_graph(path):
    """Read a target-local site graph policy."""
    try:
        value = json.loads(Path(path).read_text())
    except (OSError, json.JSONDecodeError) as error:
        raise BitmapAdmissionHooksError(f'cannot read bitmap admission site graph: {path}') from error
    if not isinstance(value, dict):
        raise BitmapAdmissionHooksError('bitmap admission site graph must be a JSON object')
    return value


def _digest(data):
    return hashlib.sha256(data).hexdigest()


def _graph_for_target(target, graph, target_unit_image):
    if (not isinstance(graph, dict) or graph.get('schema') != 1
            or graph.get('kind') != LOCAL_GRAPH_KIND):
        raise BitmapAdmissionHooksError('bitmap admission site graph has an unsupported schema or kind')
    if (not isinstance(target, dict)
            or not isinstance(target.get('firmware'), str)
            or graph.get('firmware') != target.get('firmware')
            or graph.get('firmware_sha256') != target.get('firmware_sha256')):
        raise BitmapAdmissionHooksError('bitmap admission site graph does not match the selected firmware')
    unit = graph.get('unit')
    selected_units = target.get('stock_units')
    if (not isinstance(unit, str) or not isinstance(selected_units, list)
            or unit not in selected_units):
        raise BitmapAdmissionHooksError('bitmap admission policy unit is not selected by the target')
    if (not isinstance(target_unit_image, dict)
            or target_unit_image.get('unit') != unit
            or not isinstance(target_unit_image.get('data'), bytes)):
        raise BitmapAdmissionHooksError('bitmap admission needs the policy-selected stock unit image')
    if _digest(target_unit_image['data']) != graph.get('unit_sha256'):
        raise BitmapAdmissionHooksError('bitmap admission stock unit bytes differ from the checked graph')
    local_sites = graph.get('local_sites')
    if (not isinstance(local_sites, dict)
            or not local_sites
            or not set(local_sites) <= set(NON_VARIANT_HOOKS)
            or any(not isinstance(policy, dict) for policy in local_sites.values())):
        raise BitmapAdmissionHooksError('bitmap admission local-site graph entries are malformed')
    return unit, local_sites


def _hash_ranges(read, ranges):
    return _digest(b''.join(read(lo, hi - lo) for lo, hi in ranges))


def _matching_body(functions, read, *, body_sha256, body_size, field):
    matches = []
    for entry, ranges in functions.items():
        checked = _ranges(ranges, field)
        size = sum(hi - lo for lo, hi in checked)
        if size == body_size and _hash_ranges(read, checked) == body_sha256:
            if not _contains(checked, _number(entry)):
                raise BitmapAdmissionHooksError(f'{field} entry is outside its body ranges')
            matches.append((_number(entry), checked))
    if len(matches) != 1:
        raise BitmapAdmissionHooksError(
            f'{field} body hash must select exactly one function, found {len(matches)}')
    return matches[0]


def _decode_bl_target(address, word):
    if word >> 24 != 0xeb:
        raise BitmapAdmissionHooksError('local caller graph contains a non-BL instruction')
    displacement = word & 0xffffff
    if displacement & 0x800000:
        displacement -= 1 << 24
    return address + 8 + displacement * 4


def _local_site_target(name, source_read, target_read, source_symbols,
                       source_functions, target_functions, graph, unit):
    symbol, source_offset = ADMISSION_HOOKS[name]
    source_entry = source_symbols.get(symbol)
    if source_entry is None:
        raise BitmapAdmissionHooksError(f'{symbol}: X70 source symbol is unresolved')
    source_ranges = source_functions.get(source_entry)
    if not source_ranges or not _contains(_ranges(source_ranges, 'source'), source_entry):
        raise BitmapAdmissionHooksError(f'{symbol}: complete X70 source body is unavailable')
    source_ranges = _ranges(source_ranges, 'source')

    target_entry, target_ranges = _matching_body(
        target_functions, target_read,
        body_sha256=graph.get('body_sha256'),
        body_size=graph.get('body_size'),
        field='local target',
    )
    proof = locate(
        source_read, target_read,
        source_ranges=source_ranges,
        target_ranges=target_ranges,
        source_compare=source_entry + source_offset,
    )
    target_site = proof['target']['site']
    if (target_site['compare'] - target_entry != _number(graph.get('compare_offset'))
            or target_site['branch_condition'] != graph.get('branch_condition')
            or target_site['site_sha256'] != graph.get('site_sha256')):
        raise BitmapAdmissionHooksError('local target CMP site differs from its site graph')

    callers = graph.get('callers')
    if not isinstance(callers, list) or not callers:
        raise BitmapAdmissionHooksError('local site graph has no caller edges')
    checked_callers = []
    for caller_index, caller_policy in enumerate(callers):
        if not isinstance(caller_policy, dict):
            raise BitmapAdmissionHooksError('local caller graph entry is malformed')
        caller_entry, caller_ranges = _matching_body(
            target_functions, target_read,
            body_sha256=caller_policy.get('body_sha256'),
            body_size=caller_policy.get('body_size'),
            field=f'local caller {caller_index}',
        )
        calls = caller_policy.get('calls')
        if not isinstance(calls, list) or not calls:
            raise BitmapAdmissionHooksError('local caller graph has no direct calls')
        checked_calls = []
        seen_offsets = set()
        for call in calls:
            if not isinstance(call, dict):
                raise BitmapAdmissionHooksError('local caller call edge is malformed')
            offset = _number(call.get('offset'))
            raw = call.get('bytes')
            if (offset in seen_offsets or offset % 4 or not isinstance(raw, str)
                    or not _HEX_BYTES.fullmatch(raw) or len(bytes.fromhex(raw)) != 4):
                raise BitmapAdmissionHooksError('local caller edge has invalid bytes or offset')
            seen_offsets.add(offset)
            callsite = caller_entry + offset
            if not _contains(caller_ranges, callsite):
                raise BitmapAdmissionHooksError('local caller edge lies outside its complete body')
            encoded = target_read(callsite, 4)
            word = int.from_bytes(encoded, 'little')
            if encoded.hex() != raw.lower() or _decode_bl_target(callsite, word) != target_entry:
                raise BitmapAdmissionHooksError('local caller edge does not reach the selected body')
            checked_calls.append(dict(address=callsite, offset=offset,
                                      word=word, bytes=encoded.hex(), target=target_entry))
        checked_callers.append(dict(
            function=dict(address=caller_entry,
                          ranges=[list(span) for span in caller_ranges],
                          size=sum(hi - lo for lo, hi in caller_ranges),
                          sha256=caller_policy['body_sha256']),
            calls=checked_calls,
        ))

    if proof['source']['site']['compare_word'] != COMPARE_WORD:
        raise BitmapAdmissionHooksError('local source CMP differs from the declared hook word')
    return dict(
        source=proof['source'],
        target=dict(
            unit=unit,
            function=dict(address=target_entry,
                          ranges=[list(span) for span in target_ranges],
                          size=sum(hi - lo for lo, hi in target_ranges),
                          sha256=graph['body_sha256']),
            site=target_site,
        ),
        selection=dict(kind='local-site-graph', callers=checked_callers),
    )


def _mapped_target(name, target, rows, source_read, target_read, unit):
    symbol, source_offset = ADMISSION_HOOKS[name]
    row = rows.get(symbol) if isinstance(rows, dict) else None
    if (not isinstance(row, dict) or row.get('name') != symbol
            or row.get('kind') != 'function'
            or row.get('other_unit') != unit
            or row.get('tier') not in mod_symbols.FUNCTION_GRADES
            or (row.get('tier') == 'weak'
                and (not isinstance(row.get('review'), str) or not row['review'].strip()))):
        raise BitmapAdmissionHooksError(f'{symbol}: checked function mapping row is unresolved or ineligible')
    hook = dict(
        name=name,
        mod='lib-resources',
        kind=5,
        site=(symbol, source_offset),
        expected=COMPARE_WORD,
        expected_symbol=None,
    )
    source_address = int(row['x70_address'], 0) + source_offset
    try:
        selected = site_policy(target, rows)(hook, row, source_read, target_read, source_address)
    except (BitmapAdmissionError, KeyError, TypeError, ValueError) as error:
        raise BitmapAdmissionHooksError(f'{name}: {error}') from error
    semantic = selected['semantic_site']['bitmap_admission']
    return dict(
        source=semantic['source'],
        target=dict(
            unit=selected['other_unit'],
            function=semantic['target']['function'],
            site=semantic['target']['site'],
        ),
        selection=dict(kind='mapped-function-row', grade=row['tier']),
    )


def _stub(name, address, continuation):
    resume = '__' + name + '_resume'
    assembly = '\n'.join((
        f'.global {resume}',
        f'.set {resume}, 0x{continuation:08x}',
        f'.section .text.{name},"ax",%progbits',
        '.arm',
        '.balign 4',
        f'.global {name}',
        f'.type {name},%function',
        f'{name}:',
        '    push {r0-r3,ip,lr}',
        '    sub r0,r2,#(1<<24)',
        '    bl x70_bitmap_resource',
        '    cmp r0,#0',
        '    pop {r0-r3,ip,lr}',
        '    bne 1f',
        '    cmp r2,r3',
        f'    b {resume}',
        '1:  cmp r0,r0',
        f'    b {resume}',
        f'.size {name},.-{name}',
        f'fm_hook_insn 0x{address:08x}, {name}, 0x{COMPARE_WORD:08x}',
    ))
    return resume, assembly


def generate(target, rows, source_read, target_unit_image, *, source_symbols,
             source_functions, target_functions, graph):
    """Return nine checked target sites, continuations, and production A32 stubs.

    `target_unit_image` is the registered image `{unit, base, data}` selected
    by the per-firmware policy. Mapped roles use checked function rows. Roles
    listed in the local-site graph use their local body/caller evidence and do
    not create function mappings or whole-function ABI claims.
    """
    unit, local_sites = _graph_for_target(target, graph, target_unit_image)
    base = _number(target_unit_image.get('base'))
    data = target_unit_image['data']
    target_read = _image_reader(base, data)
    if len(NON_VARIANT_HOOKS) != 9 or set(NON_VARIANT_HOOKS) != set(ADMISSION_HOOKS) - {'x70_bitmap_variants_admit'}:
        raise BitmapAdmissionHooksError('non-variant bitmap hook inventory changed')

    selected = []
    for name in NON_VARIANT_HOOKS:
        try:
            if name in local_sites:
                proof = _local_site_target(name, source_read, target_read,
                                           source_symbols, source_functions,
                                           target_functions, local_sites[name], unit)
            else:
                proof = _mapped_target(name, target, rows, source_read, target_read, unit)
        except (BitmapAdmissionError, KeyError, TypeError, ValueError) as error:
            raise BitmapAdmissionHooksError(f'{name}: {error}') from error
        site = proof['target']['site']
        continuation = _number(site.get('continuation'))
        address = _number(site.get('compare'))
        if site.get('compare_word') != COMPARE_WORD or continuation != _number(site.get('branch')):
            raise BitmapAdmissionHooksError(f'{name}: selected CMP/continuation proof is incomplete')
        resume, assembly = _stub(name, address, continuation)
        selected.append(dict(
            name=name,
            symbol=ADMISSION_HOOKS[name][0],
            source_hook_offset=ADMISSION_HOOKS[name][1],
            address=address,
            expected=COMPARE_WORD,
            continuation=continuation,
            resume_symbol=resume,
            source=proof['source'],
            target=proof['target'],
            selection=proof['selection'],
            assembly=assembly,
        ))

    selected.sort(key=lambda item: item['name'])
    if len({item['address'] for item in selected}) != 9:
        raise BitmapAdmissionHooksError('bitmap admission roles do not select nine unique target sites')
    assembly = '\n'.join(
        ['#include "x70mod.h"', '', '.syntax unified', '.arm', '']
        + [part for item in selected for part in (item['assembly'], '')]
    )
    proof_payload = dict(
        firmware=target['firmware'],
        firmware_sha256=target['firmware_sha256'],
        unit=unit,
        unit_sha256=graph['unit_sha256'],
        hooks=[{key: value for key, value in item.items() if key != 'assembly'}
               for item in selected],
    )
    proof_payload['proof_sha256'] = _digest(json.dumps(
        proof_payload, sort_keys=True, separators=(',', ':')).encode())
    return dict(firmware=target['firmware'], hooks=selected,
                assembly=assembly, proof=proof_payload)


def _image_reader(base, data):
    end = base + len(data)

    def read(address, size):
        if address < base or address + size > end:
            raise BitmapAdmissionHooksError(
                f'target read escapes the registered section at {address:#x}+{size:#x}')
        return data[address - base:address - base + size]

    return read
