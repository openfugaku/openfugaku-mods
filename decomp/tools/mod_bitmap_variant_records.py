"""Verify freshly generated bitmap-variant records against stock and linked bytes.

The caller supplies a fresh locator discovery, its hand-authored firmware
policy, the generated plan, a decoded linked ELF, its parsed hook records, and
a byte reader for the selected stock firmware.  This module performs no file
or toolchain access: it reruns the policy selector and generator, then checks
that every selected candidate has exactly one correctly linked hook record.
"""
from decomp.tools.mod_bitmap_admission import COMPARE_WORD, verify_linked_stub
from decomp.tools.mod_bitmap_variant_hooks import generate
from decomp.tools.mod_bitmap_variant_policy import select
from decomp.tools.mod_bitmap_record_support import (
                 address as _shared_address,
                 elf_reader as _shared_elf_reader,
                 normalized_body as _shared_normalized_body,
                 read_exact as _shared_read_exact,
                 same_json as _shared_same_json,
                 stock_ranges as _shared_stock_ranges,
                 symbol as _shared_symbol,
                 unit_reader as _shared_unit_reader,
             )


HOOK_PREFIX = 'x70_bitmap_variants_admit_'
STUB_SIZE = 40
MAX_FUNCTION_SIZE = 0x10000
RESOURCE_LOOKUP_SYMBOL = 'x70_bitmap_resource'


class BitmapVariantRecordError(ValueError):
    """Fresh discovery, target bytes, generated hooks, or linked records disagree."""


def _same_json(left, right, field):
    _shared_same_json(left, right, field, BitmapVariantRecordError)


def _read_exact(read, address, size, field):
    return _shared_read_exact(read, address, size, field, BitmapVariantRecordError)


def _address(value, field):
    return _shared_address(value, field, BitmapVariantRecordError)


def _normalized_body(function, field):
    return _shared_normalized_body(function, field, MAX_FUNCTION_SIZE,
                                   BitmapVariantRecordError, require_entry=True)


def _stock_ranges(read, function, field):
    _shared_stock_ranges(read, function, field, MAX_FUNCTION_SIZE,
                         BitmapVariantRecordError)


def _unit_reader(readers, unit, field):
    return _shared_unit_reader(readers, unit, field, BitmapVariantRecordError)


def _symbol(elf, name, *, executable):
    return _shared_symbol(elf, name, executable=executable,
                          error_type=BitmapVariantRecordError)


def _elf_reader(elf):
    return _shared_elf_reader(elf, BitmapVariantRecordError)


def _candidate_key(hook):
    function = hook['function']
    return function['unit'], function['sha256'], hook['site']['compare'] - function['address']


def verify(*, discovery, policy, firmware_id, plan, elf, records,
           source_read, target_readers):
    """Verify one-to-one target variant hooks against fresh discovery and bytes.

    ``elf`` is the decoded result of ``mod.read_elf`` and ``records`` are the
    records returned by ``mod.parse_records``. The X70 source routine is read
    through ``source_read``; each target unit has its own reader in
    ``target_readers`` so overlapping overlay addresses cannot be confused.
    """
    if not callable(source_read):
        raise BitmapVariantRecordError('X70 source firmware stock-byte reader is required')

    try:
        selected = select(discovery, policy, firmware_id=firmware_id)
        fresh_plan = generate(discovery)
    except (ValueError, TypeError, KeyError) as error:
        raise BitmapVariantRecordError(f'fresh bitmap-variant selection failed: {error}') from error
    _same_json(plan, fresh_plan, 'generated bitmap-variant plan')

    source_proof = discovery['source']
    source_function = source_proof['function']
    source_site = source_proof['site']
    source_compare = _read_exact(source_read, source_site['compare'], 4, 'X70 source CMP')
    source_branch = _read_exact(source_read, source_site['branch'], 4,
                                'X70 source continuation branch')
    if (int.from_bytes(source_compare, 'little') != COMPARE_WORD
            or int.from_bytes(source_compare, 'little') != source_site['compare_word']):
        raise BitmapVariantRecordError('X70 source CMP bytes differ from fresh discovery')
    if int.from_bytes(source_branch, 'little') != source_site['branch_word']:
        raise BitmapVariantRecordError('X70 source branch bytes differ from fresh discovery')
    _stock_ranges(source_read, source_function, 'X70 source function')

    selected_candidates = [item['candidate'] for item in selected['variants']]
    hooks = fresh_plan['hooks']
    if len(hooks) != len(selected_candidates) or not hooks:
        raise BitmapVariantRecordError('generated hook set is not a complete one-to-one policy set')
    candidate_keys = {
        (candidate['function']['unit'], candidate['function']['sha256'],
         candidate['site']['compare'] - candidate['function']['address'])
        for candidate in selected_candidates
    }
    hook_by_key = {}
    for hook in hooks:
        key = _candidate_key(hook)
        if key not in candidate_keys or key in hook_by_key:
            raise BitmapVariantRecordError('generated hooks do not map one-to-one to selected variants')
        hook_by_key[key] = hook
    if set(hook_by_key) != candidate_keys:
        raise BitmapVariantRecordError('generated hook set omits a selected policy variant')

    hooks_by_name = {hook['name']: hook for hook in hooks}
    if len(hooks_by_name) != len(hooks):
        raise BitmapVariantRecordError('generated hook names are duplicated')
    addresses = {hook['address'] for hook in hooks}
    if len(addresses) != len(hooks):
        raise BitmapVariantRecordError('generated target compare addresses are duplicated')

    for hook in hooks:
        function = hook['function']
        site = hook['site']
        label = f'{hook["name"]} target'
        stock_read = _unit_reader(target_readers, function['unit'], label)
        compare = _read_exact(stock_read, site['compare'], 4, label + ' CMP')
        branch = _read_exact(stock_read, site['branch'], 4, label + ' continuation branch')
        if int.from_bytes(compare, 'little') != COMPARE_WORD:
            raise BitmapVariantRecordError(f'{label} stock CMP is not the exact A32 CMP r2,r3 word')
        if int.from_bytes(branch, 'little') != site['branch_word']:
            raise BitmapVariantRecordError(f'{label} stock branch bytes differ from fresh discovery')
        if (site['compare'] != hook['address'] or site['continuation'] != hook['continuation']
                or site['compare_word'] != COMPARE_WORD):
            raise BitmapVariantRecordError(f'{label} generated site differs from its stock proof')
        _stock_ranges(stock_read, function, label)
        for caller in hook['callers']:
            caller_function = caller['function']
            caller_label = f'{hook["name"]} caller'
            caller_read = _unit_reader(target_readers, caller_function['unit'], caller_label)
            for call in caller['call_sites']:
                actual = _read_exact(caller_read, call['address'], 4,
                                     f'{caller_label} BL at {call["address"]:#x}')
                if (actual != bytes.fromhex(call['bytes'])
                        or int.from_bytes(actual, 'little') != call['word']):
                    raise BitmapVariantRecordError(
                        f'{caller_label} stock BL bytes differ from fresh discovery')
            _stock_ranges(caller_read, caller_function, caller_label)

    if not isinstance(records, (list, tuple)):
        raise BitmapVariantRecordError('parsed hook records must be a sequence')
    expected_names = set(hooks_by_name)
    relevant_records = []
    for record in records:
        if not isinstance(record, dict):
            raise BitmapVariantRecordError('parsed hook record is malformed')
        if (record.get('name') in expected_names
                or (isinstance(record.get('name'), str)
                    and record['name'].startswith(HOOK_PREFIX))
                or record.get('address') in addresses):
            relevant_records.append(record)
    actual_names = [record.get('name') for record in relevant_records]
    if (len(relevant_records) != len(hooks)
            or len(actual_names) != len(set(actual_names))
            or set(actual_names) != expected_names):
        raise BitmapVariantRecordError('linked hook records are missing, duplicated, or extra')

    lookup = _symbol(elf, RESOURCE_LOOKUP_SYMBOL, executable=True)
    linked_read = _elf_reader(elf)
    verified = []
    for record in relevant_records:
        hook = hooks_by_name[record['name']]
        stub = _symbol(elf, hook['name'], executable=True)
        if stub['size'] != STUB_SIZE:
            raise BitmapVariantRecordError(
                f'{hook["name"]} linked stub size is {stub["size"]}, expected {STUB_SIZE}')
        if (type(record.get('kind')) is not int or record['kind'] != 5
                or record.get('mod') != 'lib-resources'
                or record.get('address') != hook['address']
                or record.get('expected') != COMPARE_WORD
                or record.get('value') != stub['value']):
            raise BitmapVariantRecordError(
                f'{hook["name"]} linked hook record differs from its target CMP or stub symbol')
        try:
            stub_proof = verify_linked_stub(
                linked_read,
                ranges=((stub['value'], stub['value'] + stub['size']),),
                entry=stub['value'],
                target_continuation=hook['continuation'],
                resource_lookup=lookup['value'],
            )
        except ValueError as error:
            raise BitmapVariantRecordError(
                f'{hook["name"]} linked stub verification failed: {error}') from error
        verified.append(dict(
            name=hook['name'], address=hook['address'], stub=stub['value'],
            continuation=hook['continuation'], resource_lookup=lookup['value'],
            stock_compare_word=COMPARE_WORD,
            stock_branch_word=hook['site']['branch_word'],
            stub_proof=stub_proof,
        ))

    return dict(firmware=firmware_id, proof_sha256=fresh_plan['proof_sha256'],
                variants=verified)
