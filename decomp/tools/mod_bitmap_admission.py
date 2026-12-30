"""Check a bitmap admission compare and its stock continuation in A32 code.

The caller supplies complete, byte-readable body ranges for one X70 source
function and one target candidate function. A function may have split body
spans. This module verifies the source compare named by the hook, then requires
one equivalent target sequence in the supplied target body. It never selects
a function or firmware address itself.
"""
import hashlib
import json
import re

from decomp.tools import stock_code


BITMAP_ID_BASE = 0x1000000
BRANCH_CONDITIONS = frozenset(('bhi', 'bls'))
MAX_FUNCTION_BYTES = 0x10000
COMPARE_WORD = 0xe1520003
ADMISSION_HOOKS = {
    'x70_bitmap_classify_admit': ('ov48b_classify_resource', 0x34),
    'x70_bitmap_text_admit': ('ov48b_resource_text', 0x48),
    'x70_bitmap_variants_admit': ('ov48b_any_resource_variants', 0x38),
    'x70_bitmap_extents_admit': ('ov48b_resource_extents', 0x104),
    'x70_bitmap_widths_admit': ('ov48b_resource_variant_widths', 0xd0),
    'x70_bitmap_grid_admit': ('overlay_draw_grid_resource_with_mode', 0x84),
    'x70_bitmap_pixel_admit': ('overlay_draw_pixel_resource', 0x110),
    'x70_bitmap_scaled_admit': ('overlay_draw_scaled_resource', 0x118),
    'x70_bitmap_fitted_admit': ('overlay_draw_resource_fitted_to_grid', 0x94),
    'x70_bitmap_pixels_admit': ('overlay_draw_resource_pixels', 0x128),
}
_IMMEDIATE = re.compile(r'#(0x[0-9a-fA-F]+|[0-9]+)\Z')
_ADD = re.compile(r'r2, (r(?:[0-9]|1[0-5])), #(0x[0-9a-fA-F]+|[0-9]+)\Z')
_MOVW = re.compile(r'r3, #(0x[0-9a-fA-F]+|[0-9]+)\Z')


class BitmapAdmissionError(ValueError):
    """The supplied function bytes do not prove one admission site."""


def _number(value):
    if isinstance(value, bool):
        raise BitmapAdmissionError('function range addresses must be integers')
    if isinstance(value, int):
        return value
    if isinstance(value, str):
        try:
            return int(value, 0)
        except ValueError as error:
            raise BitmapAdmissionError('function range address is not an integer') from error
    raise BitmapAdmissionError('function range addresses must be integers')


def _ranges(ranges, side):
    try:
        result = tuple((_number(lo), _number(hi)) for lo, hi in ranges)
    except (TypeError, ValueError) as error:
        raise BitmapAdmissionError(f'{side}: malformed function ranges') from error
    if not result:
        raise BitmapAdmissionError(f'{side}: complete function ranges are required')
    previous = -1
    total = 0
    for lo, hi in result:
        if lo < 0 or lo % 4 or hi % 4 or hi <= lo or lo < previous:
            raise BitmapAdmissionError(f'{side}: ranges must be aligned, ordered, and nonoverlapping')
        total += hi - lo
        if total > MAX_FUNCTION_BYTES:
            raise BitmapAdmissionError(f'{side}: function body exceeds the checked size bound')
        previous = hi
    return result


def _contains(ranges, address, size=4):
    return any(lo <= address and address + size <= hi for lo, hi in ranges)


def _body(read, ranges, side):
    instructions = {}
    raw = bytearray()

    def bounded_read(address, size):
        if not _contains(ranges, address, size):
            raise BitmapAdmissionError(f'{side}: instruction read escapes supplied function ranges')
        data = read(address, size)
        if len(data) != size:
            raise BitmapAdmissionError(f'{side}: short stock-byte read at {address:#x}')
        return data

    for lo, hi in ranges:
        size = hi - lo
        if size % 4:
            raise BitmapAdmissionError(f'{side}: A32 function range is not word-sized')
        body = bounded_read(lo, size)
        raw.extend(body)
        for address in range(lo, hi, 4):
            try:
                instruction = stock_code.instruction(bounded_read, address)
            except ValueError as error:
                raise BitmapAdmissionError(
                    f'{side}: cannot decode checked A32 word at {address:#x}') from error
            if instruction.address != address or instruction.size != 4:
                raise BitmapAdmissionError(f'{side}: incomplete A32 decode at {address:#x}')
            instructions[address] = instruction
    return instructions, dict(
        ranges=[list(span) for span in ranges],
        size=len(raw),
        sha256=hashlib.sha256(raw).hexdigest(),
    )


def _parse_immediate(text):
    match = _IMMEDIATE.fullmatch(text.strip())
    return int(match.group(1), 0) if match else None


def _site_at(instructions, ranges, compare_address):
    """Return the checked add/bound/compare/branch sequence, or None."""
    if compare_address % 4 or not _contains(ranges, compare_address):
        return None
    add = instructions.get(compare_address - 8)
    bound = instructions.get(compare_address - 4)
    compare = instructions.get(compare_address)
    branch = instructions.get(compare_address + 4)
    if not all((add, bound, compare, branch)):
        return None
    if not all(_contains(ranges, address) for address in
               (compare_address - 8, compare_address - 4, compare_address,
                compare_address + 4)):
        return None

    add_match = _ADD.fullmatch(add.op_str) if add.mnemonic == 'add' else None
    bound_match = _MOVW.fullmatch(bound.op_str) if bound.mnemonic == 'movw' else None
    if (not add_match or int(add_match.group(2), 0) != BITMAP_ID_BASE
            or not bound_match or compare.mnemonic != 'cmp'
            or compare.op_str != 'r2, r3'
            or branch.mnemonic not in BRANCH_CONDITIONS):
        return None

    target = _parse_immediate(branch.op_str)
    if target is None or target % 4 or target not in instructions or not _contains(ranges, target):
        return None
    compare_word = int.from_bytes(compare.bytes, 'little')
    if compare_word != COMPARE_WORD:
        return None
    branch_word = int.from_bytes(branch.bytes, 'little')
    site_bytes = compare.bytes + branch.bytes
    return dict(
        compare=compare_address,
        compare_word=compare_word,
        bound_address=bound.address,
        bound_word=int.from_bytes(bound.bytes, 'little'),
        bound=int(bound_match.group(1), 0),
        add_address=add.address,
        add_word=int.from_bytes(add.bytes, 'little'),
        add_source=add_match.group(1),
        bitmap_id_base=BITMAP_ID_BASE,
        branch=branch.address,
        branch_word=branch_word,
        branch_condition=branch.mnemonic,
        branch_target=target,
        # The replacement replays CMP, so resume at the branch that consumes
        # its flags rather than after the branch.
        continuation=branch.address,
        site_bytes=site_bytes.hex(),
        site_sha256=hashlib.sha256(site_bytes).hexdigest(),
    )


def _checked_source(read, ranges, compare_address):
    instructions, function = _body(read, ranges, 'source')
    site = _site_at(instructions, ranges, compare_address)
    if site is None:
        raise BitmapAdmissionError(
            f'source compare at {compare_address:#x} lacks the checked bitmap admission sequence')
    return dict(function=function, site=site), instructions


def _target_candidates(instructions, ranges, branch_condition):
    candidates = []
    for lo, hi in ranges:
        for address in range(lo, hi, 4):
            instruction = instructions[address]
            if instruction.mnemonic != 'cmp' or instruction.op_str != 'r2, r3':
                continue
            site = _site_at(instructions, ranges, address)
            if site is not None and site['branch_condition'] == branch_condition:
                candidates.append(site)
    return candidates


def locate(source_read, target_read, *, source_ranges, target_ranges, source_compare):
    """Resolve one checked source admission site to one target site.

    Each range argument is a sequence of half-open spans for one complete
    function body. All instruction and branch-target reads are constrained to
    those supplied spans. Target bounds may differ; the bitmap ID base,
    compared registers, and BHI/BLS condition must match the source sequence.
    """
    source_ranges = _ranges(source_ranges, 'source')
    target_ranges = _ranges(target_ranges, 'target')
    source, _source_instructions = _checked_source(
        source_read, source_ranges, _number(source_compare))
    target_instructions, target_function = _body(target_read, target_ranges, 'target')
    candidates = _target_candidates(
        target_instructions, target_ranges, source['site']['branch_condition'])
    if len(candidates) != 1:
        raise BitmapAdmissionError(
            f'expected one target bitmap admission compare/continuation, found {len(candidates)}')
    return dict(
        source=source,
        target=dict(function=target_function, site=candidates[0]),
    )


def verify_linked_stub(read, *, ranges, entry, target_continuation, resource_lookup):
    """Check the linked admission stub, its lookup call and both exits.

    The function ranges describe the complete linked A32 stub. Its final five
    instructions must be BNE-to-admitted-CMP, stock CMP, B continuation,
    admitted-path CMP, B continuation. Both unconditional branches must land
    at the scanner-proved target continuation.
    """
    ranges = _ranges(ranges, 'stub')
    entry = _number(entry)
    target_continuation = _number(target_continuation)
    resource_lookup = _number(resource_lookup)
    if entry != ranges[0][0]:
        raise BitmapAdmissionError('stub entry must start its first supplied function range')
    if target_continuation % 4 or resource_lookup % 4:
        raise BitmapAdmissionError('stub branch targets must be A32-aligned')
    if ranges != ((entry, entry + 40),):
        raise BitmapAdmissionError('stub must contain the complete ten-instruction admission sequence')

    instructions, function = _body(read, ranges, 'stub')
    for offset, word in ((0, 0xe92d500f), (4, 0xe2420401),
                         (12, 0xe3500000), (16, 0xe8bd500f)):
        if int.from_bytes(instructions[entry + offset].bytes, 'little') != word:
            raise BitmapAdmissionError(f'stub lookup setup or register preservation differs at {entry + offset:#x}')
    call = instructions[entry + 8]
    if call.mnemonic != 'bl' or _parse_immediate(call.op_str) != resource_lookup:
        raise BitmapAdmissionError('stub lookup call does not reach the checked resource lookup')
    end = ranges[-1][1]
    bne_address, replay_address, first_branch_address, accepted_cmp_address, second_branch_address = (
        end - 20, end - 16, end - 12, end - 8, end - 4)
    checked_addresses = (bne_address, replay_address, first_branch_address,
                         accepted_cmp_address, second_branch_address)
    if not all(_contains(ranges, address) for address in checked_addresses):
        raise BitmapAdmissionError('stub continuation sequence escapes supplied function ranges')

    bne = instructions[bne_address]
    replay = instructions[replay_address]
    first_branch = instructions[first_branch_address]
    accepted_cmp = instructions[accepted_cmp_address]
    second_branch = instructions[second_branch_address]
    unconditional_branches = [
        instruction.address for instruction in instructions.values()
        if instruction.mnemonic == 'b'
    ]
    if unconditional_branches != [first_branch_address, second_branch_address]:
        raise BitmapAdmissionError('stub must have exactly two final unconditional continuation branches')
    if bne.mnemonic != 'bne' or _parse_immediate(bne.op_str) != accepted_cmp_address:
        raise BitmapAdmissionError('stub BNE must select the admitted-path comparison')
    replay_word = int.from_bytes(replay.bytes, 'little')
    if (replay.mnemonic != 'cmp' or replay.op_str != 'r2, r3'
            or replay_word != COMPARE_WORD):
        raise BitmapAdmissionError('stub does not replay the exact stock CMP r2,r3')
    accepted_word = int.from_bytes(accepted_cmp.bytes, 'little')
    if (accepted_cmp.mnemonic != 'cmp' or accepted_cmp.op_str != 'r0, r0'
            or accepted_word != 0xe1500000):
        raise BitmapAdmissionError('stub admitted path does not set equal flags with CMP r0,r0')

    branches = []
    for instruction in (first_branch, second_branch):
        branch_target = _parse_immediate(instruction.op_str)
        if instruction.mnemonic != 'b' or branch_target != target_continuation:
            raise BitmapAdmissionError(
                f'stub continuation branch at {instruction.address:#x} does not reach '
                f'{target_continuation:#x}')
        branches.append(dict(
            address=instruction.address,
            word=int.from_bytes(instruction.bytes, 'little'),
            target=branch_target,
        ))

    return dict(
        function=function,
        entry=entry,
        resource_lookup=dict(address=call.address, word=int.from_bytes(call.bytes, 'little'),
                             target=resource_lookup),
        target_continuation=target_continuation,
        replayed_cmp=dict(
            address=replay.address,
            word=replay_word,
            registers=['r2', 'r3'],
        ),
        admitted_cmp=dict(address=accepted_cmp.address, word=accepted_word),
        conditional_branch=dict(
            address=bne.address,
            word=int.from_bytes(bne.bytes, 'little'),
            condition='bne',
            target=accepted_cmp_address,
        ),
        continuation_branches=branches,
    )


def _row_ranges(row, side):
    value = row.get(side + '_ranges')
    if isinstance(value, str):
        try:
            value = json.loads(value)
        except ValueError as error:
            raise BitmapAdmissionError(f'{side}: checked function ranges are malformed') from error
    return _ranges(value, side)


def _guarded_function(read, row, side):
    entry = _number(row.get(side + '_address'))
    ranges = _row_ranges(row, side)
    if not _contains(ranges, entry):
        raise BitmapAdmissionError(f'{side}: checked function entry is outside its ranges')
    expected_hash = row.get(side + '_sha256')
    if not isinstance(expected_hash, str) or not re.fullmatch(r'[0-9a-f]{64}', expected_hash):
        raise BitmapAdmissionError(f'{side}: complete function byte hash is missing')
    actual_hash = hashlib.sha256(b''.join(read(lo, hi - lo) for lo, hi in ranges)).hexdigest()
    if actual_hash != expected_hash:
        raise BitmapAdmissionError(f'{side}: complete function byte hash differs from checked row')
    return entry, ranges, actual_hash


def site_policy(target, rows):
    """Return a pure mod_port site-policy adapter for bitmap CMP hooks.

    This checks stock admission bytes and the row's complete function hashes.
    It does not generate or validate the linked hook stub's resume branch. A
    stub continuation must be independently generated and checked before this
    policy is wired into a build.
    """
    firmware = target.get('firmware') if isinstance(target, dict) else None
    if not isinstance(firmware, str) or not firmware:
        raise BitmapAdmissionError('bitmap admission policy requires a named target firmware')

    def verify(hook, row, source_read, target_read, source_address):
        hook_name = hook.get('name')
        definition = ADMISSION_HOOKS.get(hook_name)
        if definition is None:
            return None
        symbol, source_offset = definition
        if (hook.get('mod') != 'lib-resources' or hook.get('kind') != 5
                or hook.get('site') != (symbol, source_offset)
                or hook.get('expected') != COMPARE_WORD or hook.get('expected_symbol')):
            raise BitmapAdmissionError('bitmap admission hook declaration differs from its checked source site')

        checked_row = rows.get(symbol) if isinstance(rows, dict) else None
        if (not isinstance(checked_row, dict) or checked_row.get('name') != symbol
                or checked_row.get('kind') != 'function'):
            raise BitmapAdmissionError(f'{symbol}: checked source/target function row is unresolved')
        if not isinstance(row, dict) or row != checked_row:
            raise BitmapAdmissionError(f'{symbol}: hook row differs from the resolved function mapping')

        source_entry, source_ranges, source_hash = _guarded_function(
            source_read, checked_row, 'x70')
        target_entry, target_ranges, target_hash = _guarded_function(
            target_read, checked_row, 'other')
        expected_source_address = source_entry + source_offset
        if _number(source_address) != expected_source_address:
            raise BitmapAdmissionError('bitmap admission source hook address differs from its checked declaration')

        proof = locate(
            source_read, target_read,
            source_ranges=source_ranges,
            target_ranges=target_ranges,
            source_compare=expected_source_address,
        )
        if (proof['source']['function']['sha256'] != source_hash
                or proof['target']['function']['sha256'] != target_hash):
            raise BitmapAdmissionError('bitmap admission scanner hashes differ from the checked row guards')
        source_site = proof['source']['site']
        target_site = proof['target']['site']
        if (source_site['compare_word'] != COMPARE_WORD
                or target_site['compare_word'] != COMPARE_WORD):
            raise BitmapAdmissionError('bitmap admission source/target CMP word guard differs')

        semantic = dict(
            bitmap_admission=dict(
                target_firmware=firmware,
                source_symbol=symbol,
                source_hook_offset=source_offset,
                source=proof['source'],
                target=proof['target'],
                stub_continuation=dict(
                    status='not_checked',
                    requirement='independently generate and verify the stub continuation before enabling this policy',
                ),
            ),
        )
        return dict(
            name=hook_name,
            symbol=symbol,
            offset=target_site['compare'] - target_entry,
            x70_address=expected_source_address,
            address=target_site['compare'],
            other_unit=checked_row.get('other_unit', 'main'),
            x70_word=source_site['compare_word'],
            stock_word=target_site['compare_word'],
            expected_word=target_site['compare_word'],
            normalized=None,
            kind=5,
            semantic_site=semantic,
        )

    return verify
