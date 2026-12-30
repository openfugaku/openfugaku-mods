"""Checked object, palette, halfword, and VGL object-operation layouts.

The locator binds each layout to named complete routines and their checked
cross-firmware family members. Table fields are confirmed by independent
consumers; this is a static ABI contract, not a renderer-hook contract.
"""
from hashlib import sha256

from .corpus import Corpus
from .instruction_contract import matched_routine
from . import ui_overlay
from .menu_theme import path as theme_path, pool as menu_pool, source_symbols


SOURCE = 'x70-110'
TARGETS = {'xe2-411', 'xe2s-111', 'x30-103', 'x100t-111', 'xt1-552', 'xt10-131'}
# The stock UI overlay (X70 ov48 code) is a separately registered bank on the
# targets (ui_overlay.UNITS).
UI_OVERLAY = 'ui-overlay'
# Stock object-pool banks per body; the pool locator must reproduce each.
EXPECTED_BANKS = {SOURCE: 20, 'xe2-411': 20, 'xe2s-111': 20, 'x30-103': 20, 'x100t-111': 20,
                  'xt1-552': 19, 'xt10-131': 20}
OBJECT_LIST_BYTES = 20 * 8
RESOURCE_OBJECT_BYTES = 0xd4
HALFWORD_STATE_BYTES = 0x12
OPS_TABLE_BYTES = 42 * 4
# Native fields whose offsets differ by body. X-T1 5.52's display-update state
# is 0x5a4 bytes longer before its request fields, and its 0x4c-byte palette
# has no resource-reuse switch: its ov48b_create_resource reuses unconditionally.
X70_LAYOUT = dict(update_busy=0x4be0, update_queued=0x4bec,
                  palette_bytes=0x48, palette_reuse_disabled=0x44)
LAYOUTS = {'xt1-552': dict(update_busy=0x5184, update_queued=0x5190,
                           palette_bytes=0x4c, palette_reuse_disabled=None)}
# The resource-object clear waits on the update state's busy word (movw r2).
CLEAR_BUSY_FIELD = 0x18


def layout(firmware_id):
    return LAYOUTS.get(firmware_id, X70_LAYOUT)


def _pin(view, entry):
    ranges = tuple(view.function_ranges(entry))
    if (not ranges or ranges[0][0] != entry
            or any(lo >= hi for lo, hi in ranges)
            or any(left[1] > right[0] for left, right in zip(ranges, ranges[1:]))):
        raise ValueError('Function does not have a complete ordered body')
    raw = b''.join(view.read(lo, hi - lo) for lo, hi in ranges)
    return dict(address=entry, unit=view.unit, ranges=[list(row) for row in ranges],
                size=len(raw), sha256=sha256(raw).hexdigest())


def _pair(source, target, name, *, unit):
    source_rows = source.families.find(name, firmware=SOURCE, unit='main')
    if len(source_rows) != 1:
        raise ValueError('Source function is not uniquely indexed: ' + name)
    donor = source_rows[0]
    if target.entry['id'] == SOURCE and source.entry['id'] == SOURCE:
        # The source image presents overlay-resident APIs in the main corpus
        # unit. For a source-only contract, compare each body with itself in
        # that checked source unit; no target overlay index is needed.
        peers = [row for row in source.families.members(
            donor['family'], firmware=SOURCE)
                 if row['key'].get('unit') == donor['key'].get('unit')]
        target_unit = donor['key'].get('unit')
    else:
        target_unit = ui_overlay.unit(target.entry['id']) if unit == UI_OVERLAY else unit
        peers = [row for row in source.families.members(donor['family'],
                  firmware=target.entry['id']) if row['key'].get('unit') == target_unit]
    if len(peers) != 1:
        raise ValueError('Function has no unique target family member: ' + name)
    source_entry = donor['key']['address']
    target_entry = peers[0]['key']['address']
    target_view = target.in_unit(target_unit)
    source_pin = _pin(source, source_entry)
    target_pin = _pin(target_view, target_entry)
    return source_entry, target_entry, target_view, dict(
        family=donor['family'], source=source_pin, target=target_pin)


def _ins(view, entry):
    return [ins for lo, hi in view.function_ranges(entry)
            for ins in view.instructions(lo, hi - lo)]


def _reg(ins, operand=0):
    if len(ins.operands) <= operand or ins.operands[operand].type != 1:
        return None
    return ins.reg_name(ins.operands[operand].reg)


def _imm(ins, operand=1):
    if len(ins.operands) <= operand or ins.operands[operand].type != 2:
        return None
    return ins.operands[operand].imm


def _memory(ins, mnemonic, base, offset, *, index=None, shift=None):
    if (ins.mnemonic != mnemonic or len(ins.operands) != 2
            or ins.operands[1].type != 3):
        return False
    mem = ins.operands[1].mem
    return (ins.reg_name(mem.base) == base and mem.disp == offset
            and (ins.reg_name(mem.index) if mem.index else None) == index
            and (ins.operands[1].shift.value if mem.index else 0) == (shift or 0))


def _pair_value(view, entry, offset, register, description):
    code = view.instructions(entry + offset, 8)
    if (len(code) != 2 or code[0].mnemonic != 'movw' or code[1].mnemonic != 'movt'
            or _reg(code[0]) != register or _reg(code[1]) != register
            or _imm(code[0]) is None or _imm(code[1]) is None):
        raise ValueError(description + ' pointer construction differs')
    return _imm(code[0]) | (_imm(code[1]) << 16), [ins.address for ins in code]


def _require_body_match(source, target_view, source_entry, target_entry, label,
                        scalar_fields=None):
    size = _pin(source, source_entry)['size']
    found, _ = matched_routine(target_view, target_view.regions, source_entry, size,
                               scalar_fields=scalar_fields)
    if found != target_entry:
        raise ValueError(label + ' complete instruction contract differs')


def _require_body_match_at(source, target_view, source_entry, target_entry, label,
                           scalar_fields=None, masked_words=()):
    size = _pin(source, source_entry)['size']
    ranges = tuple(target_view.function_ranges(target_entry))
    if len(ranges) != 1 or ranges[0] != (target_entry, target_entry + size):
        raise ValueError(label + ' complete body range differs')
    found, _ = matched_routine(
        target_view, [(target_entry, target_view.read(target_entry, size))],
        source_entry, size, scalar_fields=scalar_fields, masked_words=masked_words)
    if found != target_entry:
        raise ValueError(label + ' complete instruction contract differs')


def _require_family_call_contract(source, target_view, source_entry,
                                  target_entry, label):
    source_calls = [ins for ins in _ins(source, source_entry)
                    if ins.mnemonic == 'bl' and ins.operands
                    and ins.operands[0].type == 2]
    target_calls = [ins for ins in _ins(target_view, target_entry)
                    if ins.mnemonic == 'bl' and ins.operands
                    and ins.operands[0].type == 2]
    if len(source_calls) != len(target_calls):
        raise ValueError(label + ' direct-call sequence differs')
    contract = []
    for source_call, target_call in zip(source_calls, target_calls):
        source_callee = source_call.operands[0].imm
        target_callee = target_call.operands[0].imm
        donors = source.families.find(firmware=source.entry['id'],
                                      unit=source.unit, address=source_callee)
        if len(donors) != 1:
            raise ValueError(label + ' direct callee has no unique source family')
        peers = source.families.members(donors[0]['family'],
                                        firmware=target_view.entry['id'])
        matches = [peer for peer in peers
                   if peer['key']['address'] == target_callee
                   and peer['key']['unit'] in (target_view.unit, 'main')]
        if len(matches) != 1:
            raise ValueError(label + ' direct callee family differs')
        contract.append(dict(source_site=source_call.address,
                             target_site=target_call.address,
                             family=donors[0]['family'],
                             source_callee=source_callee,
                             target_callee=target_callee,
                             target_unit=matches[0]['key']['unit']))
    return contract


def _list_contract(source, target, proofs):
    reset_src, reset, reset_view, reset_proof = _pair(
        source, target, 'ov48b_reset_object_banks', unit=UI_OVERLAY)
    _, append, append_view, append_proof = _pair(
        source, target, 'ov48b_append_object', unit=UI_OVERLAY)
    _require_body_match(source, reset_view, reset_src, reset,
                        'Object-bank reset')

    list_base, reset_sites = _pair_value(reset_view, reset, 0x18, 'r5',
                                          'Object-list reset root')
    append_root, append_sites = _pair_value(append_view, append, 0x08, 'r3',
                                             'Object-list append root')
    append_second, second_sites = _pair_value(append_view, append, 0x34, 'r3',
                                               'Object-list tail root')
    reset_code, append_code = _ins(reset_view, reset), _ins(append_view, append)
    if list_base != append_root or list_base != append_second:
        raise ValueError('Reset and append resolve different object-list roots')
    if not 0 < list_base < 0x20000000 or list_base & 3:
        raise ValueError('Object-list table is not an aligned mapped RAM root')

    # Reset stores both list pointers at indexes scaled by eight. Append uses
    # head at +0, tail at +4, and the resource object's next link at +0.
    reset_head = [ins for ins in reset_code if _memory(
        ins, 'str', 'r5', 0, index='r0', shift=3)]
    reset_tail = [ins for ins in reset_code if _memory(ins, 'str', 'r3', 4)]
    append_tail_read = [ins for ins in append_code if _memory(ins, 'ldr', 'r3', 4)]
    append_head = [ins for ins in append_code if _memory(
        ins, 'streq', 'r3', 0, index='r0', shift=3) and _reg(ins) == 'r1']
    append_link = [ins for ins in append_code
                   if _memory(ins, 'strne', 'r3', 0) and _reg(ins) == 'r1']
    append_next = [ins for ins in append_code
                   if _memory(ins, 'str', 'r1', 0) and _reg(ins) == 'r3']
    append_tail = [ins for ins in append_code
                   if _memory(ins, 'str', 'r0', 4) and _reg(ins) == 'r1']
    if not all((reset_head, reset_tail, append_tail_read, append_head,
                append_link, append_next, append_tail)):
        raise ValueError('Object-list head/tail or resource next links differ')
    pool = menu_pool(target)
    if (pool.get('BANKS') != EXPECTED_BANKS[target.entry['id']]
            or pool.get('OBJECTS_PER_BANK') != 128
            or pool.get('BANK_BYTES') != 0x6a00):
        raise ValueError('Object pool does not independently establish its banks')
    table_proof = dict(address=list_base, size=OBJECT_LIST_BYTES,
                       image_backed=False,
                       note='Target RAM contents are not part of the stock image; root and stride are proved by consumers')

    proofs['ov48b_reset_object_banks'] = reset_proof
    proofs['ov48b_append_object'] = append_proof
    return dict(base=list_base, entries=pool['BANKS'], stride=8, head_offset=0, tail_offset=4,
                table=table_proof,
                object_pool=dict(banks=pool['BANKS'], objects_per_bank=pool['OBJECTS_PER_BANK'],
                                 bank_bytes=pool['BANK_BYTES'], object_stride=0xd4),
                sites=dict(reset_root=reset_sites, append_root=append_sites,
                           append_tail_root=second_sites,
                           reset_head=[reset_head[0].address],
                           reset_tail=[reset_tail[0].address],
                           append_head=[append_head[0].address],
                           append_tail_read=[append_tail_read[0].address],
                           object_next=[append_next[0].address],
                           tail_link=[append_link[0].address],
                           append_tail=[append_tail[0].address]))


def _resource_object_contract(source, target, proofs):
    clear_src, clear, clear_view, clear_proof = _pair(
        source, target, 'ov48b_clear_resource_object', unit=UI_OVERLAY)
    _, create, create_view, create_proof = _pair(
        source, target, 'ov48b_create_object_handle', unit=UI_OVERLAY)
    _require_body_match(source, clear_view, clear_src, clear,
                        'Resource-object clear',
                        {CLEAR_BUSY_FIELD: ('movw', 'r2', {layout(target.entry['id'])['update_busy']})})
    clear_code, create_code = _ins(clear_view, clear), _ins(create_view, create)
    if not any(ins.mnemonic == 'subs' and _reg(ins) == 'r7'
               and _reg(ins, 1) == 'r0' for ins in clear_code):
        raise ValueError('Resource clear does not retain the object argument')
    if (not any(_memory(ins, 'ldr', 'r7', 0x14) for ins in clear_code)
            or not any(_memory(ins, 'ldr', 'r7', 4) for ins in clear_code)):
        raise ValueError('Resource clear kind/handle offsets differ')
    if not any(ins.mnemonic == 'mov' and _reg(ins) == 'r2' and _imm(ins) == RESOURCE_OBJECT_BYTES
               for ins in clear_code):
        raise ValueError('Resource clear size is not 0xd4 bytes')
    if not any(ins.mnemonic == 'subs' and _reg(ins) == 'r4'
               and _reg(ins, 1) == 'r0' for ins in create_code):
        raise ValueError('Handle creation does not retain the object argument')
    if (not any(_memory(ins, 'ldr', 'r4', 0x14) for ins in create_code)
            or not any(_memory(ins, 'ldrb', 'r4', 0x56) for ins in create_code)
            or not any(_memory(ins, 'str', 'r4', 4) and _reg(ins) == 'r0'
                       for ins in create_code)):
        raise ValueError('Resource kind/bank/handle offsets differ')
    proofs['ov48b_clear_resource_object'] = clear_proof
    proofs['ov48b_create_object_handle'] = create_proof
    return dict(size=RESOURCE_OBJECT_BYTES,
                fields=dict(next=0, handle=4, kind=0x14, bank=0x56),
                sites=dict(clear_kind=[i.address for i in clear_code
                                       if _memory(i, 'ldr', 'r7', 0x14)],
                           clear_handle=[i.address for i in clear_code
                                         if _memory(i, 'ldr', 'r7', 4)],
                           create_kind=[i.address for i in create_code
                                        if _memory(i, 'ldr', 'r4', 0x14)],
                           create_bank=[i.address for i in create_code
                                        if _memory(i, 'ldrb', 'r4', 0x56)],
                           create_handle=[i.address for i in create_code
                                          if _memory(i, 'str', 'r4', 4)]))


def _palette_contract(source, target, proofs):
    palette_bytes = layout(target.entry['id'])['palette_bytes']
    reuse_offset = layout(target.entry['id'])['palette_reuse_disabled']
    _, save, save_view, save_proof = _pair(
        source, target, 'ov48b_save_palette', unit=UI_OVERLAY)
    _, restore, restore_view, restore_proof = _pair(
        source, target, 'ov48b_restore_palette', unit=UI_OVERLAY)
    _, coord, coord_view, coord_proof = _pair(
        source, target, 'ov48b_palette_coordinates', unit=UI_OVERLAY)
    _, create, create_view, create_proof = _pair(
        source, target, 'ov48b_create_resource', unit=UI_OVERLAY)
    coord_code = _ins(coord_view, coord)
    saved_base, save_dest_sites = _pair_value(save_view, save, 0x08, 'r0',
                                               'Saved-palette destination')
    palette_base, save_src_sites = _pair_value(save_view, save, 0x10, 'r1',
                                                'Live-palette source')
    restore_live, restore_live_sites = _pair_value(restore_view, restore, 0x08, 'r0',
                                                    'Restore-palette destination')
    restore_saved, restore_saved_sites = _pair_value(restore_view, restore, 0x10, 'r1',
                                                      'Restore-palette source')
    coord_base, coord_sites = _pair_value(coord_view, coord, 0x08, 'r3',
                                           'Palette-coordinate root')
    if (palette_base != restore_live or saved_base != restore_saved
            or palette_base != coord_base or palette_base == saved_base):
        raise ValueError('Palette save, restore, and coordinate roots disagree')
    # The copy arguments are checked at the stock call, not inferred from names.
    copy_rows = [(pc, callee, args) for pc, callee, args
                 in save_view.call_arguments(
                     save, sum(hi - lo for lo, hi in save_view.function_ranges(save)))]
    helper_source = source.families.find('app_copy_bytes', firmware=SOURCE, unit='main')
    if len(helper_source) != 1:
        raise ValueError('Palette copy helper is not uniquely indexed')
    helper_peers = [row for row in source.families.members(helper_source[0]['family'],
                     firmware=target.entry['id']) if row['key'].get('unit') == 'main']
    if len(helper_peers) != 1:
        raise ValueError('Palette copy helper has no unique target member')
    helper = helper_peers[0]['key']['address']
    copy_calls = [(pc, args) for pc, callee, args in copy_rows if callee == helper]
    if (len(copy_calls) != 1 or copy_calls[0][1].get('r0') != saved_base
            or copy_calls[0][1].get('r1') != palette_base
            or copy_calls[0][1].get('r2') != palette_bytes):
        raise ValueError(f'Palette save is not a checked {palette_bytes:#x}-byte stock copy')
    restore_calls = [(pc, callee, args) for pc, callee, args
                     in restore_view.call_arguments(
                         restore, sum(hi - lo for lo, hi in restore_view.function_ranges(restore)))
                     if callee == helper]
    if (len(restore_calls) != 1 or restore_calls[0][2].get('r0') != palette_base
            or restore_calls[0][2].get('r1') != saved_base
            or restore_calls[0][2].get('r2') != palette_bytes):
        raise ValueError(f'Palette restore is not a checked reverse {palette_bytes:#x}-byte copy')
    if not any(_memory(ins, 'ldrh', 'r3', 0) for ins in coord_code) or not any(
            _memory(ins, 'ldrh', 'r3', 2) for ins in coord_code):
        raise ValueError('Palette coordinates are not read from offsets zero and two')

    # Resource creation's only word loads from the live palette are X70's two
    # reuse-switch tests. A body without the switch must load no palette word.
    word_reads = []
    for lo, hi in create_view.function_ranges(create):
        for ins, before, _ in create_view.dataflow(lo, hi - lo):
            if (ins.mnemonic == 'ldr' and len(ins.operands) == 2
                    and ins.operands[1].type == 3):
                mem = ins.operands[1].mem
                base = before.get(ins.reg_name(mem.base))
                if base and base[0] == palette_base:
                    word_reads.append((ins.address, mem.disp))
    reuse_sites = [address for address, offset in word_reads if offset == reuse_offset]
    if reuse_offset is None:
        if word_reads:
            raise ValueError('Resource creation reads a palette word on a body without a reuse switch')
    elif len(reuse_sites) < 2:
        raise ValueError(f'Resource creation does not independently read palette reuse at +{reuse_offset:#x}')
    proofs['ov48b_save_palette'] = save_proof
    proofs['ov48b_restore_palette'] = restore_proof
    proofs['ov48b_palette_coordinates'] = coord_proof
    proofs['ov48b_create_resource'] = create_proof
    return dict(base=palette_base, size=palette_bytes, reuse_disabled_offset=reuse_offset,
                saved_base=saved_base,
                table=dict(address=palette_base, size=palette_bytes,
                           image_backed=False,
                           note='Target RAM contents are not part of the stock image; extent is proved by stock copy calls'),
                sites=dict(save_destination=save_dest_sites, save_source=save_src_sites,
                           restore_destination=restore_live_sites,
                           restore_source=restore_saved_sites,
                           coordinates=coord_sites, copy=[copy_calls[0][0]],
                           reuse_disabled=reuse_sites))


# ov48b_queue_dynamic_text is located by its complete X70 body. Only its root
# pairs (movw/movt, including the conditional pair at +0x2c4) and its three
# palette-field loads may differ: X-T1 5.52's palette fields past +0x12 sit four
# bytes later, and the family index pairs a different X-T1 function with it.
DYNAMIC_TEXT_VARIABLE_WORDS = (0x13c, 0x178, 0x1a8, 0x2c4, 0x2c8)


def _dynamic_text(source, target):
    donor, = source.families.find('ov48b_queue_dynamic_text', firmware=SOURCE, unit='main')
    source_entry = donor['key']['address']
    (lo, hi), = source.function_ranges(source_entry)
    view = (source if target.entry['id'] == SOURCE
            else target.in_unit(ui_overlay.unit(target.entry['id'])))
    entry, _ = matched_routine(view, view.regions, source_entry, hi - lo,
                               masked_words=DYNAMIC_TEXT_VARIABLE_WORDS)
    return view, entry, dict(family=None, witness='complete body; root pairs and palette-field loads masked',
                             source=_pin(source, source_entry), target=_pin(view, entry))


def _halfword_contract(source, target, proofs):
    setters = {}
    setter_sites = {}
    base0 = None
    located = {}
    unpaired = []
    for index in range(8):
        name = f'ov48b_set_halfword_{index}'
        try:
            located[index] = _pair(source, target, name, unit=UI_OVERLAY)
        except ValueError:
            if target.entry['id'] == SOURCE:
                raise
            unpaired.append(index)
    for index in sorted(located):
        _, setter, setter_view, setter_proof = located[index]
        base, _ = _pair_value(setter_view, setter, 0x08, 'r3', f'Halfword element {index}')
        if base0 is None:
            base0 = base
        elif base != base0:
            raise ValueError('Halfword setters resolve different roots')
    if base0 is None:
        raise ValueError('No halfword setter has a target family member')
    # A setter the family index leaves unpaired (X30 elements 0 and 1) is the
    # one complete source body in the UI overlay whose root is the paired
    # setters' root; only the movw/movt immediates may differ.
    for index in unpaired:
        name = f'ov48b_set_halfword_{index}'
        donor, = source.families.find(name, firmware=SOURCE, unit='main')
        source_entry = donor['key']['address']
        (lo, hi), = source.function_ranges(source_entry)
        view = target.in_unit(ui_overlay.unit(target.entry['id']))
        setter, _ = matched_routine(view, view.regions, source_entry, hi - lo,
            scalar_fields={0x08: ('movw', 'r3', {base0 & 0xffff}),
                           0x0c: ('movt', 'r3', {base0 >> 16})})
        located[index] = (source_entry, setter, view,
                          dict(family=None, witness='root-bound complete body',
                               source=_pin(source, source_entry), target=_pin(view, setter)))
    for index in range(8):
        name = f'ov48b_set_halfword_{index}'
        _, setter, setter_view, setter_proof = located[index]
        base, sites = _pair_value(setter_view, setter, 0x08, 'r3',
                                  f'Halfword element {index}')
        if base != base0:
            raise ValueError('Halfword setters resolve different roots')
        code = _ins(setter_view, setter)
        stores = [ins for ins in code if _memory(ins, 'strh', 'r3', index * 2)
                  and _reg(ins) == 'r0']
        if len(stores) != 1:
            raise ValueError(f'Halfword setter {index} does not store one input halfword')
        proofs[name] = setter_proof
        setters[str(index)] = stores[0].address
        setter_sites[str(index)] = sites
    _, get7, get7_view, get7_proof = _pair(
        source, target, 'ov48b_halfword7', unit=UI_OVERLAY)
    text_view, text, text_proof = _dynamic_text(source, target)
    base_get, get_sites = _pair_value(get7_view, get7, 0x08, 'r3', 'Halfword getter root')
    if base0 != base_get:
        raise ValueError('Halfword accessors resolve different roots')
    get7_code = _ins(get7_view, get7)
    if not any(_memory(ins, 'ldrsh', 'r3', 0xe) and _reg(ins) == 'r0'
               for ins in get7_code):
        raise ValueError('Halfword getter does not sign-read element seven')
    flag_sites = []
    for lo, hi in text_view.function_ranges(text):
        for ins, before, _ in text_view.dataflow(lo, hi - lo):
            if (ins.mnemonic == 'ldrb' and len(ins.operands) == 2
                    and ins.operands[1].type == 3):
                mem = ins.operands[1].mem
                base = before.get(ins.reg_name(mem.base))
                if base and base[0] == base0 + 0x10 and mem.disp == 0:
                    flag_sites.append(ins.address)
    if len(flag_sites) != 1:
        raise ValueError('Wide-text byte is not independently read at halfword root +0x10')
    proofs['ov48b_halfword7'] = get7_proof
    proofs['ov48b_queue_dynamic_text'] = text_proof
    return dict(base=base0, size=HALFWORD_STATE_BYTES, values_count=8,
                value_width=2, wide_text_units_offset=0x10,
                alignment=2,
                table=dict(address=base0, size=HALFWORD_STATE_BYTES,
                           image_backed=False,
                           note='Target RAM contents are not part of the stock image; extent is proved by stock accessors'),
                sites=dict(setters=setters, setter_roots=setter_sites, get_seven=get_sites,
                           wide_text_units=flag_sites))


def _method_body(source, target_view, source_symbols, target_address, name):
    source_address = source_symbols.get(name)
    if source_address is None:
        raise ValueError('VGL method lacks a source symbol: ' + name)
    source_pin = _pin(source, source_address)
    raw = b''.join(source.read(lo, hi - lo)
                   for lo, hi in source.function_ranges(source_address))
    if target_view.read(target_address, len(raw)) != raw:
        raise ValueError('VGL method table entry does not identify ' + name)
    decoded = target_view.instructions(target_address, len(raw))
    if len(decoded) * 4 != len(raw):
        raise ValueError('VGL method body is not completely decoded: ' + name)
    return dict(source=source_pin,
                target=dict(address=target_address, unit=target_view.unit,
                            size=len(raw), sha256=sha256(raw).hexdigest()))


def _vglib_contract(source, target, proofs):
    init_src, init, init_view, init_proof = _pair(
        source, target, 'vglib_object_initialize', unit='main')
    api_src, api, api_view, api_proof = _pair(
        source, target, 'vglib_object_set_visible_api', unit='main')
    _require_body_match(source, init_view, init_src, init,
                        'VGL object initializer')
    _require_body_match(source, api_view, api_src, api,
                        'VGL visibility API')
    table, table_sites = _pair_value(init_view, init, 0x94, 'r3',
                                      'VGL operation-table root')
    init_code, api_code = _ins(init_view, init), _ins(api_view, api)
    if (not any(_memory(ins, 'str', 'r4', 0xc0) for ins in init_code)
            or not any(_memory(ins, 'ldr', 'r0', 0xc0) for ins in api_code)
            or not any(_memory(ins, 'ldr', 'r3', 0) for ins in api_code)
            or not any(ins.mnemonic == 'blx' and _reg(ins) == 'r3' for ins in api_code)):
        raise ValueError('VGL operation pointer at object +0xc0 is not consumed as a slot-zero call')
    if table & 3 or not 0 < table < 0x20000000:
        raise ValueError('VGL operation table is not aligned mapped data')
    symbols = source_symbols()
    source_table = symbols.get('vglib_object_operations')
    if source_table is None:
        raise ValueError('Source VGL operation table lacks a named root')
    source_table_bytes = source.read(source_table, OPS_TABLE_BYTES)
    target_table_bytes = target.in_unit('main').read(table, OPS_TABLE_BYTES)
    source_slots = source.pointers(source_table, 42)
    target_slots = target.in_unit('main').pointers(table, 42)
    visible = symbols.get('vglib_object_set_visible')
    default_draw = symbols.get('vglib_object_default_draw')
    if (visible is None or default_draw is None
            or source_slots[0] != visible or source_slots[40] != default_draw):
        raise ValueError('Source VGL operation-table method order differs')
    visible_proof = _method_body(source, target.in_unit('main'), symbols,
                                 target_slots[0], 'vglib_object_set_visible')
    draw_proof = _method_body(source, target.in_unit('main'), symbols,
                              target_slots[40], 'vglib_object_default_draw')
    # The complete source initializer stores the named table address; its
    # target family member stores the target pointer resolved above.
    source_table_from_init, _ = _pair_value(source, init_src, 0x94, 'r3',
                                             'Source VGL operation-table root')
    if source_table_from_init != source_table:
        raise ValueError('Source initializer and operation table disagree')
    proofs['vglib_object_initialize'] = init_proof
    proofs['vglib_object_set_visible_api'] = api_proof
    return dict(object_operations_offset=0xc0,
                table=dict(address=table, size=OPS_TABLE_BYTES,
                           sha256=sha256(target_table_bytes).hexdigest(),
                           source_address=source_table,
                           source_sha256=sha256(source_table_bytes).hexdigest(),
                           slot_count=42),
                methods=dict(set_visible=dict(slot=0, offset=0, **visible_proof),
                             draw=dict(slot=40, offset=0xa0, **draw_proof)),
                sites=dict(initializer_table=table_sites,
                           initializer_store=[ins.address for ins in init_code
                                              if _memory(ins, 'str', 'r4', 0xc0)],
                           api_operations_load=[ins.address for ins in api_code
                                                if _memory(ins, 'ldr', 'r0', 0xc0)],
                           api_slot_zero_load=[ins.address for ins in api_code
                                               if _memory(ins, 'ldr', 'r3', 0)],
                           api_indirect_call=[ins.address for ins in api_code
                                              if ins.mnemonic == 'blx' and _reg(ins) == 'r3']))


def _update_queue_contract(source, target, proofs):
    # menu_theme's checked reset slice binds the state root independently of
    # these queue accesses. The stock request setter and queue consumer then
    # have to use that same root and the same native field offset.
    theme = theme_path(target, 'ov48b_reset_object_banks', 0x1b38324,
                       0x1b383a8, ('ov48b_object_lists', 'ov48b_text_cache',
                                   'ov48b_updates'))
    theme_root = theme['bindings']['ov48b_updates']
    busy = layout(target.entry['id'])['update_busy']
    queued = layout(target.entry['id'])['update_queued']

    setter_src, setter, setter_view, setter_proof = _pair(
        source, target, 'ov48b_request_display_update', unit=UI_OVERLAY)
    consumer_src, consumer, consumer_view, consumer_proof = _pair(
        source, target, 'ov48b_queue_completion', unit=UI_OVERLAY)
    if target.entry['id'] != SOURCE:
        # Only the update-state field offsets may differ. The consumer's
        # completion token (add, add at +0x94) is checked as busy+0x14 below.
        _require_body_match_at(source, setter_view, setter_src, setter,
                               'Display-update queue setter',
                               {0x20: ('movw', 'r2', {queued})})
        _require_body_match_at(source, consumer_view, consumer_src, consumer,
                               'Display-update queue consumer',
                               {0x14: ('movw', 'r2', {busy}), 0x50: ('movw', 'r2', {queued}),
                                0x80: ('movw', 'r3', {busy}), 0xb4: ('movw', 'r3', {queued})},
                               masked_words=(0x94, 0x98))
        token = consumer_view.instructions(consumer + 0x94, 8)
        if (len(token) != 2 or [ins.op_str.split(', ')[:2] for ins in token] != [['r1', 'r4'], ['r1', 'r1']]
                or any(ins.mnemonic != 'add' or _imm(ins, 2) is None for ins in token)
                or _imm(token[0], 2) + _imm(token[1], 2) != busy + 0x14):
            raise ValueError('Display-update completion token is not the busy word + 0x14')
    setter_calls = _require_family_call_contract(
        source, setter_view, setter_src, setter, 'Display-update queue setter')
    consumer_calls = _require_family_call_contract(
        source, consumer_view, consumer_src, consumer,
        'Display-update queue consumer')

    setter_root, setter_root_sites = _pair_value(
        setter_view, setter, 0x14, 'r3', 'Display-update queue setter root')
    consumer_read_root, consumer_read_sites = _pair_value(
        consumer_view, consumer, 0x48, 'r3', 'Display-update queue read root')
    consumer_clear_root, consumer_clear_sites = _pair_value(
        consumer_view, consumer, 0x74, 'r4', 'Display-update queue clear root')
    if not (setter_root == consumer_read_root == consumer_clear_root == theme_root):
        raise ValueError('Display-update queue setter, consumer, and reset roots disagree')

    setter_code = _ins(setter_view, setter)
    consumer_code = _ins(consumer_view, consumer)
    # The setter's success path stores one to root+queued after the native
    # helper returns zero. Its complete body match pins the branch/call context.
    setter_sites = [ins for ins in setter_code
                    if _memory(ins, 'str', 'r3', 0, index='r2')
                    and _reg(ins) == 'r1']
    setter_value = [ins for ins in setter_code
                    if ins.mnemonic == 'mov' and _reg(ins) == 'r1'
                    and _imm(ins) == 1]
    setter_result_check = any(
        ins.mnemonic == 'cmp' and _reg(ins) == 'r0' and _imm(ins) == 0
        for ins in setter_code)
    setter_nonzero_return = any(ins.mnemonic == 'popne'
                                and 'pc' in ins.op_str for ins in setter_code)
    if (len(setter_sites) != 1 or len(setter_value) != 1
            or not setter_result_check or not setter_nonzero_return
            or not any(ins.mnemonic == 'movw' and _reg(ins) == 'r2'
                       and _imm(ins) == queued
                       for ins in setter_code)):
        raise ValueError('Display-update queue setter field/store contract differs')

    # The consumer reads root+queued, branches on zero, and later clears that
    # same field after dispatching the queued completion.
    indexed_reads = []
    indexed_clears = []
    for index, ins in enumerate(consumer_code):
        if ins.mnemonic != 'movw' or _imm(ins) != queued:
            continue
        if _reg(ins) == 'r2' and index + 2 < len(consumer_code):
            load, test = consumer_code[index + 1:index + 3]
            if (_memory(load, 'ldr', 'r3', 0, index='r2')
                    and test.mnemonic == 'cmp' and _reg(test) == 'r3'
                    and _imm(test) == 0):
                indexed_reads.append((ins, load, test))
        if _reg(ins) == 'r3' and index + 1 < len(consumer_code):
            store = consumer_code[index + 1]
            if (_memory(store, 'str', 'r4', 0, index='r3')
                    and _reg(store) == 'r2'):
                indexed_clears.append((ins, store))
    if len(indexed_reads) != 1 or len(indexed_clears) != 1:
        raise ValueError('Display-update queue consumer field/read/clear contract differs')

    proofs['ov48b_request_display_update'] = setter_proof
    proofs['ov48b_queue_completion'] = consumer_proof
    return dict(base=theme_root, queued_offset=queued,
                field_width=4,
                roots=dict(theme_reset=theme_root, setter=setter_root,
                           consumer_read=consumer_read_root,
                           consumer_clear=consumer_clear_root),
                sites=dict(setter_root=setter_root_sites,
                           setter_store=[ins.address for ins in setter_sites],
                           consumer_read_root=consumer_read_sites,
                           consumer_read=[indexed_reads[0][1].address],
                           consumer_zero_test=[indexed_reads[0][2].address],
                           consumer_clear_root=consumer_clear_sites,
                           consumer_clear=[indexed_clears[0][1].address]),
                calls=dict(setter=setter_calls, consumer=consumer_calls),
                proof=dict(theme=theme, setter=setter_proof,
                           consumer=consumer_proof))


def locate(corpus):
    """Return the source/target ABI contract for one XE2-family corpus."""
    target_id = corpus.entry['id']
    if target_id not in TARGETS:
        raise ValueError('Screen-cache object ABI supports only XE2, XE2S and X30')
    source = Corpus(SOURCE, families=corpus.families)
    proofs = {}
    result = dict(firmware=target_id,
                  object_lists=_list_contract(source, corpus, proofs),
                  resource_object=_resource_object_contract(source, corpus, proofs),
                  palette=_palette_contract(source, corpus, proofs),
                  halfwords=_halfword_contract(source, corpus, proofs),
                  vglib=_vglib_contract(source, corpus, proofs),
                  update_queue=_update_queue_contract(source, corpus, proofs),
                  proofs=proofs,
                  limits='Static source/target object and method-table ABI; no renderer-hook or execution contract.')
    corpus.diagnostics.append(dict(locator='screen_cache_objects', value=result))
    return result


def locate_source():
    """Return the X70-side object ABI without opening an EXR II corpus."""
    source = Corpus(SOURCE)
    proofs = {}
    result = dict(firmware=SOURCE,
                  object_lists=_list_contract(source, source, proofs),
                  resource_object=_resource_object_contract(source, source, proofs),
                  palette=_palette_contract(source, source, proofs),
                  halfwords=_halfword_contract(source, source, proofs),
                  vglib=_vglib_contract(source, source, proofs),
                  update_queue=_update_queue_contract(source, source, proofs),
                  proofs=proofs,
                  limits='Static X70 source object and method-table ABI; no target or execution contract.')
    source.diagnostics.append(dict(locator='screen_cache_objects', value=result))
    return result
