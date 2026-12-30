"""Paired proof for the card presentation's absolute root-index switch.

Eligibility reads and the earlier one-based switch are not presentation sites.
The X70 declaration still names its original 29th call; target selection uses
control flow, never an assumption that the two callers have equal call counts.

The switch has one case per menu root. A compiler leaves out trailing roots
that take the default, so a shorter table is accepted only when its last case
is not the default. X-T1 5.52 (0x0105d908) has 184 cases for 185 roots: its
last root, UI_MENU_KIND_FLASH_SELECTTABLE, takes the default.
"""
import json

from decomp.tools import mod
from decomp.tools import stock_code
from decomp.tools import mod_symbols as maps
from tools import stock_facts

CALLER = 'ui_handle_menu_execution_event'
CALLEE = 'ui_menu_get_report_field_04'
HOOK = 'x70_menu_cards_select_index'


def matches(hook):
    return (hook.get('mod', 'lib-menu/card-pages') == 'lib-menu/card-pages'
            and hook.get('name') == HOOK
            and hook.get('site', (None,))[0] == CALLER
            and tuple(hook.get('expected_symbol', ())) == (CALLEE, 0))


def select(hook, rows, lr, rr, source, target, *, target_firmware):
    """Select the unique report-fed absolute jump table in each complete body.

    Called only after ordinary function-pair eligibility and BL enumeration.
    Every table case and the default must point into the pinned caller body.
    The zero-argument setter immediately before the report call is part of the
    witness; its paired semantic name is not assumed across firmware versions.
    """
    if not matches(hook):
        raise stock_code.SymbolError('card report proof requires its exact hook identity')
    cr = rows[CALLER]
    if target_firmware is None:
        raise stock_code.SymbolError('card report proof requires selected firmware identity')

    def root_witness(firmware, read):
        entry = maps.registry.load(firmware)
        facts = json.loads((stock_facts.firmware_file(entry, 'facts.json')).read_text())
        fact = facts.get('facts', {}).get('menu_tree', {})
        if (facts.get('firmware_id') != firmware
                or facts.get('firmware_sha256') != entry['source']['sha256']
                or not fact.get('locator') or not fact.get('value')):
            raise stock_code.SymbolError('card report root-count fact identity differs')
        tree = fact['value']
        count = tree['root_count']
        address = tree['roots_address']
        raw = read(address, count * 4)
        for index in range(count):
            pointer = int.from_bytes(raw[index * 4:index * 4 + 4], 'little')
            if pointer != tree['nodes'].get(str(index), {}).get('address', 0):
                raise stock_code.SymbolError('card report root table differs from located graph')
        return dict(root_count=count, root_table=hex(address),
                    root_table_sha256=stock_code.digest(raw))

    roots = {'x70': root_witness('x70-110', lr),
             'other': root_witness(target_firmware, rr)}

    def witness(prefix, read, calls):
        ranges = json.loads(cr[prefix + '_ranges'])

        def inside(address, size=4):
            return any(lo <= address and address + size <= hi for lo, hi in ranges)

        def word(address):
            return int.from_bytes(read(address, 4), 'little')

        found = []
        for address, instruction, condition in calls:
            if condition != 14 or not inside(address - 8, 24):
                continue
            if word(address - 8) != 0xe3a00000:  # mov r0, #0
                continue
            setter = mod.decode_branch(word(address - 4), address - 4)
            if not setter or not setter['link'] or setter['cond'] != 14:
                continue
            compare = word(address + 4)
            if compare & 0xffffff00 != 0xe3500000:  # cmp r0, #imm8
                continue
            if word(address + 8) != 0x979ff100:  # ldrls pc,[pc,r0,lsl #2]
                continue
            default = mod.decode_branch(word(address + 12), address + 12)
            if (not default or default['link'] or default['cond'] != 14
                    or not inside(default['target'])):
                continue
            count = (compare & 0xff) + 1
            omitted = roots[prefix]['root_count'] - count
            if omitted < 0:
                continue
            table = address + 16
            destinations = [word(table + index * 4) for index in range(count)]
            if not all(destination % 4 == 0 and inside(destination)
                       for destination in destinations):
                continue
            if omitted and destinations[-1] == default['target']:
                continue
            found.append((address, instruction, dict(
                **roots[prefix], switch_cases=count, default_trailing_roots=omitted, switch_table=hex(table),
                switch_table_sha256=stock_code.digest(read(table, count * 4)),
                default=hex(default['target']), setter=hex(setter['target']),
                witness_sha256=stock_code.digest(read(address - 8, 24)))))
        if len(found) != 1:
            raise stock_code.SymbolError(f'{prefix}: expected one proven card report switch, found {len(found)}')
        return found[0]
    a, aw, source_proof = witness('x70', lr, source)
    b, bw, target_proof = witness('other', rr, target)
    ordinal = hook['site'][1]
    if not 1 <= ordinal <= len(source) or source[ordinal - 1][0] != a:
        raise stock_code.SymbolError('card report declaration does not identify the proven X70 switch')
    selector = dict(caller=CALLER, callee=CALLEE, ordinal=ordinal,
                    expected_count=len(source), target_count=len(target),
                    x70_address=hex(a), address=hex(b),
                    x70_unit=cr.get('x70_unit', 'main'),
                    other_unit=cr.get('other_unit', 'main'),
                    x70_body_sha256=stock_code.range_hash(lr, json.loads(cr['x70_ranges'])),
                    other_body_sha256=stock_code.range_hash(rr, json.loads(cr['other_ranges'])),
                    contract='report-fed-absolute-root-switch',
                    x70_switch=source_proof, other_switch=target_proof)
    return dict(name=hook['name'], symbol=CALLER,
                offset=b - int(cr['other_address'], 0), x70_address=a, address=b,
                other_unit=cr.get('other_unit', 'main'), x70_word=aw, stock_word=bw,
                expected_word=bw, normalized=None, kind=1, semantic_site=selector)
