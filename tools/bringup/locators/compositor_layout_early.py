"""Checked display and VGLIB layout of the EXR II bodies with the earlier VGLIB.

`compositor_layout` proves the later layout by comparing whole X70 bodies. The
earlier generation keeps the display register code and the render task's shape,
with these differences, each checked here from the stock instructions:

- a display input context is 0x234 bytes and ends before the later layout's
  output width and height;
- the render state has five stages of two buffers at its own offsets, keeps the
  stage sizes itself, and has no surface-dimension table;
- the render commands are 0x5800 to 0x5802, and live view uses sources 7 and 9.

This proves static relationships only: not latch timing or runtime behavior.
"""
from hashlib import sha256
import struct

from . import compositor_layout as later
from .corpus import Corpus
from .instruction_contract import matched_routine


INPUT_STRIDE = 0x234
STAGES = 5
FIELDS = dict(transition_active=0x3c, transition_count=0x44, transitions=0x48,
              completion_status=0x4c, stage_dimensions=0x54, requested_source=0x90,
              current_source=0x94, surfaces=0xa4, surface_objects=0xcc,
              overlay_surface=0xf4, overlay_object=0xf8, display_waiters=0x11c,
              display_waiters_end=0x134, current_buffer=0x164)
UPDATE_COMMAND, START_COMMAND = 0x5802, 0x5800
LIVE_VIEW_SOURCES = (7, 9)
STAGE_DIMENSIONS = ((640, 480), (320, 240), (960, 544), (640, 480), (1280, 720))
OBJECT_BUFFER = 0x1c

# X70 routine: (entry, size, scalar fields, masked words). The masked words are
# three-operand immediates or jump-table addresses; `_task` and `_packet_alpha`
# check their target values.
STRIDE = {INPUT_STRIDE}
ROUTINES = {
    'display_set_item_configuration': (0x962668, 0x50, {}, ()),
    'display_write_range_packet': (0x9626b8, 0x138, {0x38: ('mov', 'r5', STRIDE)},
                                   (0xe8, 0xec, 0xf0, 0xf4)),
    'display_set_range_enabled': (0x9627f0, 0xf4, {0x5c: ('mov', 'r5', STRIDE)}, ()),
    'display_adjust_coordinates': (0x961230, 0xb4, {0x10: ('mov', 'ip', STRIDE)}, ()),
    'display_write_group_options': (0x9628e4, 0xdc, {0x20: ('mov', 'r4', STRIDE)}, ()),
    'render_dispatch_transition': (0x9728c0, 0xb8, {}, ()),
    'render_next_buffer': (0x972a24, 0x34, {0x10: ('ldrb', 'r0', {FIELDS['current_buffer']})}, ()),
    'vglib_task': (0x973008, 0x1a8, {
        0x2c: ('mov', 'r0', {0x48}), 0x60: ('cmp', 'r3', {START_COMMAND}),
        0x6c: ('str', 'r0', {FIELDS['current_source']}),
        0x70: ('str', 'r0', {FIELDS['requested_source']}),
        0x88: ('str', 'r3', {0x104}), 0xe4: ('str', 'r3', {0x104}),
        0x138: ('str', 'r0', {FIELDS['requested_source']}),
        0x140: ('strb', 'r0', {0x165})}, (0x24, 0x28, 0x54, 0x12c, 0x144)),
}


def _code(view, entry):
    return [ins for lo, hi in view.function_ranges(entry) for ins in view.instructions(lo, hi - lo)]


def _routines(target):
    found = {}
    for name, (entry, size, scalars, masked) in ROUTINES.items():
        address, proof = matched_routine(target, target.regions, entry, size,
                                         scalar_fields=scalars, masked_words=masked)
        if target.function_ranges(address)[0][0] != address:
            raise ValueError(name + ' does not start a complete function')
        found[name] = dict(proof, source_entry=entry)
    return found


def _wide(low, high):
    """The constant a MOVW or MOV-immediate and MOVT pair builds, else None."""
    if (low.mnemonic not in ('movw', 'mov') or high.mnemonic != 'movt'
            or later._reg(low) != later._reg(high)
            or later._imm(low) is None or later._imm(high) is None):
        return None
    return (later._imm(low) & 0xffff) | (later._imm(high) << 16)


def _once(rows, description):
    if len(rows) != 1:
        raise ValueError(f'{description}: {len(rows)} sequences; one is required')
    return rows[0]


def _windows(code, *patterns):
    """Every run of instructions matching (mnemonic, operands or None) patterns."""
    return [code[start:start + len(patterns)] for start in range(len(code) - len(patterns) + 1)
            if all(ins.mnemonic == mnemonic and (operands is None or ins.op_str == operands)
                   for ins, (mnemonic, operands) in zip(code[start:], patterns))]


def _task(view, entry, render_base):
    """The render task's state fields and its three command tables."""
    code = _code(view, entry)
    by_address = {ins.address: ins for ins in code}
    for offset, operands in {0x28: 'r6, r3, #0x104', 0x12c: 'r0, r4, #0x14c',
                             0x144: f'r0, r4, #{FIELDS["display_waiters"]:#x}'}.items():
        ins = by_address[entry + offset]
        if (ins.mnemonic, ins.op_str) != ('add', operands):
            raise ValueError(f'Render task state address at +{offset:#x} differs')
    bases = [row for row in view.constants(entry, 0x1a8) if row['value'] == render_base]
    if [row['register'] for row in bases] != ['r3']:
        raise ValueError('Render task does not bind its state to the checked base')
    commands = [view.instructions(entry + offset, 4)[0] for offset in (0x24, 0x54)]
    if [(ins.mnemonic, ins.op_str) for ins in commands] != [('movw', 'r5, #0x5801'),
                                                            ('movw', 'r2, #0x5802')]:
        raise ValueError('Render task commands differ')
    tables = []
    for low, high, store in zip(code, code[1:], code[2:]):
        if store.mnemonic == 'str' and store.op_str == f'r0, [r4, #{FIELDS["transitions"]:#x}]':
            tables.append(_wide(low, high))
    if len(tables) != 3 or None in tables:
        raise ValueError('Render task does not install three transition tables')
    result = {}
    # The code tests start, stop and update in this order of installs.
    for name, table, command in zip(('start', 'stop', 'update'), tables,
                                    (START_COMMAND, 0x5801, UPDATE_COMMAND)):
        raw = view.read(table, 12)
        first = struct.unpack('<3I', raw)
        if first[:2] != (command, 0) or view.function_ranges(first[2])[0][0] != first[2]:
            raise ValueError(f'Render task {name} transition row differs')
        result[name] = dict(address=table, command=command, action=first[2], action_slot=8,
                            record_stride=12, row_sha256=sha256(raw).hexdigest())
    if view.words(result['update']['address'] + 12, 3) != (0xffffffff, 0xffffffff, 0):
        raise ValueError('Render task update table has more than one row')
    return result


def _action(view, entry, render_base, next_buffer):
    """The update action's source mapping, surface rows and waiter retirement."""
    code = _code(view, entry)
    f = FIELDS
    load = _once([run for run in _windows(
        code, ('movw', None), ('movt', None), ('ldr', f'r4, [r3, #{f["requested_source"]:#x}]'),
        ('ldr', f'r0, [r3, #{f["current_source"]:#x}]'), ('cmp', 'r4, r0'), ('beq', None),
        ('cmp', f'r4, #{LIVE_VIEW_SOURCES[0]}'), ('beq', None),
        ('cmp', f'r4, #{LIVE_VIEW_SOURCES[1]}'), ('beq', None))
        if _wide(*run[:2]) == render_base], 'Update action requested/current source')
    shown = _once([run for run in _windows(
        code, ('movw', None), ('movt', None), ('ldr', f'r3, [r3, #{f["current_source"]:#x}]'),
        ('cmp', f'r3, #{LIVE_VIEW_SOURCES[0]}'), ('beq', None),
        ('cmp', f'r3, #{LIVE_VIEW_SOURCES[1]}'), ('beq', None))
        if _wide(*run[:2]) == render_base], 'Update action live-view sources')

    # Both sources pass through the stage index before the action manages a stage.
    mapped = _once(_windows(code, ('mov', 'r0, r4'), ('bl', None), ('mov', 'r6, r0'),
                            ('cmp', 'r0, r5'), ('beq', None), ('mov', 'r1, #1'), ('bl', None)),
                   'Update action stage selection')
    stage_index, manage = mapped[1].operands[0].imm, mapped[6].operands[0].imm

    # surfaces[stage][buffer] and surface_objects[stage][buffer] of the drawn frame.
    surface = _once([run for run in _windows(
        code, ('bl', None), ('movw', None), ('movt', None), ('add', 'r0, r0, r6, lsl #1'),
        ('add', 'r3, r3, r0, lsl #2'), ('ldr', f'r0, [r3, #{f["surfaces"]:#x}]'), ('bl', None))
        if run[0].operands[0].imm == next_buffer and _wide(*run[1:3]) == render_base],
        'Update action surface row')
    dimensions = _once(_windows(
        code, ('add', f'r3, r6, #{f["stage_dimensions"] // 4 - 1:#x}'), ('add', 'r3, r4, r3, lsl #2'),
        ('ldrh', 'r1, [r3, #4]'), ('ldrh', 'r2, [r3, #6]'), ('lsl', 'r5, r6, #1'),
        ('add', 'r0, r5, r0'), ('add', 'r3, r4, r0, lsl #2'),
        ('ldr', f'r3, [r3, #{f["surfaces"]:#x}]'), ('add', 'r0, r4, r0, lsl #2'),
        ('ldr', f'r0, [r0, #{f["surface_objects"]:#x}]')), 'Update action stage dimensions')
    shown_object = _once(_windows(
        code, ('add', f'r2, r4, #{f["stage_dimensions"]:#x}'), ('add', 'r0, r5, r0'),
        ('add', 'r4, r4, r0, lsl #2'), ('ldr', f'r3, [r4, #{f["surface_objects"]:#x}]'),
        ('add', 'r0, r2, r6, lsl #2'), ('ldr', f'r1, [r3, #{OBJECT_BUFFER:#x}]')),
        'Update action displayed object')
    flip = _once(_windows(
        code, ('ldrb', f'r2, [r3, #{f["current_buffer"]:#x}]'), ('add', 'r2, r2, #1'), ('uxtb', 'r2, r2'),
        ('strb', f'r2, [r3, #{f["current_buffer"]:#x}]'), ('cmp', 'r2, #1')), 'Update action buffer flip')

    end = _once([run for run in _windows(
        code, ('movw', None), ('movt', None), ('mov', 'r5, r4'), ('movw', None), ('movt', None),
        ('str', f'r3, [r5, #{f["display_waiters_end"]:#x}]!')) if _wide(*run[:2]) == render_base],
        'Update action waiter end')
    loop = _once(_windows(
        code, ('add', f'r4, r4, #{f["display_waiters"]:#x}'), ('mov', 'r6, #0'), ('ldr', 'r3, [r4], #4'),
        ('cmp', 'r3, #0'), ('beq', None), ('str', 'r6, [r4, #-4]'), ('blx', 'r3'), ('cmp', 'r4, r5'),
        ('bne', None)), 'Update action waiter loop')
    if loop[4].operands[0].imm != loop[7].address or loop[8].operands[0].imm != loop[2].address:
        raise ValueError('Update action waiter loop branches differ')
    span = [ins for ins in code if end[-1].address < ins.address < loop[0].address]
    if len(span) * 4 != loop[0].address - end[-1].address - 4:
        raise ValueError('Update action waiter end and loop are not one code path')
    for ins in span:
        written = {ins.reg_name(reg) for reg in ins.regs_access()[1]}
        if written & {'r4', 'r5'} or ('pc' in written and ins.mnemonic != 'bl'):
            raise ValueError('Update action changes its waiter range before the loop')
    reset = _once([run for run in _windows(
        code, ('movw', None), ('movt', None), ('mov', 'r4, #0'),
        ('str', f'r4, [r3, #{f["completion_status"]:#x}]')) if _wide(*run[:2]) == render_base],
        'Update action completion reset')
    return dict(render_stage_index=stage_index, render_manage_surface=manage,
                sites=dict(sources=load[2].address, live_view=shown[2].address,
                           surface=surface[5].address, dimensions=dimensions[2].address,
                           displayed_object=shown_object[3].address, buffer_flip=flip[3].address,
                           waiter_end=end[-1].address, waiter_loop=loop[0].address,
                           completion_reset=reset[-1].address))


def _stage_index(view, entry):
    """The complete source-to-stage mapping: conditional moves, no table."""
    expected = [('cmp', 'r0, #5'), ('moveq', 'r0, #2'), ('beq', None), ('cmp', 'r0, #6'),
                ('moveq', 'r0, #4'), ('beq', None), ('cmp', 'r0, #3'), ('movne', 'r0, #0'),
                ('moveq', 'r0, #1')]
    code = _code(view, entry)
    run = _once(_windows(code, *expected), 'Stage index mapping')
    if run[0] is not code[2] or len(code) != 14 or any(
            run[at].operands[0].imm != code[11].address for at in (2, 5)):
        raise ValueError('Stage index has other paths')
    return {5: 2, 6: 4, 3: 1, 'other': 0}


def _surfaces(view, manage, start_action, render_base):
    """The stage sizes, from the start action that stores them and the manager's constants."""
    stores, registers, base = {}, {}, None
    code = _code(view, start_action)
    for low, high in zip(code, code[1:]):
        if _wide(low, high) == render_base and later._reg(low) == 'r4':
            base = high.address
            break
    if base is None:
        raise ValueError('Render start action does not address the render state')
    for ins in code:
        if ins.address <= base:
            continue
        if ins.mnemonic == 'bl':
            break
        if ins.mnemonic == 'mov' and later._imm(ins) is not None:
            registers[later._reg(ins)] = later._imm(ins)
        elif ins.mnemonic == 'strh':
            memory = ins.operands[1].mem
            if ins.reg_name(memory.base) != 'r4' or memory.index:
                raise ValueError('Render start action stores a size outside its state')
            stores[memory.disp] = registers[later._reg(ins)]
    first = FIELDS['stage_dimensions']
    if sorted(stores) != list(range(first, first + STAGES * 4, 2)):
        raise ValueError('Render start action does not store five stage sizes')
    sizes = tuple((stores[first + stage * 4], stores[first + stage * 4 + 2]) for stage in range(STAGES))
    if sizes != STAGE_DIMENSIONS:
        raise ValueError('Render stage sizes differ')

    code = _code(view, manage)
    dispatch = _once(_windows(code, ('cmp', f'r5, #{STAGES - 1}'), ('ldrls', 'pc, [pc, r5, lsl #2]')),
                     'Surface manager stage dispatch')[1]
    starts = {ins.address: index for index, ins in enumerate(code)}
    for stage, destination in enumerate(view.words(dispatch.address + 8, STAGES)):
        block = code[starts[destination]:]
        if stage == 3:
            # The overlay stage creates its extra surface before its own pair.
            width, height = _once(_windows(code, ('mov', 'r0, #0x280'), ('mov', 'r1, #0x1e0')),
                                  'Overlay surface size')
            created = later._imm(width), later._imm(height)
        else:
            created = later._imm(block[1]), later._imm(block[0])
            if [later._reg(ins) for ins in block[:2]] != ['r7', 'r8']:
                raise ValueError('Surface manager stage size construction differs')
        if created != sizes[stage]:
            raise ValueError(f'Surface manager and render state disagree on stage {stage}')
    # The creation loop's address tables: two buffers per stage and one allocation.
    loop = _once(_windows(code, ('lsl', 'r2, r5, #3'), ('sub', 'r6, r2, #4'), ('add', 'r6, r3, r6')),
                 'Surface manager buffer table')
    at = starts[loop[0].address]
    buffers = _wide(code[at - 2], code[at - 1])
    load = _once(_windows(code, ('movw', None), ('movt', None), ('ldr', 'r5, [r3, r5, lsl #2]')),
                 'Surface manager allocation table')
    allocations = _wide(*load[:2])
    pool = next((ins for ins in code[at:] if ins.mnemonic == 'ldr' and ins.op_str.startswith('r4, [pc')), None)
    rows = {row['value'] for row in view.constants(pool.address, 4)} if pool else set()
    if buffers is None or allocations is None or rows != {render_base + FIELDS['surfaces']}:
        raise ValueError('Surface manager does not fill the render-state surface rows')
    pair = _once(_windows(code, ('str', 'r4, [sp]'),
                          ('add', f'r2, r4, #{FIELDS["surface_objects"] - FIELDS["surfaces"]:#x}')),
                 'Surface manager object row')
    records = [dict(width=width, height=height, buffers=list(view.words(buffers + stage * 8, 2)),
                    allocation=view.words(allocations + stage * 4, 1)[0])
               for stage, (width, height) in enumerate(sizes)]
    raw = view.read(buffers, STAGES * 8) + view.read(allocations, STAGES * 4)
    return dict(count=STAGES, dimensions=dict(render_state_offset=first, stride=4),
                buffers=buffers, allocations=allocations, records=records,
                sha256=sha256(raw).hexdigest(), object_row_site=pair[1].address)


def _packet_alpha(view, entry):
    """The range packet's alpha dispatch: window index to alpha byte."""
    code = _code(view, entry)
    dispatch = _once(_windows(code, ('ldrls', 'pc, [pc, r2, lsl #2]')), 'Range packet alpha dispatch')[0]
    destinations = view.words(dispatch.address + 8, 4)
    for index, destination in enumerate(destinations):
        store = [ins for ins in code if ins.address == destination]
        if len(store) != 1 or (store[0].mnemonic, store[0].op_str) != ('strb', f'r3, [r4, #{8 + index}]'
                                                                      if 8 + index < 10 else
                                                                      f'r3, [r4, #{8 + index:#x}]'):
            raise ValueError('Range packet alpha index-to-byte mapping differs')
    return dict(address=dispatch.address + 8, index_to_offset=[8, 9, 10, 11])


def locate_views(source, target):
    display = _routines(target)
    render = {name: display.pop(name) for name in
              ('render_dispatch_transition', 'render_next_buffer', 'vglib_task')}
    entries = {name: row['address'] for name, row in {**display, **render}.items()}
    # The snapshot body differs from X70's, so its committed peer names it.
    _, saver = later._peer_entry(source, target.entry['id'], 'display_save_context')
    entries['display_save_context'] = saver
    display['display_save_context'] = later._pin(target, saver, 'Target display_save_context')

    source_apply, apply_entry = later._apply_entry(source, target)
    contexts = later._display_contexts(target, apply_entry, input_stride=INPUT_STRIDE)
    used_fields = later._display_fields(target, entries, input_stride=INPUT_STRIDE)
    apply_fields = later._apply_graphics_fields(target, apply_entry)
    if apply_fields != later._apply_graphics_fields(source, source_apply):
        raise ValueError('Display apply source and target snapshot consumption differs')
    snapshot = later._saved_window_fields(target, entries)
    alpha = _packet_alpha(target, entries['display_write_range_packet'])
    source_pin = later._pin(source, source_apply, 'Source display apply')
    apply_pin = later._pin(target, apply_entry, 'Target display apply')
    publication = later._publication_proof(source, target, source_apply, apply_entry, source_pin, apply_pin)

    next_buffer = entries['render_next_buffer']
    render_base = _once([row['value'] for row in target.constants(next_buffer, 0x34)
                         if row['register'] == 'r3'], 'Render state base')
    dispatch = later._dispatch_contract(target, entries['render_dispatch_transition'], render_base)
    if (dispatch['transition_table_offset'], dispatch['transition_count_offset']) != (
            FIELDS['transitions'], FIELDS['transition_count']):
        raise ValueError('Render dispatcher fields differ')
    transitions = _task(target, entries['vglib_task'], render_base)
    action = _action(target, transitions['update']['action'], render_base, next_buffer)
    surfaces = _surfaces(target, action['render_manage_surface'], transitions['start']['action'], render_base)
    functions = dict(entries, display_apply_saved_state=apply_entry,
                     vglib_update_display_surfaces=transitions['update']['action'],
                     render_stage_index=action['render_stage_index'],
                     render_manage_surface=action['render_manage_surface'])
    return dict(
        firmware_id=target.entry['id'], firmware_sha256=target.entry['source']['sha256'],
        layout='early', functions=functions,
        display=dict(banks=contexts['banks'], sites=contexts['sites'], used_fields=used_fields),
        snapshot_fields=dict(snapshot, alpha_table=alpha), apply_snapshot_fields=apply_fields,
        publication=publication,
        render=dict(base=render_base, fields=dict(FIELDS, object_buffer=OBJECT_BUFFER),
                    surface_stage_stride=8, surface_buffer_stride=4,
                    waiter_count=(FIELDS['display_waiters_end'] - FIELDS['display_waiters']) // 4,
                    offscreen_excluded_sources=list(LIVE_VIEW_SOURCES),
                    source_stages=_stage_index(target, action['render_stage_index']),
                    transitions=transitions, dispatch=dispatch, surfaces=surfaces,
                    sites=action['sites']),
        absent=dict(display_read_output_dimensions='the input context stores no output size',
                    render_surface_dimensions='the render state holds the stage sizes'),
        proofs=dict(display=display, render=render, display_apply=apply_pin,
                    render_functions={name: later._pin(target, functions[name], 'Target ' + name)
                                      for name in ('vglib_update_display_surfaces', 'render_stage_index',
                                                   'render_manage_surface')}),
        limits=('Static layout evidence from complete stock bodies. It binds neither the physical '
                'panel size nor panel latch timing.'))


def locate(firmware_id):
    if firmware_id not in later.EARLY_TARGETS:
        raise ValueError('The early compositor layout is not qualified for this body')
    return locate_views(Corpus(later.SOURCE), Corpus(firmware_id))
