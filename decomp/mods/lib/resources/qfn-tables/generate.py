#!/usr/bin/env python3
"""Native Q/Fn roots and consumed-input fields from checked stock contracts."""
import json
from hashlib import sha256
from pathlib import Path
import struct

HERE = Path(__file__).resolve().parent
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs, StockInputError, run_generator


def frame_packet(firmware):
    """Prove the consumed-input clear and event-9 reader in the stock loop.

    X70: STR/STR/STRH at f87cc4/f87cc8/f87ccc, event reader f87ce0.
    X30: STR/STR/STRH at fc4c34/fc4c38/fc4c3c, event reader fc4c50.
    Addresses are evidence only: each selected body's complete eligible ranges
    are inspected, and no source offset is substituted for a target field.
    """
    from tools.bringup.locators.corpus import Corpus
    corpus = Corpus(firmware.firmware_id)
    name = 'ui_record_dispatch_loop_candidate'
    row = firmware.rows.get(name)
    if row is None or row['kind'] != 'function':
        raise StockInputError('Native Q/Fn consumed-input loop unavailable')
    ranges = json.loads(row['other_ranges'])
    if not ranges or ranges[0][0] != firmware.symbol(name):
        raise StockInputError('Native Q/Fn consumed-input loop has no complete entry')
    frame = firmware.symbol('frame_policy')
    def address(item):
        ins, before, _ = item
        operand = ins.operands[-1]
        if operand.type != 3 or operand.mem.index:
            return None
        base = before.get(ins.reg_name(operand.mem.base))
        return None if base is None else base[0] + operand.mem.disp
    clears, readers = set(), set()
    for lo, hi in ranges:
        flow = list(corpus.dataflow(lo, hi-lo))
        for index in range(len(flow)):
            triple = flow[index:index+3]
            if len(triple) == 3 and [item[0].mnemonic for item in triple] == ['str', 'str', 'strh']:
                sites = tuple(address(item) for item in triple)
                zero = all(item[1].get(item[0].reg_name(item[0].operands[0].reg), (None,))[0] == 0
                           for item in triple)
                if (zero and sites[0] is not None and frame <= sites[0] < frame + 0x20000
                        and sites == (sites[0], sites[0]+4, sites[0]+8)):
                    clears.add(tuple(site-frame for site in sites))
            sequence = flow[index:index+6]
            if len(sequence) != 6:
                continue
            load, compare, branch, modifiers, empty, skip = [item[0] for item in sequence]
            if ([item.mnemonic for item in (load, compare, branch, modifiers, empty, skip)] !=
                    ['ldr', 'cmp', 'bne', 'ldrh', 'cmp', 'bne']):
                continue
            if (compare.operands[0].reg != load.operands[0].reg or compare.operands[1].type != 2
                    or compare.operands[1].imm != 9 or empty.operands[0].reg != modifiers.operands[0].reg
                    or empty.operands[1].type != 2 or empty.operands[1].imm != 0
                    or branch.operands[0].imm != skip.operands[0].imm):
                continue
            action, flags = address(sequence[0]), address(sequence[3])
            if action is not None and flags is not None:
                readers.add((action-frame, flags-frame))
    if len(clears) != 1:
        raise StockInputError('Native Q/Fn consumed-input clear is absent or ambiguous')
    action, argument, modifiers = next(iter(clears))
    if (action, modifiers) not in readers:
        raise StockInputError('Native Q/Fn event reader differs from the consumed-input packet')
    return dict(FRAME_ACTION_OFFSET=action, FRAME_ARGUMENT_OFFSET=argument,
                FRAME_MODIFIERS_OFFSET=modifiers)


def native_popup_floor(firmware, corpus, q_scene):
    """The named DRV boundary follows DIRECT_PLAY_SEARCH, before FUNC_ISO.

    X70's dispatcher opens DRV 0x80 at 1074788 and ISO 0x85 at 10746b8;
    X30 opens DRV 0x76 at 10aee4c and ISO 0x7a at 10aeda4. Require the
    paired root-request branches, not scalar similarity or a guessed minimum.
    """
    from tools.bringup.locators import menu_layout
    names = menu_layout.enum_names(corpus, 'UI_MENU_KIND_SETUP')
    try:
        floor, previous, iso, quick, selectable = (names[name] for name in (
            'UI_MENU_KIND_DRV', 'UI_MENU_KIND_DIRECT_PLAY_SEARCH', 'UI_MENU_KIND_FUNC_ISO',
            'UI_MENU_KIND_QUICK', 'UI_MENU_KIND_QUICK_SELECTABLE'))
    except KeyError as error:
        raise StockInputError('Native Q/Fn popup boundary has no complete named roles') from error
    roots = firmware.graph.roots
    if (previous + 1 != floor or not floor < iso < quick or quick != q_scene
            or not 0 <= selectable < len(roots)
            or roots[selectable] != firmware.symbol('ui_qfn_catalog_node')):
        raise StockInputError('Native Q/Fn popup and Q presentation roles differ')
    for root, kind in ((floor, 7), (iso, 4)):
        if not roots[root] or firmware.native_node(roots[root])[:2] != (root, kind):
            raise StockInputError('Native Q/Fn popup boundary node has the wrong native kind')
    name = 'ui_apply_selected_record_color_effect'
    row = firmware.rows.get(name)
    if row is None or row['kind'] != 'function':
        raise StockInputError('Native Q/Fn root-request dispatcher unavailable')
    ranges = json.loads(row['other_ranges'])
    if not ranges or ranges[0][0] != firmware.symbol(name):
        raise StockInputError('Native Q/Fn root-request dispatcher has no complete entry')
    code = {ins.address: ins for lo, hi in ranges for ins in corpus.instructions(lo, hi-lo)}
    calls = [ins.address for ins in code.values() if ins.mnemonic == 'bl' and
             ins.operands[0].imm == firmware.symbol('ui_request_execution1f_kind1_value')]
    if len(calls) != 1:
        raise StockInputError('Native Q/Fn root-request dispatcher must have exactly one request call')
    request, = calls
    def immediate(ins, mnemonic, value=None):
        return (ins is not None and ins.mnemonic == mnemonic and len(ins.operands) == 2
                and ins.reg_name(ins.operands[0].reg) == 'r0' and ins.operands[1].type == 2
                and (value is None or ins.operands[1].imm == value))
    def branch(ins):
        return ins is not None and ins.mnemonic == 'b' and ins.operands[0].imm == request
    iso_sites = [ins.address for ins in code.values() if immediate(ins, 'mov', iso)
                 and branch(code.get(ins.address+4))]
    drive_sites = [ins.address for ins in code.values() if immediate(ins, 'movne', floor)
                   and immediate(code.get(ins.address+4), 'moveq')
                   and branch(code.get(ins.address+8))]
    if len(iso_sites) != 1 or len(drive_sites) != 1:
        raise StockInputError('Native Q/Fn DRV/ISO roots do not feed the paired native request')
    return floor


def contract(firmware):
    graph = firmware.graph
    def node(name):
        pointer = firmware.symbol(name)
        value = firmware.native_node(pointer)
        roots = [index for index, address in enumerate(graph.roots) if address == pointer]
        if pointer not in graph.nodes or len(roots) != 1:
            raise StockInputError('Native Q/Fn node is not a located root: ' + name)
        return value, graph.nodes[pointer]['rows'], roots[0]
    q, qrows, _ = node('ui_qfn_catalog_node')
    fn, fnrows, fnroot = node('ui_qfn_fn_assignment_node')
    buttons, button_rows, _ = node('ui_qfn_fn_buttons_node')
    slots, slot_rows, editor_root = node('ui_qfn_slot_picker_node')
    if len(slot_rows) != 16 or not 1 <= len(button_rows) <= 8:
        raise StockInputError('Native Q/Fn control counts exceed the compiled adapter')
    if [row['key'] for row in button_rows] != list(range(len(button_rows))):
        raise StockInputError('Native Fn button keys are not contiguous selectors')
    fields = firmware.profile.get('native_fn_fields')
    schema = firmware.json(HERE.parents[1] / 'settings/schemas/controls_function.schema.json')
    if (not isinstance(fields, list) or len(fields) != len(button_rows) or len(set(fields)) != len(fields)
            or any(not schema['properties'].get(field, {}).get('x-action') for field in fields)):
        raise StockInputError('Native Fn selectors require a complete typed settings field map')
    code = firmware.fact('menu_symbol_tables')['code']
    def count(setting):
        item = code.get(str(setting))
        if item is None:
            raise StockInputError(f'Native Q/Fn code table unavailable: {setting:#x}')
        for index in range(1025):
            row = struct.unpack('<4I', firmware.read(item['address'] + index * 16, 16))
            if row[:3] == (0xffff,) * 3:
                if index != item['count']:
                    raise StockInputError('Native Q/Fn code count differs from located table')
                return index
        raise StockInputError('Native Q/Fn code table is unbounded')
    roots = []
    settings = []
    assignment = None
    for row in slot_rows:
        child = firmware.native_node(row['child'])
        child_roots = [index for index, address in enumerate(graph.roots) if address == row['child']]
        if len(child_roots) != 1:
            raise StockInputError('Native Q slot child is not its own root')
        signature = child[1:2] + child[3:5] + child[6:8]
        if assignment is None:
            assignment = (child, signature)
        elif signature != assignment[1] or count(child[2]) != count(assignment[0][2]):
            raise StockInputError('Native Q slots do not share their choice tables')
        roots.append(child_roots[0])
        settings.append(child[2])
    first = assignment[0]
    assignment_rows = graph.nodes[slot_rows[0]['child']]['rows']
    # The native Q renderer reads the requested setting from its overlay
    # parameters. That field moves between bodies even when slot roots agree.
    from tools.bringup.locators.corpus import Corpus
    from tools.bringup.locators import menu_scenes, menu_notices
    corpus = Corpus(firmware.firmware_id)
    view, entry, _ = menu_scenes.callback_entry(corpus, menu_scenes.SCENES['Q_ASSIGNMENT'])
    instructions = view.instructions(entry, 52)
    menu_notices.require(menu_notices.pairs(instructions[:2]), [('push', '{fp, lr}'), ('add', 'fp, sp, #4')])
    parameters = menu_notices.wide(instructions[2:4], 'r3')
    menu_notices.require(menu_notices.pairs(instructions[4:5]), [('ldr', 'r2, [r3]')])
    # X30 encodes the low half with MOV (0x394), X70 with MOVW;
    # both may extend it with MOVT before the checked parameter load.
    if (parameters != firmware.symbol('ov48u_notification_parameters') or
            instructions[5].mnemonic not in ('mov', 'movw') or
            not instructions[5].op_str.startswith('r3, #')):
        raise StockInputError('Native Q assignment parameters differ from the selected symbol')
    offset = instructions[5].operands[1].imm
    index = 6
    if instructions[index].mnemonic == 'movt':
        if not instructions[6].op_str.startswith('r3, #'):
            raise StockInputError('Native Q assignment offset high word uses a different register')
        offset |= instructions[6].operands[1].imm << 16
        index += 1
    menu_notices.require(menu_notices.pairs(instructions[index:index+1]), [('ldr', 'r3, [r2, r3]')])
    index += 1
    setting_base = 0
    while instructions[index].mnemonic == 'sub' and instructions[index].op_str.startswith('r3, r3, #'):
        setting_base += instructions[index].operands[2].imm
        index += 1
    menu_notices.require(menu_notices.pairs(instructions[index:index+2]),
        [('cmp', 'r3, #0xf'), ('ldrls', 'pc, [pc, r3, lsl #2]')])
    if setting_base != settings[0] or settings != list(range(setting_base, setting_base+16)):
        raise StockInputError('Native Q assignment switch differs from the selected slot settings')
    from tools import firmware_registry
    for module in (menu_scenes, menu_notices, menu_scenes.menu_layout):
        path = Path(module.__file__)
        firmware.inputs[str(path.relative_to(firmware_registry.ROOT))] = sha256(path.read_bytes()).hexdigest()
    debug = {row['name']: row['event'] for row in firmware.fact('debug_keys')}
    if any(name not in debug for name in ('UP', 'DOWN', 'LEFT', 'RIGHT')):
        raise StockInputError('Native Q/Fn directional keys unavailable')
    view_root = firmware.menu_roots['fn_view_root']
    if not isinstance(view_root, int) or not 0 <= view_root < len(graph.roots) or graph.roots[view_root]:
        raise StockInputError('Native Fn view contract must name a verified empty menu root')
    constants = dict(FN_VIEW_ROOT=view_root, Q_SCENE=q[0], Q_CODES=count(q[2]), Q_ROWS=len(qrows), FN_ROWS=len(fnrows), FN_CODES=count(fn[2]),
        FN_BUTTONS=len(button_rows), FN_ROOT=fnroot, FN_SETTING=fn[2],
        Q_ASSIGNMENT_ROWS=len(assignment_rows), Q_ASSIGNMENT_CODES=count(first[2]),
        Q_ASSIGNMENT_OFFSET=offset,
        Q_EDITOR_ROOT=editor_root, KEY_UP=debug['UP'], KEY_DOWN=debug['DOWN'],
        KEY_LEFT=debug['LEFT'], KEY_RIGHT=debug['RIGHT'])
    constants.update(frame_packet(firmware))
    constants['FN_POPUP_MIN_ROOT'] = native_popup_floor(firmware, corpus, q[0])
    constants.update({'Q_SLOT_ROOT_' + str(i): root for i, root in enumerate(roots)})
    if len(set(settings))!=len(settings):
        raise StockInputError('Native Q slot setting identities overlap')
    constants.update({'Q_SLOT_SETTING_' + str(i): setting for i, setting in enumerate(settings)})
    return constants, fields


def generate(out, firmware_id):
    firmware = StockInputs(firmware_id)
    constants, fields = contract(firmware)
    # Hook witnesses use canonical X70 root slots independently of the native
    # runtime roots. Derive both from the same checked stock-table contract.
    source = firmware if firmware_id == 'x70-110' else StockInputs('x70-110')
    source_constants = constants if source is firmware else contract(source)[0]
    if tuple(source_constants[name] for name in (
            'FRAME_ACTION_OFFSET', 'FRAME_ARGUMENT_OFFSET', 'FRAME_MODIFIERS_OFFSET')) != (0, 4, 8):
        raise StockInputError('Canonical X70 consumed-input packet layout changed')
    if source_constants['FN_POPUP_MIN_ROOT'] != 0x80:
        raise StockInputError('Canonical X70 native popup boundary changed')
    constants['FN_ROOT_SOURCE'] = source_constants['FN_ROOT']
    constants['FN_VIEW_ROOT_SOURCE'] = source_constants['FN_VIEW_ROOT']
    constants.update({f'Q_SLOT_ROOT_{i}_SOURCE': source_constants[f'Q_SLOT_ROOT_{i}']
                      for i in range(16)})
    firmware.inputs.update(source.inputs)
    out.mkdir(parents=True, exist_ok=True)
    (out / 'qfn_native_target.h').write_text(
        '/* Generated from located native Q/Fn tables and the selected slot contract. */\n'
        '#ifndef QFN_NATIVE_TARGET_H\n#define QFN_NATIVE_TARGET_H\n'
        + ''.join(f'#define QFN_NATIVE_{name} {value:#x}u\n' for name, value in constants.items())
        + '#define QFN_NATIVE_SLOT_FIELDS(X) ' + ' '.join(
            f'X({i}, QFN_NATIVE_Q_SLOT_ROOT_{i})' for i in range(16)) + '\n'
        + '#define QFN_NATIVE_SLOT_SETTINGS(X) ' + ' '.join(
            f'X({i}, QFN_NATIVE_Q_SLOT_SETTING_{i})' for i in range(16)) + '\n'
        + '#define QFN_NATIVE_FUNCTION_FIELDS(X) ' + ' '.join(
            f'X({i}, {field})' for i, field in enumerate(fields)) + '\n#endif\n')
    return firmware.inputs


if __name__ == '__main__':
    run_generator(generate)
