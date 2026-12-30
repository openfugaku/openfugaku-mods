"""Bind changed-scalar menu routines through their complete checked bodies.

The family index cannot pair these routines when overlay data, setting IDs,
resource IDs or menu kinds moved: their normalized code differs only in
scalars. Candidates are the target functions calling a uniquely mapped target
of a source callee. A candidate must have the source extent, call each mapped
callee at the same offset (a callee with several best-grade targets must reach
one of them or, where the target corpus has no entry at the call target, the
same short call-free body; an ungraded callee is paired by position and
reported; every source callee reaches one distinct target at all its sites),
keep every local branch relative and
every register, condition and memory operand. Only frame arithmetic,
dereferenced data materializations and each contract's declared scalars may
differ; declared scalars are checked by category and reported with both values.
This proves the body role, not the layout of the data the body reads.
"""
from capstone import CS_GRP_CALL
from capstone.arm import ARM_INS_MOV, ARM_INS_MOVT, ARM_INS_MOVW

from tools import firmware_registry as registry
from . import menu_data, menu_layout, symbol_resolution
from .choice_carousel import _dereferenced, _frame_arithmetic, _materialized, _shape

# Stock resource item record size per firmware: X70 memset(item, 0, 0x74);
# X30 0x70 (decomp/mods/lib/resources/item-record-x30/include/x70_item_record.h).
ITEM_RECORD_BYTES = {'x70-110': 0x74, 'x30-103': 0x70}
RESOURCE = 'resource'    # movw/movt pair of a 0xff00xxxx stock resource ID
KIND = 'kind'            # UI_MENU_KIND value with the same enum name on both bodies
RECORD = 'record'        # the firmware's item record size
DATA = 'data'            # movw/movt pair whose register is a memory base before it is redefined
TABLE = 'table'          # movw/movt pair of an address mapped in each body's own unit image
SCALAR = 'scalar'        # reported, unchecked per-firmware constant
FIELD = 'field'          # memory displacement of a named layout, one table for every contract
SETTING = 'setting'      # setting ID of the named menu-graph node on each firmware

# Overlay draw state (X70 0x018d0c98, X30 0x018f4630): X30 inserts one word
# before the panel words. Every contract reading them must agree with this
# single map; the panel wrappers and the category notice read the same fields.
FIELD_LAYOUTS = {
    'overlay draw state': {'x70-110': {0x1b8: 0x1b8, 0x1bc: 0x1bc, 0x1c0: 0x1c0},
                           'x30-103': {0x1b8: 0x1bc, 0x1bc: 0x1c0, 0x1c0: 0x1c4}},
    # Notice parameter object (*0x00c61390 X70, *0x00c9a69c X30): category and
    # event words are adjacent on both; X30 places them 0xd98 bytes earlier.
    'notice parameters': {'x70-110': {0x1112c: 0x1112c, 0x11130: 0x11130},
                          'x30-103': {0x1112c: 0x10394, 0x11130: 0x10398}},
}

# Contracts, layouts and declared scalars were reviewed for these targets only.
TARGET_FIRMWARES = {'x30-103'}
_BUTTONS = 'Q-menu tile resource'
CONTRACTS = {
    'ui_key_is_function_assigned': {
        0x0c: (SCALAR, 'function-lock profile setting ID read before the key list'),
        0x30: (SCALAR, 'function key list terminator'),
        0x4c: (SCALAR, 'function key list terminator'),
    },
    'get_current_overlay_mode': {},
    'overlay_render_dispatched_panel_item': {
        0x14: (FIELD, 'overlay draw state'), 0x20: (FIELD, 'overlay draw state'),
    },
    'overlay_render_panel_item_with_primary_state': {
        0x14: (FIELD, 'overlay draw state'), 0x20: (FIELD, 'overlay draw state'),
    },
    'overlay_dispatch_category_2e': {
        0x14: (FIELD, 'notice parameters'), 0x20: (FIELD, 'notice parameters'),
        0x34: (FIELD, 'overlay draw state'), 0x38: (FIELD, 'overlay draw state'),
        0x60: (SETTING, 'UI_MENU_KIND_SETUP_SOUND'),
        0x6c: (SETTING, 'UI_MENU_KIND_SETUP_VOLUME'),
        0x7c: (SCALAR, 'ordinary category notice resource'),
    },
    'overlay_draw_four_column_frame': {
        0x30: (RECORD, 'item record cleared before the frame reports'),
        0x6c: (RESOURCE, 'frame background resource'), 0x8c: (RESOURCE, 'frame resource'),
        0xa4: (RESOURCE, 'frame resource'), 0xc4: (RESOURCE, 'frame resource'),
        0x184: (KIND, 'EDIT/SAVE QUICK MENU report kind'),
        0x1b0: (DATA, 'cell geometry table'),
        0x1b8: (RESOURCE, 'cell frame resource'),
        0x1e8: (RECORD, 'item record cleared per cell'),
        0x388: (SCALAR, 'completion notice ID'),
    },
    'overlay_draw_four_column_choices': {
        0x38: (RECORD, 'item record cleared before the choice reports'),
        0x8c: (RESOURCE, _BUTTONS), 0xac: (RESOURCE, _BUTTONS), 0xc4: (RESOURCE, _BUTTONS),
        0xe4: (RESOURCE, _BUTTONS), 0x1b8: (RESOURCE, _BUTTONS), 0x1d8: (RESOURCE, _BUTTONS),
        0x1f0: (RESOURCE, _BUTTONS), 0x210: (RESOURCE, _BUTTONS),
        0x2dc: (KIND, 'Q menu report kind'),
        0x31c: (DATA, 'cell geometry table'),
        0x324: (TABLE, 'choice cell table'),
        0x35c: (RECORD, 'item record cleared per cell'),
        0x418: (SCALAR, 'tile setting code compared before the selected-tile frame'),
        0x41c: (SCALAR, 'tile setting code compared before the selected-tile frame'),
        0x6b4: (SCALAR, 'completion notice ID'),
    },
}


def _pair(code, index):
    """Index of the mov/movw opening the same-condition movw/movt pair holding code[index]."""
    for low in (index, index - 1):
        if 0 <= low < len(code) - 1:
            a, b = code[low], code[low + 1]
            if (a.id in (ARM_INS_MOV, ARM_INS_MOVW) and b.id == ARM_INS_MOVT and a.cc == b.cc
                    and a.operands[1].type == 2 and a.operands[0].reg == b.operands[0].reg):
                return low
    return None


def _based(code, low):
    """The pair's register is a memory base before the straight-line code redefines it."""
    register = code[low].operands[0].reg
    for use in code[low + 2:]:
        if any(op.type == 3 and op.mem.base == register for op in use.operands):
            return True
        if register in use.regs_access()[1]:
            return False
    return False


def _field(left, right):
    """(source, target) displacement when one memory operand differs only there."""
    diffs = [(x, y) for x, y in zip(left, right) if x != y]
    if len(diffs) != 1 or diffs[0][0][0] != 'mem' or diffs[0][1][0] != 'mem':
        return None
    x, y = diffs[0]
    if x[:3] != y[:3] or x[4:] != y[4:] or 'frame' in (x[3], y[3]):
        return None
    return x[3], y[3]


def compare(source_code, source_entry, target_code, target_entry, roles, declared):
    """Return the differing declared scalars; raise on any other difference.

    A materialization passes unreported as a negative frame displacement, a
    data address dereferenced by the next instruction, or the same address
    pair already accepted as dereferenced data earlier in the body. `roles`
    maps each source callee to its target for this candidate."""
    target_roles = {target: target for target in roles.values()}
    changed, paired, relocated = [], set(), set()
    for index, (left, right) in enumerate(zip(source_code, target_code)):
        offset = left.address - source_entry
        a, b = _shape(left, source_entry, roles), _shape(right, target_entry, target_roles)
        if a == b:
            continue
        if a[:3] != b[:3] or len(a[3]) != len(b[3]):
            raise ValueError(f'Body instruction differs at +{offset:#x}')
        if any(x != y and x[0] != 'imm' for x, y in zip(a[3], b[3])):
            field = _field(a[3], b[3])
            if field is None or declared.get(offset, (None,))[0] != FIELD:
                raise ValueError(f'Body operand differs at +{offset:#x}')
            changed.append(dict(offset=offset, category=FIELD, role=declared[offset][1], pair=False,
                                based=False, source=field[0], target=field[1]))
            continue
        values, pair = (left.operands[-1].imm, right.operands[-1].imm), False
        if _frame_arithmetic(left) and _frame_arithmetic(right):
            continue
        low = _pair(source_code, index)
        if low is not None:
            if _pair(target_code, index) != low:
                raise ValueError(f'Body materialization differs at +{offset:#x}')
            if low in paired:
                continue
            paired.add(low)
            offset, pair = source_code[low].address - source_entry, True
            values = (_materialized(source_code, low), _materialized(target_code, low))
            if offset not in declared:
                if all(value >> 16 == 0xffff for value in values) or values in relocated:
                    continue
                if _dereferenced(source_code, low) and _dereferenced(target_code, low):
                    relocated.add(values)
                    continue
        if offset in declared:
            category, role = declared[offset]
            changed.append(dict(offset=offset, category=category, role=role, pair=pair,
                                based=pair and _based(source_code, low) and _based(target_code, low),
                                source=values[0], target=values[1]))
            continue
        raise ValueError(f'Body scalar differs outside its declared roles at +{offset:#x}')
    return changed


def check_declared(resolver, changed, views):
    """Each declared scalar must have its category's form on both firmwares."""
    firmwares = resolver.source.entry['id'], resolver.target.entry['id']
    kinds = None
    for row in changed:
        values, category = (row['source'], row['target']), row['category']
        where = f'+{row["offset"]:#x}'
        if category == RESOURCE:
            if not row['pair'] or any(value >> 16 != 0xff00 for value in values):
                raise ValueError(f'Declared resource at {where} is not a stock resource ID pair')
        elif category == KIND:
            if kinds is None:
                kinds = [{value: key for key, value in menu_layout.enum_names(view, 'UI_MENU_KIND_SETUP').items()}
                         for view in (resolver.source, resolver.target)]
            names = [table.get(value) for table, value in zip(kinds, values)]
            if names[0] is None or names[0] != names[1]:
                raise ValueError(f'Declared menu kind at {where} changes its enum name: {names}')
            row['kind'] = names[0]
        elif category == RECORD:
            if tuple(ITEM_RECORD_BYTES.get(f) for f in firmwares) != values:
                raise ValueError(f'Declared item record size at {where} differs from the firmware record')
        elif category == DATA:
            if not row['pair'] or not row.get('based'):
                raise ValueError(f'Declared data address at {where} is not a pair used as a memory base')
        elif category == TABLE:
            if not row['pair']:
                raise ValueError(f'Declared table address at {where} is not a materialized pair')
            for view, value in zip(views, values):
                try:
                    view.read(value, 4)
                except ValueError:
                    raise ValueError(f'Declared table address at {where} is unmapped in its unit') from None
        elif category == SETTING:
            settings = [menu_data.graph(view)['nodes'][row['role']]['setting']
                        for view in (resolver.source, resolver.target)]
            if tuple(settings) != values:
                raise ValueError(f'Declared {row["role"]} setting at {where} differs from the menu graph')
        elif category == FIELD:
            layout = [FIELD_LAYOUTS.get(row['role'], {}).get(f, {}) for f in firmwares]
            if layout[0].get(values[0]) != values[0] or layout[1].get(values[0]) != values[1]:
                raise ValueError(f'Declared {row["role"]} field at {where} differs from its layout')
        elif category != SCALAR:
            raise ValueError(f'Unknown declared scalar category at {where}')
    return changed


def _complete(resolver, member, size):
    entry = member['key']['address']
    if [tuple(r) for r in resolver.features(member)['ranges']] != [(entry, entry + size)]:
        raise ValueError('Body lacks one complete range of the source extent')
    code = resolver.view(member).instructions(entry, size)
    if len(code) * 4 != size:
        raise ValueError('Body is not complete A32 code')
    return entry, code


def _targets(resolver, source, name):
    """Best-grade target entries of one source callee; None when none is graded."""
    graded = [c for c in resolver.candidates(source, name) if c['grade'] in symbol_resolution.GRADES]
    if not graded:
        return None
    rank = min(symbol_resolution.GRADES.index(c['grade']) for c in graded)
    return {c['member']['key']['address'] for c in graded
            if symbol_resolution.GRADES.index(c['grade']) == rank}


LEAF_WORDS = 16


def same_leaf(resolver, unit, source, target):
    """A short call-free source callee equals the target bytes a call reaches.

    Used only where the target corpus has no function entry at the call
    target, so no family grade can exist; data materializations may relocate."""
    if resolver.index.find(firmware=resolver.target.entry['id'], unit=unit, address=target):
        return False
    members = resolver.index.find(firmware=resolver.source.entry['id'], unit='main', address=source)
    if len(members) != 1:
        return False
    ranges = resolver.features(members[0])['ranges']
    if len(ranges) != 1 or ranges[0][0] != source or not 0 < ranges[0][1] - source <= LEAF_WORDS * 4:
        return False
    size = ranges[0][1] - source
    left = resolver.view(members[0]).instructions(source, size)
    try:
        right = resolver.target.in_unit(unit).instructions(target, size)
    except ValueError:
        return False
    if len(left) * 4 != size or len(right) != len(left) or any(i.group(CS_GRP_CALL) for i in left):
        return False
    try:
        return compare(left, source, right, target, {}, {}) == []
    except ValueError:
        return False


def _roles(resolver, unit, source_calls, calls, allowed):
    if [c['offset'] for c in calls] != [c['offset'] for c in source_calls]:
        raise ValueError('Body call sites differ from the source')
    roles, leaves = {}, {}
    for source, target in zip(source_calls, calls):
        targets = allowed[source['target']]
        if targets is not None and target['target'] not in targets:
            key = source['target'], target['target']
            if key not in leaves:
                leaves[key] = same_leaf(resolver, unit, *key)
            if not leaves[key]:
                raise ValueError(f'Body call +{source["offset"]:#x} reaches {target["target"]:#x}, '
                                 f'not a mapped target of {source["target"]:#x}')
        if roles.setdefault(source['target'], target['target']) != target['target']:
            raise ValueError('One source callee reaches different target callees')
    if len(set(roles.values())) != len(roles):
        raise ValueError('Distinct source callees share one target callee')
    return roles


# The UI task loop: the only caller of the mapped ui_system_initialize, which it
# calls first; it issues ui_set_execution and reads input events through the
# mapped event reader at the same number of sites as the source. Its register
# allocation and loop layout differ on X30, so no body comparison is made; the
# reader sites are reported for the hooks that replace them.
LOOPS = {
    'ui_record_dispatch_loop_candidate': dict(entry='ui_system_initialize',
        execution='ui_set_execution', reader='ui_caller_00f87a9c_helper_4'),
}


def _calls(view, ranges):
    return [(i.address, i.operands[0].imm) for lo, hi in ranges
            for i in view.instructions(lo, hi - lo) if i.mnemonic == 'bl' and i.operands[0].type == 2]


def resolve_loop(resolver, name, reference, address):
    roles = LOOPS[name]
    symbols = symbol_resolution.reference_symbols()
    mapped = {}
    for role, symbol in roles.items():
        member, = resolver.index.find(firmware=resolver.source.entry['id'], unit='main', address=symbols[symbol])
        row = resolver.function(symbol, member, symbols[symbol], {}, analyze_shape=False)
        if row['unit'] != 'main':
            raise ValueError('UI task loop anchors must be main-unit functions')
        mapped[role] = row['address']
    source = _calls(resolver.view(reference), resolver.features(reference)['ranges'])
    if not source or source[0][1] != symbols[roles['entry']]:
        raise ValueError('Source UI task loop does not start with its system initialization')
    readers = [site - address for site, target in source if target == symbols[roles['reader']]]
    view = resolver.target.in_unit('main')
    callers = {view.function_at(site)[0] for site in view.direct_call_sites(mapped['entry'])}
    if len(callers) != 1:
        raise ValueError('Mapped system initialization lacks one calling UI task')
    entry, = callers
    member, = resolver.index.find(firmware=resolver.target.entry['id'], unit='main', address=entry)
    target = _calls(view, resolver.features(member)['ranges'])
    sites = [site - entry for site, callee in target if callee == mapped['reader']]
    if (not target or target[0][1] != mapped['entry'] or len(sites) != len(readers)
            or not any(callee == mapped['execution'] for _, callee in target)):
        raise ValueError('UI task loop calls differ from the source roles')
    result = dict(unit='main', address=entry, reference_address=address, kind='function', grade='weak')
    resolver.target.diagnostics.append(dict(locator='reviewed_body.task_loop', symbol=name, value=result,
        source=resolver.pin(reference), target=resolver.pin(member), anchors=mapped,
        reader_sites=dict(source=readers, target=sites),
        limit='Unique caller of the mapped initialization with the same reader count; body unchecked'))
    return result


# A scene draw callback named by its event-table row: the source row holds the
# callback alone (+8) with its flags word; the target table must hold exactly
# one row of that form and flags. The callback must call the mapped callees in
# `first` before any other call and end by calling `last`; its body length and
# preview drawing differ on X30, so no body comparison is made.
SCENES = {
    'overlay_draw_selected_setting_preview': dict(
        first=('ui_menu_get_report_field_04', 'ui_menu_collect_current_report'),
        last='overlay_render_dispatched_panel_item'),
}
EVENT_ROW_WORDS = 7


def _callback_rows(view, table, count):
    rows = [view.words(table + EVENT_ROW_WORDS * 4 * i, EVENT_ROW_WORDS) for i in range(count)]
    return [(i, row) for i, row in enumerate(rows)
            if row[2] and not any(row[k] for k in (0, 1, 3, 4, 5))]


def resolve_scene(resolver, name, reference, address):
    roles = SCENES[name]
    symbols = symbol_resolution.reference_symbols()
    tables = []
    for corpus in (resolver.source, resolver.target):
        member = resolver.menu_data('overlay_event_table', symbols['overlay_event_table']) \
            if corpus is resolver.target else dict(unit='main', address=symbols['overlay_event_table'])
        tables.append((corpus.in_unit(member['unit']), member['address']))
    (left, left_table), (right, right_table) = tables
    source_rows = [(i, row) for i, row in _callback_rows(left, left_table, 600) if row[2] == address]
    if len(source_rows) != 1:
        raise ValueError('Source scene callback lacks one callback-only event row')
    flags = source_rows[0][1][6]
    rows = [(i, row) for i, row in _callback_rows(right, right_table, 600) if row[6] == flags]
    if len(rows) != 1:
        raise ValueError('Target event table lacks one callback-only row with the source flags')
    scene, row = rows[0]
    entry = row[2]
    members = resolver.index.find(firmware=resolver.target.entry['id'], unit=right.unit, address=entry)
    if len(members) != 1:
        raise ValueError('Target scene callback lacks one indexed function')
    mapped = []
    for symbol in (*roles['first'], roles['last']):
        member, = resolver.index.find(firmware=resolver.source.entry['id'], unit='main', address=symbols[symbol])
        mapped.append(resolver.function(symbol, member, symbols[symbol], {}, analyze_shape=False)['address'])
    calls = [callee for _, callee in _calls(right, resolver.features(members[0])['ranges'])]
    source_calls = [callee for _, callee in _calls(left, resolver.features(reference)['ranges'])]
    first = [symbols[symbol] for symbol in roles['first']]
    if source_calls[:len(first)] != first or source_calls[-1] != symbols[roles['last']]:
        raise ValueError('Source scene callback lacks its named call roles')
    if calls[:len(first)] != mapped[:-1] or calls[-1] != mapped[-1]:
        raise ValueError('Target scene callback calls differ from the mapped roles')
    result = dict(unit=right.unit, address=entry, reference_address=address, kind='function', grade='weak')
    resolver.target.diagnostics.append(dict(locator='reviewed_body.scene_callback', symbol=name, value=result,
        scenes=dict(source=source_rows[0][0] + 1, target=scene + 1), flags=flags,
        source=resolver.pin(reference), target=resolver.pin(members[0]),
        limit='Unique callback-only scene row and named first/last calls; body unchecked'))
    return result


# The VGLIB stage renderer: the action's unique five-call callee, recompiled on
# X30 without the notification scale step and on X-T1 5.52 without the
# notification step (screen_cache_hooks proves the five call sites, renderer
# arguments, and each remaining callee body).
RENDERERS = {'render_stage_frame'}
RENDERER_FIRMWARES = {'x30-103', 'xt1-552'}


def resolve_renderer(resolver, name, reference, address):
    from . import screen_cache_hooks
    proof = screen_cache_hooks.locate(resolver.target.entry['id'])
    if proof['source']['render_stage_frame']['entry'] != address:
        raise ValueError('Canonical source is not the checked render_stage_frame entry')
    entry = proof['target']['render_stage_frame']['entry']
    member, = resolver.index.find(firmware=resolver.target.entry['id'], unit='main', address=entry)
    result = dict(unit='main', address=entry, reference_address=address, kind='function', grade='weak')
    resolver.target.diagnostics.append(dict(locator='reviewed_body.stage_renderer', symbol=name, value=result,
        source=resolver.pin(reference), target=resolver.pin(member),
        comparison=proof['complete_instruction_contracts']['frame_renderer'],
        frame_calls=[row['address'] for row in proof['target']['frame_calls']],
        limit='Unique five-call callee of the checked VGLIB action; argument and callee contracts, no execution'))
    return result


# The special choice-value renderer has a different switch layout on X30.
# These reviewed fingerprints cover its entire extent, including switch data;
# nomination is independently through the complete checked four-column caller.
# Both stock callers pass their request at fp-0xf0 / fp-0xec respectively,
# and write column/row at request+0x20/+0x24 and resource at request+0x30.
CHOICE_VALUE_BODIES = {
    'x70-110': (0x534, 'b9d95949985a176b08699ac34bf291b111b1923d7d2532767f00c2741ac4f0be'),
    'x30-103': (0x53c, 'fe8dea6bc69daf26e2ba506c3c459b2b09c540c863ea5b4ee44c20761813ba4d'),
}
CHOICE_REQUEST_FIELDS = {'setting': 4, 'column': 0x20, 'row': 0x24, 'resource': 0x30}
QUERY_ROLES = {
    'ov48_query_kind4_code_a6': 'UI_MENU_KIND_FUNC_ADVMODE_CHG',
    'ov48_query_kind4_code_9a': 'UI_MENU_KIND_FUNC_CUSTOM_SET_CALL',
}
SPECIAL = {'overlay_draw_general_choice_value'} | QUERY_ROLES.keys()


def _choice_value_body(resolver, member):
    from hashlib import sha256
    view = resolver.view(member)
    entry = member['key']['address']
    size, digest = CHOICE_VALUE_BODIES[view.entry['id']]
    ranges = resolver.features(member)['ranges']
    if (not ranges or ranges[0][0] != entry or ranges[-1][1] != entry + size
            or sha256(view.read(entry, size)).hexdigest() != digest):
        raise ValueError('Choice-value complete body fingerprint differs')
    code = [i for lo, hi in ranges for i in view.instructions(lo, hi - lo)]
    fields = {}
    for ins in code:
        for operand in ins.operands:
            if operand.type == 3 and ins.reg_name(operand.mem.base) == 'r5':
                if (ins.mnemonic != 'ldr' or operand.mem.index or ins.writeback
                        or operand.mem.disp not in CHOICE_REQUEST_FIELDS.values()):
                    raise ValueError('Choice-value request has an unchecked field access')
                fields.setdefault(operand.mem.disp, []).append(ins.address - entry)
    if set(fields) != set(CHOICE_REQUEST_FIELDS.values()):
        raise ValueError('Choice-value request fields differ')
    return dict(pin=resolver.pin(member), extent_bytes=size, extent_sha256=digest,
                request_reads={name: dict(offset=offset, sites=fields[offset])
                               for name, offset in CHOICE_REQUEST_FIELDS.items()})


def resolve_choice_value(resolver, name, reference, address):
    symbols = symbol_resolution.reference_symbols()
    caller_name = 'overlay_draw_four_column_choices'
    source_caller, = resolver.index.find(firmware=resolver.source.entry['id'], unit='main',
                                         address=symbols[caller_name])
    target_caller = resolve(resolver, caller_name, source_caller, symbols[caller_name])
    view = resolver.target.in_unit(target_caller['unit'])
    caller, = resolver.index.find(firmware=resolver.target.entry['id'], unit=view.unit,
                                  address=target_caller['address'])
    source_sites = [c['offset'] for c in resolver.direct_calls(source_caller) if c['target'] == address]
    if source_sites != [0x430, 0x590]:
        raise ValueError('Choice-value source lacks its two checked four-column calls')
    targets = [c for c in resolver.direct_calls(caller) if c['offset'] in source_sites]
    if len(targets) != 2 or len({c['target'] for c in targets}) != 1:
        raise ValueError('Choice-value target caller does not nominate one renderer')
    entry = targets[0]['target']
    member, = resolver.index.find(firmware=resolver.target.entry['id'], unit=view.unit, address=entry)
    left, right = _choice_value_body(resolver, reference), _choice_value_body(resolver, member)
    # A pointer to the stack request is the argument immediately before both BLs.
    for corpus, start, frame in ((resolver.view(source_caller), symbols[caller_name], 0xf0),
                                 (view, target_caller['address'], 0xec)):
        for offset in source_sites:
            ins, = corpus.instructions(start + offset - 4, 4)
            if (ins.mnemonic, ins.op_str) != ('sub', f'r0, fp, #{frame:#x}'):
                raise ValueError('Choice-value caller passes a different request object')
    result = dict(unit=view.unit, address=entry, reference_address=address, kind='function', grade='weak')
    resolver.target.diagnostics.append(dict(locator='reviewed_body.choice_value', symbol=name,
        value=result, source=left, target=right, caller=target_caller, caller_sites=source_sites,
        limit='Reviewed full bodies, checked four-column caller and all request reads; no execution'))
    return result


def resolve_kind4_query(resolver, name, reference, address):
    from . import menu_functions
    symbols = symbol_resolution.reference_symbols()
    report_name = 'ui_menu_collect_current_report'
    source, = resolver.index.find(firmware=resolver.source.entry['id'], unit='main',
                                  address=symbols[report_name])
    report = resolver.function(report_name, source, symbols[report_name], {}, analyze_shape=False)
    if report['grade'] not in symbol_resolution.GRADES:
        raise ValueError('Kind-4 query report collector is not mapped')
    role = QUERY_ROLES[name]
    roots = [menu_layout.enum_names(c, 'UI_MENU_KIND_SETUP')[role]
             for c in (resolver.source, resolver.target)]
    left = menu_functions.inspect(resolver.view(reference), 'query', resolver.pin(reference),
                                  [symbols[report_name]], query_root=roots[0])
    found = menu_functions.query_entries(resolver.target, report['address'], roots[1])
    if len(found) != 1:
        raise ValueError('Named kind-4 query is absent or ambiguous')
    unit, entry = next(iter(found))
    member, = resolver.index.find(firmware=resolver.target.entry['id'], unit=unit, address=entry)
    right = menu_functions.inspect(resolver.view(member), 'query', resolver.pin(member),
                                   [report['address']], query_root=roots[1])
    result = dict(unit=unit, address=entry, reference_address=address, kind='function', grade='weak')
    resolver.target.diagnostics.append(dict(locator='reviewed_body.kind4_query', symbol=name, value=result,
        source=dict(pin=resolver.pin(reference), contract=left),
        target=dict(pin=resolver.pin(member), contract=right), menu_role=role, report=report,
        limit='Complete query instruction contract, mapped report collector and named menu kind; no execution'))
    return result


NAMES = CONTRACTS.keys() | LOOPS.keys() | SCENES.keys() | RENDERERS | SPECIAL


def resolve(resolver, name, reference, address):
    if resolver.target.entry['id'] not in TARGET_FIRMWARES or name not in NAMES:
        raise ValueError('No checked body contract for this firmware')
    if name in LOOPS:
        return resolve_loop(resolver, name, reference, address)
    if name in SCENES:
        return resolve_scene(resolver, name, reference, address)
    if name in RENDERERS:
        return resolve_renderer(resolver, name, reference, address)
    if name == 'overlay_draw_general_choice_value':
        return resolve_choice_value(resolver, name, reference, address)
    if name in QUERY_ROLES:
        return resolve_kind4_query(resolver, name, reference, address)
    declared = CONTRACTS[name]
    ranges = resolver.features(reference)['ranges']
    if len(ranges) != 1 or ranges[0][0] != address:
        raise ValueError('Canonical body lacks one complete range')
    size = ranges[0][1] - address
    source_entry, source_code = _complete(resolver, reference, size)
    symbols = symbol_resolution.reference_symbols()
    names = {value: key for key, value in sorted(symbols.items(), reverse=True)}
    source_calls = resolver.direct_calls(reference)
    allowed = {}
    for call in source_calls:
        if call['target'] not in allowed:
            member, = resolver.index.find(firmware=resolver.source.entry['id'], unit='main',
                                          address=call['target'])
            allowed[call['target']] = _targets(resolver, member, names.get(call['target']))
    nominating = [targets for targets in allowed.values() if targets is not None and len(targets) == 1]
    if not nominating:
        raise ValueError('Body contract requires a uniquely mapped callee to nominate candidates')
    first, = nominating[0]
    accepted, attempts, seen = {}, [], set()
    for unit in registry.unit_names(resolver.target.entry):
        view = resolver.target.in_unit(unit)
        for site in view.direct_call_sites(first):
            try:
                entry, _ = view.function_at(site)
            except ValueError:
                continue
            if (unit, entry) in seen:
                continue
            seen.add((unit, entry))
            members = resolver.index.find(firmware=resolver.target.entry['id'], unit=unit, address=entry)
            if len(members) != 1:
                continue
            member, = members
            try:
                entry, code = _complete(resolver, member, size)
                roles = _roles(resolver, unit, source_calls, resolver.direct_calls(member), allowed)
                changed = check_declared(resolver, compare(source_code, source_entry, code, entry,
                                                           roles, declared),
                                         (resolver.view(reference), view))
                accepted[unit, entry] = dict(unit=unit, address=entry, reference_address=address,
                                             kind='function', grade='weak')
                attempts.append(dict(target=resolver.pin(member), changed=changed,
                                     callees={f'{s:#x}': f'{t:#x}' for s, t in roles.items()},
                                     positional=[f'{s:#x}' for s, t in allowed.items() if t is None]))
            except (ValueError, KeyError) as error:
                attempts.append(dict(unit=unit, address=entry, rejected=str(error)))
    resolver.target.diagnostics.append(dict(locator='reviewed_body.complete_body', symbol=name,
        source=resolver.pin(reference), candidates=attempts,
        limit='Complete body, mapped callees and category-checked declared scalars; data layout unchecked'))
    if len(accepted) != 1:
        raise ValueError('Body lacks one checked complete-body identity')
    return next(iter(accepted.values()))
