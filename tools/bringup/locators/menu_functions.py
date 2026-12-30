"""Checked native Fn activation, eligibility and report-query boundaries.

Names nominate callees. Complete leaf/query bodies and bounded caller contracts
bind entries; these weak analysis results never claim a working walkthrough.
"""
from . import menu_layout, menu_notices
from tools import firmware_registry as registry

CONTRACTS = {
    'ui_apply_selected_record_color_effect': 'activation',
    'ui_state_008e_event_2a_state_0_00fe1aec_helper_2': 'eligibility',
    'ov48_query_kind4_code_a6': 'query',
}


def require(actual, expected):
    menu_notices.require(actual, expected)


def assignment_setting(view):
    root = menu_layout.enum_names(view, 'UI_MENU_KIND_SETUP')['UI_MENU_KIND_SETUP_FUNCTION']
    return menu_layout.tree(view)['nodes'][str(root)]['setting']


def mapper(view, address):
    code = view.instructions(address, 24)
    require(menu_notices.pairs(code[:5]), [('str', 'fp, [sp, #-4]!'), ('add', 'fp, sp, #0'),
        ('sub', 'r0, r0, #1'), ('cmp', 'r0, #6'), ('ldrls', 'pc, [pc, r0, lsl #2]')])
    if len(code) != 6 or code[5].mnemonic != 'b':
        raise ValueError('Native Fn mapper lacks its default branch')
    starts = [code[5].operands[0].imm, *view.words(address + 24, 7)]
    expected = assignment_setting(view)
    exits = set()
    for index, start in enumerate(starts):
        leaf = view.instructions(start, 8)
        if (len(leaf) != 2 or leaf[0].mnemonic not in ('mov', 'movw')
                or leaf[0].op_str != f'r0, #{expected + index:#x}'):
            raise ValueError('Native Fn mapper does not return the native assignment IDs')
        if leaf[1].mnemonic == 'b':
            exits.add(leaf[1].operands[0].imm)
        elif (leaf[1].mnemonic, leaf[1].op_str) == ('add', 'sp, fp, #0'):
            exits.add(start + 4)
        else:
            raise ValueError('Native Fn mapper case does not reach the return')
    if len(exits) != 1:
        raise ValueError('Native Fn mapper cases have different returns')
    end, = exits
    require(menu_notices.pairs(view.instructions(end, 12)),
        [('add', 'sp, fp, #0'), ('ldm', 'sp!, {fp}'), ('bx', 'lr')])
    if sorted(set(starts)) != list(range(address + 52, end, 8)):
        raise ValueError('Native Fn mapper contains unchecked case bytes')
    return menu_layout.witness(view, address, end + 12 - address)


def prefix(view, address, mapping, current):
    code = view.instructions(address, 36)
    require(menu_notices.pairs(code[:2]), [('push', '{fp, lr}'), ('add', 'fp, sp, #4')])
    base = menu_notices.wide(code[2:4], 'r3')
    if code[4].mnemonic != 'movw' or code[4].op_str.split(',')[0] != 'r2':
        raise ValueError('Fn operation byte offset is not a checked halfword')
    require(menu_notices.pairs(code[5:]), [('ldrb', 'r0, [r3, r2]'), ('bl', f'#{mapping:#x}'),
        ('mov', 'r1, #0'), ('bl', f'#{current:#x}')])
    return dict(operation_address=base + code[4].operands[1].imm)


def inspect(view, kind, pin, callees, *, query_root=166):
    entry, ranges = pin['address'], pin['ranges']
    if kind == 'query':
        report, = callees
        code = view.instructions(entry, 108)
        expected = [('push', '{fp, lr}'), ('add', 'fp, sp, #4'), ('sub', 'sp, sp, #0x30'), ('mov', 'r3, #0')]
        expected += [('str', f'r3, [fp, #-{offset if offset < 10 else hex(offset)}]') for offset in range(0x30, 4, -4)]
        expected += [('sub', 'r0, fp, #0x30'), ('bl', f'#{report:#x}'), ('ldr', 'r3, [fp, #-0x28]'),
            ('cmp', 'r3, #4'), ('movne', 'r0, #0'), ('bne', f'#{entry + 100:#x}'),
            ('ldr', 'r0, [fp, #-0x2c]'), ('cmp', f'r0, #{query_root:#x}'), ('movne', 'r0, #0'),
            ('moveq', 'r0, #1'), ('sub', 'sp, fp, #4'), ('pop', '{fp, pc}')]
        require(menu_notices.pairs(code), expected)
        if ranges != [[entry, entry + 108]]:
            raise ValueError('Native Fn report query lacks a complete body')
        return dict(report_bytes=44, view_root=query_root)
    mapping, current, operation = callees
    result = prefix(view, entry, mapping, current)
    if kind == 'eligibility':
        code = view.instructions(entry + 36, 28)
        require(menu_notices.pairs(code[:1]), [('mov', 'r1, r0')])
        setting = assignment_setting(view)
        if code[1].mnemonic not in ('mov', 'movw') or code[1].op_str != f'r0, #{setting:#x}':
            raise ValueError('Native Fn kind reads another setting')
        require(menu_notices.pairs(code[2:5]), [('mov', 'r2, #1'), ('mov', 'r3, #0'), ('bl', f'#{operation:#x}')])
        if code[5].mnemonic != 'bl' or (code[6].mnemonic, code[6].op_str) != ('pop', '{fp, pc}') or ranges != [[entry, entry + 64]]:
            raise ValueError('Native Fn eligibility lacks its complete call/return boundary')
        return result | dict(setting=setting, eligibility=code[5].operands[0].imm)
    head = view.instructions(entry + 36, 16)
    require(menu_notices.pairs(head[:1]), [('sub', 'r0, r0, #1')])
    if head[1].mnemonic != 'cmp' or head[1].op_str.split(',')[0] != 'r0' or not 1 <= head[1].operands[1].imm <= 255:
        raise ValueError('Native Fn activation lacks a finite operation switch')
    require(menu_notices.pairs(head[2:3]), [('ldrls', 'pc, [pc, r0, lsl #2]')])
    if head[3].mnemonic != 'b' or ranges[0] != [entry, entry + 52] or len(ranges) != 2:
        raise ValueError('Native Fn activation lacks its bounded switch ranges')
    tail_lo, tail_hi = ranges[1]
    if not tail_lo <= head[3].operands[0].imm < tail_hi or not 8 <= tail_hi - tail_lo <= 2048:
        raise ValueError('Native Fn activation default escapes its indexed body')
    count = head[1].operands[1].imm + 1
    if tail_lo != entry + 52 + count * 4:
        raise ValueError('Native Fn switch table is not bounded by its code ranges')
    targets = view.words(entry + 52, count)
    if any(target % 4 or not tail_lo <= target < tail_hi for target in targets):
        raise ValueError('Native Fn switch table escapes its indexed body')
    require(menu_notices.pairs(view.instructions(tail_hi - 8, 8)), [('bl', f'#{operation:#x}'), ('pop', '{fp, pc}')])
    calls = [ins.operands[0].imm for lo, hi in ranges for ins in view.instructions(lo, hi-lo) if ins.mnemonic == 'bl']
    if calls != [mapping, current, operation]:
        raise ValueError('Native Fn activation has unexpected additional calls')
    return result | dict(operation_count=count, switch_table=menu_layout.witness(view, entry + 52, count * 4))


def resolve(resolver, name, reference, address, confirmations):
    kind = CONTRACTS[name]
    dependencies = (['ui_menu_collect_current_report'] if kind == 'query' else
        ['ui_map_direction_notification_code', 'ui_setting_get_current_profile_value_forward',
         'uicom_map_setting_code' if kind == 'eligibility' else 'ui_request_execution1f_kind1_value'])
    anchors = []
    for callee in dependencies:
        source, = resolver.index.find(callee, firmware=resolver.source.entry['id'], unit='main')
        source_address = source['key']['address']
        target = resolver.function(callee, source, source_address, confirmations)
        if callee == 'ui_map_direction_notification_code':
            mapper(resolver.source, source_address)
            mapper(resolver.target.in_unit(target['unit']), target['address'])
        elif target['grade'] not in ('identical', 'same-code'):
            raise ValueError('Native Fn boundary requires an unchanged named callee')
        anchors.append((source_address, target))
    source_pin = resolver.pin(reference)
    left = inspect(resolver.source, kind, source_pin, [address for address, _ in anchors])
    found = {}
    for unit in registry.unit_names(resolver.target.entry):
        view = resolver.target.in_unit(unit)
        for site in view.direct_call_sites(anchors[0][1]['address']):
            try:
                entry, _ = view.function_at(site)
                member, = resolver.index.find(firmware=view.entry['id'], unit=unit, address=entry)
                pin = resolver.pin(member)
                proof = inspect(view, kind, pin, [target['address'] for _, target in anchors])
            except (ValueError, IndexError, KeyError):
                continue
            found[unit, entry] = dict(pin=pin, contract=proof)
    if len(found) != 1:
        raise ValueError('Native Fn boundary is absent or ambiguous')
    (unit, entry), right = next(iter(found.items()))
    result = dict(unit=unit, address=entry, reference_address=address, kind='function', grade='weak')
    resolver.target.diagnostics.append(dict(locator='menu_functions.native_fn', symbol=name, value=result,
        source=dict(pin=source_pin, contract=left), target=right,
        limit='Checked native Fn boundary; no implementation equivalence or execution claim'))
    return result


def query_entries(corpus, report, root):
    """Every complete native type-4 query for this report root, across units.

    The BL and fixed report stack frame nominate an entry. Every byte of the
    complete query, including root, result and return, is then checked.
    """
    found = set()
    for unit in registry.unit_names(corpus.entry):
        view = corpus.in_unit(unit)
        for site in view.direct_call_sites(report):
            entry = site - 64
            try:
                inspect(view, 'query', dict(address=entry, ranges=[[entry, entry + 108]]),
                    [report], query_root=root)
            except (ValueError, IndexError, KeyError):
                continue
            found.add((unit, entry))
    return found
