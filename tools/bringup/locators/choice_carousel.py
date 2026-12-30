"""Bind the CONTROL RING SETTING choice carousel through its complete body.

The family index cannot pair this routine: its normalized code changes with
the firmware's menu-kind number, item-record size and stack frame, it has no
strings, and its only caller is a four-instruction scene-table wrapper, so no
call-graph vote reaches it. The target firmware's ledger name nominates the
entry. Every direct call must reach the uniquely mapped callee at the same
offset, every local branch must keep its relative target, and the menu kind
must be each firmware's named UI_MENU_KIND_CTLRING_SET. Only stack-frame
displacements, relocated data materializations and the declared scalars
below may differ. This proves the body role, not the item-record ABI.
"""
from capstone import CS_GRP_CALL, CS_GRP_JUMP

from . import menu_layout, symbol_resolution


CONTRACTS = {'overlay_draw_choice_carousel'}
MENU_ROLE = 'UI_MENU_KIND_CTLRING_SET'
# Source offset: role of a per-firmware scalar the menu graph does not name.
DECLARED = {
    0xe0: 'item record size cleared before the first report',
    0x678: 'title icon resource',
    0x69c: 'title grid resource',
}
FRAME = ('fp', 'sp')


def _best(resolver, source, name):
    graded = [c for c in resolver.candidates(source, name) if c['grade'] in symbol_resolution.GRADES]
    if not graded:
        raise ValueError('Carousel callee has no mapped target: ' + str(name))
    rank = min(symbol_resolution.GRADES.index(c['grade']) for c in graded)
    best = {(c['member']['key']['unit'], c['member']['key']['address'])
            for c in graded if symbol_resolution.GRADES.index(c['grade']) == rank}
    if len(best) != 1:
        raise ValueError('Carousel callee has ambiguous best-grade targets: ' + str(name))
    return next(iter(best))[1]


def _body(resolver, member, size):
    entry = member['key']['address']
    if [tuple(r) for r in resolver.features(member)['ranges']] != [(entry, entry + size)]:
        raise ValueError('Carousel lacks one complete body of the source extent')
    code = resolver.view(member).instructions(entry, size)
    if len(code) * 4 != size:
        raise ValueError('Carousel body is not complete A32 code')
    return entry, code


def _operand(ins, op, entry, roles):
    if op.type == 1:
        return ('reg', ins.reg_name(op.reg), op.shift.type, op.shift.value)
    if op.type == 2:
        if ins.group(CS_GRP_CALL):
            return ('call', roles[op.imm])
        if ins.group(CS_GRP_JUMP):
            return ('branch', op.imm - entry)
        return ('imm', op.imm)
    if op.type == 3:
        mem = op.mem
        disp = 'frame' if ins.reg_name(mem.base) in FRAME and not mem.index else mem.disp
        return ('mem', ins.reg_name(mem.base), ins.reg_name(mem.index) if mem.index else None,
                disp, op.shift.type, op.shift.value, bool(ins.writeback))
    return ('other', op.type)


def _shape(ins, entry, roles):
    ops = tuple(_operand(ins, op, entry, roles) for op in ins.operands)
    mnemonic = 'mov' if ins.mnemonic == 'movw' else ins.mnemonic
    return mnemonic, ins.cc, bool(ins.update_flags), ops


def _frame_arithmetic(ins):
    return (ins.mnemonic in ('add', 'sub') and len(ins.operands) == 3
            and ins.reg_name(ins.operands[1].reg) in FRAME and ins.operands[2].type == 2)


def _pair(code, index):
    """Index of the mov/movw opening the movw/movt pair holding code[index]."""
    for low in (index, index - 1):
        if 0 <= low < len(code) - 1:
            a, b = code[low], code[low + 1]
            if (a.mnemonic in ('mov', 'movw') and b.mnemonic == 'movt' and a.operands[1].type == 2
                    and a.operands[0].reg == b.operands[0].reg):
                return low
    return None


def _materialized(code, low):
    return code[low].operands[1].imm | code[low + 1].operands[1].imm << 16


def _dereferenced(code, low):
    """The pair's register is the base of the very next memory access."""
    if low + 2 >= len(code):
        return False
    use = code[low + 2]
    return any(op.type == 3 and op.mem.base == code[low].operands[0].reg for op in use.operands)


def compare(source_code, source_entry, target_code, target_entry, source_roles, kinds):
    """Return the differing scalars; raise on any undeclared difference.

    A differing movw/movt pair passes unreported only as a negative frame
    displacement (both high halves 0xffff) or a relocated data address (both
    dereferenced by the next instruction); any other pair is a scalar that
    must be declared at its low half's offset, and reports full values."""
    target_roles = {target: target for target in source_roles.values()}
    changed, kind_sites, paired = [], [], set()
    pairs = list(zip(source_code, target_code))
    for index, (left, right) in enumerate(pairs):
        offset = left.address - source_entry
        a, b = _shape(left, source_entry, source_roles), _shape(right, target_entry, target_roles)
        kind = left.mnemonic == 'mov' and left.op_str == f'r0, #{kinds[0]:#x}'
        if kind and (right.mnemonic, right.op_str) == ('mov', f'r0, #{kinds[1]:#x}'):
            kind_sites.append(offset)
            continue
        if a == b:
            if kind:
                raise ValueError('Carousel menu kind did not change with the named role')
            continue
        if a[:3] != b[:3] or len(a[3]) != len(b[3]):
            raise ValueError(f'Carousel instruction differs at +{offset:#x}')
        if any(x != y and x[0] != 'imm' for x, y in zip(a[3], b[3])):
            raise ValueError(f'Carousel operand differs at +{offset:#x}')
        values = (left.operands[-1].imm, right.operands[-1].imm)
        if _frame_arithmetic(left) and _frame_arithmetic(right):
            continue
        low = _pair(source_code, index)
        if low is not None:
            if _pair(target_code, index) != low:
                raise ValueError(f'Carousel materialization differs at +{offset:#x}')
            if low in paired:
                continue
            paired.add(low)
            offset = source_code[low].address - source_entry
            values = (_materialized(source_code, low), _materialized(target_code, low))
            if offset not in DECLARED and (all(value >> 16 == 0xffff for value in values)
                    or _dereferenced(source_code, low) and _dereferenced(target_code, low)):
                continue
        if offset in DECLARED:
            changed.append(dict(offset=offset, role=DECLARED[offset], source=values[0], target=values[1]))
            continue
        raise ValueError(f'Carousel scalar differs outside its declared roles at +{offset:#x}')
    if not kind_sites:
        raise ValueError('Carousel lacks its named menu-kind argument')
    return kind_sites, changed


def resolve(resolver, name, reference, address):
    if name not in CONTRACTS:
        raise ValueError('No checked carousel contract')
    kinds = tuple(menu_layout.enum_names(corpus, 'UI_MENU_KIND_SETUP').get(MENU_ROLE)
                  for corpus in (resolver.source, resolver.target))
    if not all(type(kind) is int for kind in kinds):
        raise ValueError('Menu graph lacks the named control-ring kind')
    ranges = resolver.features(reference)['ranges']
    if len(ranges) != 1 or ranges[0][0] != address:
        raise ValueError('Canonical carousel lacks one complete body')
    size = ranges[0][1] - address
    source_entry, source_code = _body(resolver, reference, size)
    symbols = symbol_resolution.reference_symbols()
    names = {value: key for key, value in sorted(symbols.items(), reverse=True)}
    source_calls = resolver.direct_calls(reference)
    roles = {}
    for call in source_calls:
        if call['target'] not in roles:
            member, = resolver.index.find(firmware=resolver.source.entry['id'], unit='main',
                                          address=call['target'])
            roles[call['target']] = _best(resolver, member, names.get(call['target']))
    accepted, attempts = {}, []
    for member in resolver.index.find(name, firmware=resolver.target.entry['id']):
        key = member['key']
        try:
            entry, code = _body(resolver, member, size)
            calls = resolver.direct_calls(member)
            if ([c['offset'] for c in calls] != [c['offset'] for c in source_calls]
                    or any(t['target'] != roles[s['target']] for s, t in zip(source_calls, calls))):
                raise ValueError('Carousel calls differ from the mapped callee roles')
            kind_sites, changed = compare(source_code, source_entry, code, entry, roles, kinds)
            accepted[key['unit'], entry] = dict(unit=key['unit'], address=entry,
                reference_address=address, kind='function', grade='weak')
            attempts.append(dict(target=resolver.pin(member), kind_sites=kind_sites, changed=changed))
        except (ValueError, KeyError) as error:
            attempts.append(dict(unit=key['unit'], address=key['address'], rejected=str(error)))
    resolver.target.diagnostics.append(dict(locator='choice_carousel.complete_body', symbol=name,
        source=resolver.pin(reference), menu_role=MENU_ROLE, kinds=kinds, candidates=attempts,
        limit='Complete body, uniquely mapped callees and named menu kind; item-record ABI unchecked'))
    if len(accepted) != 1:
        raise ValueError('Carousel lacks one checked complete-body identity')
    return next(iter(accepted.values()))
