"""Bind the native MOVDC 0x4002 through-start handler.

The source request sender emits a checked 0x4002/0xd4 message. The native
message tables select one complete start handler for that request. This
locator joins those two independent contracts and pins the full handler and
sender bodies; it does not claim the target handler has X70's object layout.
"""
import hashlib
import struct

from . import symbol_resolution


SYMBOL = 'operation_start_through_4002'
SENDER_SYMBOL = 'operation_send_through_start'
BODY_BYTES = 0x360
SENDER_BYTES = 0x174
EVENT_CODE = 0x4002
EVENT_COUNT = 13
EVENT_TABLE_BYTES = 12 + EVENT_COUNT * 8

BODY_HASHES = {
    'x70-110': 'd13f4ea51b380a150f37458ca9ab856b40fcad957fc1fa6deb08e202fc31f009',
    'xe2-411': '50077746d6b6c7dec0ce0e52e8b20aef29e3434754b12d1968e29cb35758c593',
    'xe2s-111': '564c85f71b2fbb117a55bf90d376f38b58ec9bd1d17a14565683aa54620c626e',
}
SENDER_HASHES = {
    'x70-110': '94129c2641eff1db27f8c7d6580e354a119b433f2a227945f946acb6d33583ba',
    'xe2-411': '8483bf07886ef5b79066e41d6a88d8d71cc06b23296fd8dd8225a664a066af68',
    'xe2s-111': 'e67bb51f579cede65df9e4356172aa8cc48489ba88961e1eb0bf92326c3ece77',
}
TABLE_HASHES = {
    'x70-110': (
        '0a68b1998f3d70b1de7f09531e0f7586153ee302fe9f0a1a54b989db1f5c67c6',
        'bd950dee9543750fe1cb6d15a0b3d824e6dcf8738e02d76d0a6c7b79a2a6784e',
    ),
    'xe2-411': (
        '35e979d23c9afb02fe82a97a8777c0ab3e5d23acc1ccd5c0d493ac4925647b38',
        '46d7c4378f8efd55fea5bff6b66621eb4dc9c29f59b4222aa51ed0462c1391e2',
    ),
    'xe2s-111': (
        '0c623b4c9eac60d3b6540a0a65d598d63396d3aadc993ebaa5b631378d813ddb',
        '283077874621d322020033313cf1842710dd807a97349df27c10ad2e71a13986',
    ),
}

COPY_BLOCKS = (
    (0x20, 0x00, 0x00, 0x10),
    (0x30, 0x38, 0x10, 0x18),
    (0x40, 0x58, 0x28, 0x10),
    (0x50, 0x70, 0x38, 0x0c),
    (0x60, 0x80, 0x44, 0x40),
    (0x70, 0xc4, 0x84, 0x2c),
)

HANDLER_CALLEE_CALLS = {
    'result_save_input_snapshot': ((0x08,), (0x08,)),
    'interface_copy_memory': ((0x20, 0x30, 0x40, 0x50, 0x60, 0x70),
                              (0x20, 0x30, 0x40, 0x50, 0x60, 0x70)),
    'result_clear_work_buffer': ((0x9c,), (0x9c,)),
    'result_read_diagnostic_bytes': ((0x15c,), (0x15c,)),
    'lens_control_get_valid_resource_index': ((0x160,), (0x160,)),
    'result_reset_limits': ((0x1d0,), (0x1cc,)),
    'control_mark_result_update_pending': ((0x1d4,), (0x1d0,)),
    'dcf_get_parameter_handle': ((0x228,), (0x224,)),
    'interface_register_group_callback': ((0x340, 0x358), (0x33c, 0x354)),
}
SENDER_CALLEE_CALLS = {
    'interface_copy_memory': (0x40, 0x60, 0x7c, 0x98, 0xb4, 0xd0, 0xe8),
    'dispatch_send_message': (0x15c,),
}

PANEL_WINDOWS = {
    'x70-110': dict(panel=0x284, compare_zero=0x288, compare_three=0x28c,
                    branch=0x290, callback_arg=0x2a0, callback=0x2a4,
                    return_=0x2a8, running=0x2ac, state_value=0x2b4,
                    state_store=0x2b8),
    'xe2-411': dict(panel=0x280, compare_zero=0x284, compare_three=0x288,
                    branch=0x28c, callback_arg=0x29c, callback=0x2a0,
                    return_=0x2a4, running=0x2a8, state_value=0x2b0,
                    state_store=0x2b4),
    'xe2s-111': dict(panel=0x280, compare_zero=0x284, compare_three=0x288,
                     branch=0x28c, callback_arg=0x29c, callback=0x2a0,
                     return_=0x2a4, running=0x2a8, state_value=0x2b0,
                     state_store=0x2b4),
}
PANEL_ZERO_OFFSETS = {
    'x70-110': 0x23c,
    'xe2-411': 0x238,
    'xe2s-111': 0x238,
}
REGISTRATION_OFFSETS = {
    'x70-110': (0x340, 0x358),
    'xe2-411': (0x33c, 0x354),
    'xe2s-111': (0x33c, 0x354),
}


def _digest(data):
    return hashlib.sha256(data).hexdigest()


def _source_member(resolver, symbols, name):
    if name not in symbols:
        raise ValueError('Canonical source symbol is missing: ' + name)
    address = symbols[name]
    members = resolver.index.find(firmware=resolver.source.entry['id'],
                                  unit='main', address=address)
    if len(members) != 1:
        raise ValueError('Canonical source symbol lacks one indexed main function: ' + name)
    return members[0]


def _target_named_member(resolver, source_member, name):
    source_key = source_member['key']
    hits = resolver.index.find(name, firmware=resolver.target.entry['id'], unit='main')
    matches = []
    for hit in hits:
        donors = [donor for donor in hit.get('name_donors', [])
                  if donor.get('firmware') == source_key['firmware']
                  and donor.get('unit') == source_key['unit']
                  and donor.get('address') == source_key['address']]
        if len(donors) > 1:
            raise ValueError('Mapped function has duplicate canonical source donors: ' + name)
        if donors:
            matches.append((hit, donors[0]))
    if not matches:
        raise ValueError(f'{name} lacks a target row from its canonical source symbol')
    try:
        best_rank = min(symbol_resolution.GRADES.index(donor['grade'])
                        for _, donor in matches)
    except ValueError as error:
        raise ValueError(name + ' has an unsupported target mapping grade') from error
    best = [(hit, donor) for hit, donor in matches
            if symbol_resolution.GRADES.index(donor['grade']) == best_rank]
    if len(best) != 1:
        raise ValueError(f'{name} has ambiguous best-grade target rows')
    return best[0]


def _named_mapping(resolver, symbols, name, source_offsets, target_offsets,
                   source_calls, target_calls):
    source = _source_member(resolver, symbols, name)
    target, donor = _target_named_member(resolver, source, name)
    source_address, target_address = source['key']['address'], target['key']['address']
    for offset in source_offsets:
        if source_calls.get(offset) != source_address:
            raise ValueError(f'Source handler does not call mapped {name} at +{offset:#x}')
    for offset in target_offsets:
        if target_calls.get(offset) != target_address:
            raise ValueError(f'Target handler does not call mapped {name} at +{offset:#x}')
    return dict(name=name, grade=donor['grade'],
                source=resolver.pin(source), target=resolver.pin(target),
                source_call_offsets=list(source_offsets),
                target_call_offsets=list(target_offsets))


def _complete_body(resolver, member, expected_size, expected_hash, description):
    key = member['key']
    ranges = tuple(tuple(map(int, span)) for span in resolver.features(member)['ranges'])
    if ranges != ((key['address'], key['address'] + expected_size),):
        raise ValueError(description + ' is not one complete contiguous function extent')
    view = resolver.view(member)
    raw = view.read(key['address'], expected_size)
    if _digest(raw) != expected_hash:
        raise ValueError(description + ' full-body SHA-256 differs from the reviewed body')
    instructions = view.instructions(key['address'], expected_size)
    if len(instructions) != expected_size // 4 or any(
            ins.address != key['address'] + 4 * index or ins.size != 4
            for index, ins in enumerate(instructions)):
        raise ValueError(description + ' does not decode as a complete A32 body')
    return dict(address=key['address'], unit=key['unit'], size=expected_size,
                code_words=len(instructions), ranges=[list(span) for span in ranges],
                sha256=expected_hash), {ins.address - key['address']: ins for ins in instructions}


def _expect_instruction(code, offset, mnemonic, op_str, description):
    instruction = code.get(offset)
    if instruction is None or (instruction.mnemonic, instruction.op_str) != (mnemonic, op_str):
        actual = 'missing' if instruction is None else instruction.mnemonic + ' ' + instruction.op_str
        raise ValueError(f'{description} differs at +{offset:#x}: {actual}')
    return instruction


def _check_handler_semantics(code, entry, firmware, call_map):
    description = 'Start-through handler'
    for call_offset, destination, source, size in COPY_BLOCKS:
        if call_map.get(call_offset) is None:
            raise ValueError(description + ' lacks a payload-block copy call')
        if destination == 0:
            _expect_instruction(code, call_offset - 0x0c, 'mov', 'r0, r4', description)
            _expect_instruction(code, call_offset - 0x08, 'mov', 'r1, r5', description)
        else:
            _expect_instruction(code, call_offset - 0x0c, 'add',
                                f'r0, r4, #{destination:#x}', description)
            _expect_instruction(code, call_offset - 0x08, 'add',
                                f'r1, r5, #{source:#x}', description)
        _expect_instruction(code, call_offset - 0x04, 'mov',
                            f'r2, #{size:#x}', description)

    zero_offset = PANEL_ZERO_OFFSETS[firmware]
    _expect_instruction(code, zero_offset, 'mov', 'r2, #0', description)
    for offset in range(zero_offset + 4, PANEL_WINDOWS[firmware]['compare_zero'], 4):
        instruction = code[offset]
        _, written = instruction.regs_access()
        if any(instruction.reg_name(register) == 'r2' for register in written):
            raise ValueError(description + ' changes the checked zero panel operand before selection')

    panel = PANEL_WINDOWS[firmware]
    _expect_instruction(code, panel['panel'], 'ldr', 'r3, [r3, #0x128]', description)
    _expect_instruction(code, panel['compare_zero'], 'cmp', 'r3, r2', description)
    _expect_instruction(code, panel['compare_three'], 'cmpne', 'r3, #3', description)
    branch = _expect_instruction(code, panel['branch'], 'bne',
                                 f'#{entry + panel["running"]:#x}', description)
    if len(branch.operands) != 1 or branch.operands[0].imm != entry + panel['running']:
        raise ValueError(description + ' output-panel branch target is not the running path')
    _expect_instruction(code, panel['callback_arg'], 'mov', 'r0, r2', description)
    _expect_instruction(code, panel['callback'], 'blx', 'r3', description)
    _expect_instruction(code, panel['return_'], 'pop', '{r3, r4, r5, r6, fp, pc}', description)
    _expect_instruction(code, panel['state_value'], 'mov', 'r2, #3', description)
    _expect_instruction(code, panel['state_store'], 'str',
                        'r2, [r3, #0x1c]', description)

    first, second = REGISTRATION_OFFSETS[firmware]
    _expect_instruction(code, first - 0x14, 'mov', 'r0, #0', description)
    _expect_instruction(code, second - 0x14, 'mov', 'r0, #1', description)
    if call_map.get(first) is None or call_map.get(second) is None:
        raise ValueError(description + ' lacks both group callback registrations')


def _check_sender_semantics(code, entry, call_map):
    description = 'Through-start sender'
    checks = (
        (0x130, 'movw', 'r3, #0x4002'),
        (0x134, 'strh', 'r3, [fp, #-0x30]'),
        (0x140, 'mov', 'r0, #0x30'),
        (0x144, 'strb', 'r0, [fp, #-0x2d]'),
        (0x148, 'mov', 'r3, #0xd4'),
        (0x14c, 'str', 'r3, [fp, #-0x2c]'),
        (0x150, 'sub', 'r3, fp, #0x104'),
        (0x154, 'str', 'r3, [fp, #-0x28]'),
        (0x158, 'sub', 'r1, fp, #0x30'),
    )
    for offset, mnemonic, op_str in checks:
        _expect_instruction(code, offset, mnemonic, op_str, description)
    if 0x15c not in call_map:
        raise ValueError(description + ' does not dispatch the complete message')


def _event_tables(image, firmware):
    tables = {}
    marker = struct.pack('<I', EVENT_CODE)
    for base, original in image.regions:
        data = image.read(base, len(original))
        cursor = 0
        while True:
            event_offset = data.find(marker, cursor)
            if event_offset < 0:
                break
            cursor = event_offset + 4
            offset = event_offset - 28
            if offset < 0 or offset % 4 or offset + EVENT_TABLE_BYTES > len(data):
                continue
            words = struct.unpack_from('<29I', data, offset)
            event_codes = tuple(words[3 + 2 * index] for index in range(EVENT_COUNT))
            if words[1:3] != (EVENT_COUNT, 0) or event_codes != tuple(
                    range(0x4000, 0x4000 + EVENT_COUNT)):
                continue
            owner = words[0]
            handlers = tuple(words[4 + 2 * index] for index in range(EVENT_COUNT))
            if not owner or owner % 4 or any(not handler or handler % 4 for handler in handlers):
                continue
            address = base + offset
            raw = data[offset:offset + EVENT_TABLE_BYTES]
            tables[address] = dict(address=address, owner=owner, count=EVENT_COUNT,
                event_code=EVENT_CODE, handler=handlers[2], handlers=list(handlers),
                sha256=_digest(raw))
    if not tables:
        raise ValueError(f'{firmware} contains no complete native 0x4000-0x400c event tables')
    return list(tables.values())


def _sender_proof(resolver, symbols):
    source = _source_member(resolver, symbols, SENDER_SYMBOL)
    sender_hash = SENDER_HASHES[resolver.source.entry['id']]
    source_body, source_code = _complete_body(resolver, source, SENDER_BYTES,
                                              sender_hash, 'Source through-start sender')
    target, donor = _target_named_member(resolver, source, SENDER_SYMBOL)
    target_hash = SENDER_HASHES[resolver.target.entry['id']]
    target_body, target_code = _complete_body(resolver, target, SENDER_BYTES,
                                              target_hash, 'Target through-start sender')
    source_calls = {call['offset']: call['target'] for call in resolver.direct_calls(source)}
    target_calls = {call['offset']: call['target'] for call in resolver.direct_calls(target)}
    _check_sender_semantics(source_code, source['key']['address'], source_calls)
    _check_sender_semantics(target_code, target['key']['address'], target_calls)
    mappings = []
    for name, offsets in SENDER_CALLEE_CALLS.items():
        mappings.append(_named_mapping(resolver, symbols, name, offsets, offsets,
                                       source_calls, target_calls))
    return dict(grade=donor['grade'], source=source_body, target=target_body,
                request=dict(event_code=EVENT_CODE, message_type=0x30,
                             payload_size=0xd4, send_call_offset=0x15c),
                mapped_callees=mappings)


def _handler_proof(resolver, symbols, source, target):
    source_firmware = resolver.source.entry['id']
    target_firmware = resolver.target.entry['id']
    source_body, source_code = _complete_body(resolver, source, BODY_BYTES,
        BODY_HASHES[source_firmware], 'Source through-start handler')
    target_size = 0x35c
    target_body, target_code = _complete_body(resolver, target, target_size,
        BODY_HASHES[target_firmware], 'Target through-start handler')
    source_calls = {call['offset']: call['target'] for call in resolver.direct_calls(source)}
    target_calls = {call['offset']: call['target'] for call in resolver.direct_calls(target)}
    _check_handler_semantics(source_code, source['key']['address'], source_firmware,
                             source_calls)
    _check_handler_semantics(target_code, target['key']['address'], target_firmware,
                             target_calls)
    callees = [dict(name=name, mapping=_named_mapping(resolver, symbols, name,
                  *offsets, source_calls, target_calls))
               for name, offsets in HANDLER_CALLEE_CALLS.items()]
    return dict(source=source_body, target=target_body,
                source_direct_call_count=len(source_calls),
                target_direct_call_count=len(target_calls), callees=callees,
                payload_copies=[dict(source_offset=src, destination_offset=dst,
                    size=size, call_offset=call) for call, dst, src, size in COPY_BLOCKS],
                output_panel=dict(field_offset=0x128, completed_values=[0, 3],
                    callback_result=0, running_state=3,
                    source_branch_offset=PANEL_WINDOWS[source_firmware]['branch'],
                    target_branch_offset=PANEL_WINDOWS[target_firmware]['branch']),
                callback_groups=[0, 1])


def resolve(resolver, name, reference, address):
    """Return one weak semantic binding, refusing incomplete or ambiguous evidence."""
    if name != SYMBOL:
        raise ValueError('Operation-through locator only accepts ' + SYMBOL)
    symbols = symbol_resolution.reference_symbols()
    expected_address = symbols.get(SYMBOL)
    if (expected_address is None or address != expected_address
            or reference['key']['firmware'] != resolver.source.entry['id']
            or reference['key']['unit'] != 'main'
            or reference['key']['address'] != expected_address):
        raise ValueError('Canonical source identity is required for ' + SYMBOL)
    target_firmware = resolver.target.entry['id']
    if target_firmware not in ('xe2-411', 'xe2s-111'):
        raise ValueError('No checked native through-start contract for ' + target_firmware)

    source = _source_member(resolver, symbols, SYMBOL)
    if source['id'] != reference['id']:
        raise ValueError('Passed source reference is not the canonical indexed handler')
    sender = _sender_proof(resolver, symbols)
    source_body, _ = _complete_body(resolver, source, BODY_BYTES,
        BODY_HASHES[resolver.source.entry['id']], 'Source through-start handler')
    source_tables = _event_tables(resolver.source, resolver.source.entry['id'])
    source_slots = [row for row in source_tables if row['handler'] == expected_address]
    if len(source_slots) != 2 or tuple(sorted(row['sha256'] for row in source_slots)) != \
            tuple(sorted(TABLE_HASHES[resolver.source.entry['id']])):
        raise ValueError('Source 0x4002 event-table role is missing or ambiguous')

    tables = _event_tables(resolver.target, target_firmware)
    selected = []
    rejected = []
    for candidate_address in sorted({row['handler'] for row in tables}):
        members = resolver.index.find(firmware=target_firmware, unit='main',
                                      address=candidate_address)
        if len(members) != 1:
            rejected.append(dict(address=candidate_address,
                                 reason='no unique indexed complete function'))
            continue
        try:
            proof = _handler_proof(resolver, symbols, source, members[0])
        except (ValueError, KeyError, IndexError) as error:
            rejected.append(dict(address=candidate_address, reason=str(error)))
            continue
        selected.append((members[0], proof))
    if len(selected) != 1:
        if not selected:
            reasons = '; '.join(f'{row["address"]:#x}: {row["reason"]}'
                                for row in rejected)
            raise ValueError('Native 0x4002 tables select no complete through-start handler'
                             + (f' ({reasons})' if reasons else ''))
        raise ValueError(f'Native 0x4002 table selects {len(selected)} complete through-start handlers')
    target, handler = selected[0]
    target_address = target['key']['address']
    target_slots = [row for row in tables if row['handler'] == target_address]
    if len(target_slots) != 2 or tuple(sorted(row['sha256'] for row in target_slots)) != \
            tuple(sorted(TABLE_HASHES[target_firmware])):
        raise ValueError('Target 0x4002 event-table role is missing or ambiguous')

    resolver.target.diagnostics.append(dict(locator='operation_through.event_4002',
        symbol=name, source_body=source_body, handler=handler, sender=sender,
        source_tables=source_slots, target_tables=target_slots,
        rejected_event_candidates=rejected,
        interpretation=('weak semantic binding: the complete native 0x4002 handler is selected '
                        'by both checked event tables and receives the independently checked '
                        '0x4002/0xd4 through-start request; target state layout is not claimed')))
    return dict(unit='main', address=target_address, reference_address=address,
                kind='function', grade='weak')
