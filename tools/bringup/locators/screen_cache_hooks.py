"""Checked call ABI used by the screen-cache display hooks.

The locator combines complete stock action and renderer bodies with the
native dimensions/surface table. It proves call-site argument placement and
the render-state fields read by the cache; it does not claim runtime timing.
"""
from collections import Counter
from hashlib import sha256
from pathlib import Path
import re
import struct

from . import compositor_layout
from .instruction_contract import matched_routine


ROOT = Path(__file__).resolve().parents[3]
SOURCE = compositor_layout.SOURCE
# Each target also needs an independently checked frame-hook ABI.
TARGETS = frozenset({'xe2-411', 'xe2s-111', 'x30-103', 'x100t-111', 'xt10-131', 'xt1-552'})
DIMENSION_RECORDS = 6
DIMENSION_STRIDE = 0x10
OBJECT_BUFFER_OFFSET = 0x1c
SURFACE_ARRAY_OFFSET = 0x90
OBJECT_ARRAY_OFFSET = 0xc0
SPECIAL_SURFACE_OFFSET = 0xf0
SPECIAL_OBJECT_OFFSET = 0xf4
VIEWPORT_PARAMETER_OFFSET = 0x148
EGL_DISPLAY_OFFSET = 0x84


def _code(view, entry):
    ranges = tuple(view.function_ranges(entry))
    return ranges, [ins for lo, hi in ranges for ins in view.instructions(lo, hi - lo)]


def _pin(view, entry, label):
    ranges = tuple(view.function_ranges(entry))
    if (not ranges or ranges[0][0] != entry
            or any(lo >= hi for lo, hi in ranges)
            or any(left[1] > right[0] for left, right in zip(ranges, ranges[1:]))):
        raise ValueError(label + ' has no complete ordered body')
    raw = b''.join(view.read(lo, hi - lo) for lo, hi in ranges)
    return dict(entry=entry, ranges=[list(row) for row in ranges], size=len(raw),
                sha256=sha256(raw).hexdigest())


def _reg(ins, index=0):
    if len(ins.operands) <= index or ins.operands[index].type != 1:
        return None
    return ins.reg_name(ins.operands[index].reg)


def _imm(ins, index=1):
    if len(ins.operands) <= index or ins.operands[index].type != 2:
        return None
    return ins.operands[index].imm


def _pair_value(code, index, register):
    if index + 1 >= len(code):
        return None
    low, high = code[index:index + 2]
    if (low.mnemonic != 'movw' or high.mnemonic != 'movt'
            or _reg(low) != register or _reg(high) != register):
        return None
    return _imm(low) | (_imm(high) << 16)


def _has_sequence(code, pattern):
    size = len(pattern)
    return any(all(ins.mnemonic == mnemonic and ins.op_str == operands
                   for ins, (mnemonic, operands) in zip(code[start:start + size], pattern))
               for start in range(len(code) - size + 1))


def _expected_sequence(code, call_index, pattern, label):
    if call_index < len(pattern):
        raise ValueError(label + ' argument sequence is truncated')
    actual = code[call_index - len(pattern):call_index]
    if not all(ins.mnemonic == mnemonic and ins.op_str == operands
               for ins, (mnemonic, operands) in zip(actual, pattern)):
        raise ValueError(label + ' call argument sequence differs')
    return actual


def _write_registers(ins):
    return {ins.reg_name(reg) for reg in ins.regs_access()[1]}


def _last_register_writer(code, stop_index, register):
    for index in range(stop_index - 1, -1, -1):
        if register in _write_registers(code[index]):
            return index, code[index]
    raise ValueError('Missing native argument register ' + register)


def _constants(view, entry):
    ranges = tuple(view.function_ranges(entry))
    return list(view.constants(entry, sum(hi - lo for lo, hi in ranges)))


def _dimension_table(view, action_entry, surface_table):
    expected = [(row['width'], row['height']) for row in surface_table['records']]
    if len(expected) != DIMENSION_RECORDS:
        raise ValueError('Native surface table does not contain six dimension rows')
    candidates = set()
    for constant in _constants(view, action_entry):
        address = constant['value']
        try:
            raw = view.read(address, DIMENSION_RECORDS * DIMENSION_STRIDE)
        except ValueError:
            continue
        rows = [struct.unpack_from('<HH', raw, index * DIMENSION_STRIDE)
                for index in range(DIMENSION_RECORDS)]
        if rows == expected:
            candidates.add(address)
    if len(candidates) != 1:
        raise ValueError('VGLIB action does not uniquely reference the native six-row dimensions table')
    address = next(iter(candidates))
    raw = view.read(address, DIMENSION_RECORDS * DIMENSION_STRIDE)
    return dict(address=address, count=DIMENSION_RECORDS, stride=DIMENSION_STRIDE,
                fields=dict(width=0, height=2),
                records=[dict(width=width, height=height) for width, height in expected],
                size=len(raw), sha256=sha256(raw).hexdigest())


def _frame_renderer_contract(view, entry, render_base):
    ranges, code = _code(view, entry)
    # The fourth argument (surface) is kept in one callee-saved register:
    # X70/XE2 r8, X30 sl (its register allocation differs).
    surface_registers = {_reg(ins) for ins in code[:12]
                         if ins.mnemonic == 'mov' and _reg(ins, 1) == 'r3'
                         and _reg(ins) in ('r4', 'r5', 'r6', 'r7', 'r8', 'sb', 'sl')}
    # fp points at the saved lr, so [fp, #4] is the fifth (stack) argument:
    # X70 saves eight registers (fp = sp + 0x1c), X-T1 5.52 seven (sp + 0x18).
    pushed = [code[0].reg_name(operand.reg) for operand in code[0].operands] if code else []
    if (len(code) < 16 or code[0].mnemonic != 'push'
            or pushed[-2:] != ['fp', 'lr']
            or code[1].mnemonic != 'add'
            or code[1].op_str != f'fp, sp, #{4 * (len(pushed) - 1):#x}'
            or len(surface_registers) != 1):
        raise ValueError('render_stage_frame does not preserve its fourth argument and stack frame')
    surface_register, = surface_registers
    bases = []
    for index, ins in enumerate(code[:-1]):
        value = _pair_value(code, index, _reg(ins)) if ins.mnemonic == 'movw' else None
        if value == render_base:
            bases.append((index, _reg(ins)))
    state_registers = {register for _, register in bases}
    if not state_registers:
        raise ValueError('render_stage_frame has no checked render-state base')

    viewport_calls = []
    for index in range(len(code) - 3):
        mov_id, count, pointer, call = code[index:index + 4]
        if (mov_id.mnemonic == 'movw' and _reg(mov_id) == 'r0' and _imm(mov_id) == 0x1121
                and count.mnemonic == 'mov' and _reg(count) == 'r1' and _imm(count) == 4
                and pointer.mnemonic == 'add' and _reg(pointer) == 'r2'
                and _reg(pointer, 1) in state_registers
                and _imm(pointer, 2) == VIEWPORT_PARAMETER_OFFSET
                and call.mnemonic == 'bl'):
            _assert_state_pair(code, index + 2, render_base, _reg(pointer, 1))
            viewport_calls.append((pointer, call))
    if len(viewport_calls) != 1:
        raise ValueError('render_stage_frame viewport-parameter input is missing or ambiguous')

    copy_calls = []
    for index in range(len(code) - 3):
        display, surface, object_arg, call = code[index:index + 4]
        if (display.mnemonic == 'ldr' and _reg(display) == 'r0'
                and display.operands[1].type == 3
                and display.reg_name(display.operands[1].mem.base) in state_registers
                and display.operands[1].mem.disp == EGL_DISPLAY_OFFSET
                and surface.mnemonic == 'mov' and _reg(surface) == 'r1'
                and _reg(surface, 1) == surface_register
                and object_arg.mnemonic == 'ldr' and _reg(object_arg) == 'r2'
                and object_arg.op_str == 'r2, [fp, #4]'
                and call.mnemonic == 'bl'):
            _assert_state_pair(code, index, render_base,
                               display.reg_name(display.operands[1].mem.base))
            copy_calls.append((display, surface, object_arg, call))
    if len(copy_calls) != 1:
        raise ValueError('render_stage_frame EGL display/surface/object arguments differ')
    return dict(entry=entry, ranges=[list(row) for row in ranges],
                body=_pin(view, entry, 'render_stage_frame'),
                render_state_base=render_base,
                viewport_parameter=VIEWPORT_PARAMETER_OFFSET,
                egl_display=EGL_DISPLAY_OFFSET,
                egl_copy_arguments=['render_state.egl_display', 'surface_arg_r3', 'stack_arg_5'],
                sites=dict(viewport_pointer=viewport_calls[0][0].address,
                           egl_display=copy_calls[0][0].address,
                           surface_argument=copy_calls[0][1].address,
                           stack_argument=copy_calls[0][2].address,
                           egl_copy_call=copy_calls[0][3].address))


def _find_frame_entry(view, action_entry, source_frame_entry, render_base):
    _, action = _code(view, action_entry)
    calls = Counter(ins.operands[0].imm for ins in action
                    if ins.mnemonic == 'bl' and ins.operands
                    and ins.operands[0].type == 2)
    candidates = []
    for entry, count in calls.items():
        if count != 5:
            continue
        try:
            contract = _frame_renderer_contract(view, entry, render_base)
        except (ValueError, IndexError):
            continue
        candidates.append((entry, contract))
    if view.entry['id'] == SOURCE:
        if len(candidates) != 1 or candidates[0][0] != source_frame_entry:
            raise ValueError('X70 action does not uniquely call its checked render_stage_frame body five times')
    elif len(candidates) != 1:
        raise ValueError('Target action has no unique five-call render_stage_frame candidate')
    return candidates[0]


def _table_pair_before(code, call_index, address, register, pattern):
    for index in range(call_index - len(pattern) - 1, -1, -1):
        if _pair_value(code, index, register) != address:
            continue
        start = index + 2
        if _has_sequence(code[start:call_index], pattern):
            return code[index], code[index + 1]
    raise ValueError('Callsite does not consume the checked native dimensions row')


def _assert_state_pair(code, call_index, render_base, register):
    index, writer = _last_register_writer(code, call_index, register)
    if index > 0 and _pair_value(code, index - 1, register) == render_base:
        return code[index - 1], writer
    raise ValueError('Callsite state-array root differs from compositor render-state proof')


def _call_indices(code, target):
    return [index for index, ins in enumerate(code)
            if ins.mnemonic == 'bl' and ins.operands and ins.operands[0].type == 2
            and ins.operands[0].imm == target]


def _frame_call_contract(view, action_entry, frame_entry, next_entry,
                         render_base, dimension_table):
    _, code = _code(view, action_entry)
    calls = _call_indices(code, frame_entry)
    if len(calls) != 5:
        raise ValueError('VGLIB action must contain exactly five render_stage_frame call sites')
    patterns = [
        [('add', 'r3, r0, #0x24'), ('ldr', 'r3, [r5, r3, lsl #2]'),
         ('add', 'r0, r0, #0x30'), ('ldr', 'r0, [r5, r0, lsl #2]'),
         ('str', 'r0, [sp]'), ('mvn', 'r0, #0')],
        [('add', 'r3, r0, #0x24'), ('ldr', 'r3, [r4, r3, lsl #2]'),
         ('add', 'r0, r0, #0x30'), ('ldr', 'r2, [r4, r0, lsl #2]'),
         ('str', 'r2, [sp]'), ('mov', 'r0, #0'), ('mov', 'r1, r5'), ('mov', 'r2, r6')],
        [('add', 'r3, r0, #0x2a'), ('ldr', 'r3, [r4, r3, lsl #2]'),
         ('add', 'r0, r0, #0x36'), ('ldr', 'r2, [r4, r0, lsl #2]'),
         ('str', 'r2, [sp]'), ('mov', 'r0, #3'), ('mov', 'r1, r6'), ('mov', 'r2, r7')],
        [('add', 'r3, r0, #0x24'), ('ldr', 'r3, [r4, r3, lsl #2]'),
         ('add', 'r0, r0, #0x30'), ('ldr', 'r2, [r4, r0, lsl #2]'),
         ('str', 'r2, [sp]'), ('mov', 'r0, #0'), ('mov', 'r1, r5'), ('mov', 'r2, r6')],
        [('ldr', 'r3, [r4, #0xf0]'), ('ldr', 'r0, [r4, #0xf4]'),
         ('str', 'r0, [sp]'), ('mov', 'r0, #3')],
    ]
    dim_patterns = [
        ('r3', [('lsl', 'r2, r4, #4'), ('add', 'r7, r3, r2'),
                ('ldrh', 'r1, [r3, r2]'), ('ldrh', 'r2, [r7, #2]')]),
        ('r3', [('ldrh', 'r5, [r3]'), ('ldrh', 'r6, [r3, #2]')]),
        ('r5', [('ldrh', 'r6, [r5, #0x30]'), ('ldrh', 'r7, [r5, #0x32]')]),
        ('r3', [('ldrh', 'r5, [r3]'), ('ldrh', 'r6, [r3, #2]')]),
        ('r5', [('ldrh', 'r1, [r5]'), ('ldrh', 'r2, [r5, #2]')]),
    ]
    stage_values = [-1, 0, 3, 0, 3]
    result = []
    for ordinal, call_index in enumerate(calls):
        sequence = patterns[ordinal]
        actual = _expected_sequence(code, call_index, sequence,
                                    f'render_stage_frame ordinal {ordinal + 1}')
        call = code[call_index]
        if call.operands[0].imm != frame_entry:
            raise ValueError('render_stage_frame call target differs')
        stage_index, stage_writer = _last_register_writer(code, call_index, 'r0')
        if ordinal == 0:
            if stage_writer.mnemonic != 'mvn' or _reg(stage_writer) != 'r0' or _imm(stage_writer) != 0:
                raise ValueError('render_stage_frame normal-stage argument differs')
        elif (stage_writer.mnemonic != 'mov' or _reg(stage_writer) != 'r0'
              or _imm(stage_writer) != stage_values[ordinal]):
            raise ValueError('render_stage_frame fixed-stage argument differs')
        dim_register, dim_pattern = dim_patterns[ordinal]
        _table_pair_before(code, call_index, dimension_table['address'],
                           dim_register, dim_pattern)
        if ordinal < 4:
            state_register = 'r5' if ordinal == 0 else 'r4'
            state_pair = _assert_state_pair(code, call_index, render_base, state_register)
            next_calls = [index for index in _call_indices(code, next_entry) if index < call_index]
            if not next_calls:
                raise ValueError('render_stage_frame surface index has no preceding native buffer selection')
            next_index = next_calls[-1]
            index_start = next((index for index in range(next_index + 1, call_index)
                                if code[index].mnemonic == 'add' and _reg(code[index]) == 'r3'
                                and _imm(code[index], 2) == (0x24 if ordinal in (0, 1, 3) else 0x2a)), None)
            if index_start is None:
                raise ValueError('render_stage_frame surface row index differs')
            if ordinal == 0:
                buffer_index = code[next_index + 1:index_start + 1]
                if not _has_sequence(buffer_index,
                                     [('lsl', 'r6, r4, #1'), ('add', 'r0, r6, r0')]):
                    raise ValueError('Normal render surface index omits selected stage and buffer')
                permitted_writers = {index for index in range(next_index + 1, index_start)
                                     if code[index].mnemonic == 'add'
                                     and code[index].op_str == 'r0, r6, r0'}
                writers = {index for index in range(next_index + 1, index_start)
                           if 'r0' in _write_registers(code[index])}
                if writers != permitted_writers or len(permitted_writers) != 1:
                    raise ValueError('Normal render buffer result is clobbered before surface indexing')
            elif any('r0' in _write_registers(ins)
                     for ins in code[next_index + 1:index_start]):
                raise ValueError('Render buffer result is clobbered before surface indexing')
            surface_word = 0x24 if ordinal in (0, 1, 3) else 0x2a
            object_word = 0x30 if ordinal in (0, 1, 3) else 0x36
            stage_bias = 6 if ordinal == 2 else 0
            if (surface_word - stage_bias) * 4 != SURFACE_ARRAY_OFFSET:
                raise ValueError('Surface array root no longer starts at render-state +0x90')
            if (object_word - stage_bias) * 4 != OBJECT_ARRAY_OFFSET:
                raise ValueError('Native-object array root no longer starts at render-state +0xc0')
            result.append(dict(ordinal=ordinal + 1, address=call.address,
                               stage_argument=stage_values[ordinal],
                               dimensions_row=('selected_stage' if ordinal == 0 else
                                               'row_3' if ordinal == 2 else 'row_0'),
                               surface_source=('surfaces[stage][buffer]' if ordinal == 0 else
                                               'surfaces[3][buffer]' if ordinal == 2 else
                                               'surfaces[0][buffer]'),
                               object_source=('surface_objects[stage][buffer]' if ordinal == 0 else
                                              'surface_objects[3][buffer]' if ordinal == 2 else
                                              'surface_objects[0][buffer]'),
                               surface_root_offset=SURFACE_ARRAY_OFFSET,
                               object_root_offset=OBJECT_ARRAY_OFFSET,
                               stack_argument='native_object_pointer',
                               state_base_sites=[state_pair[0].address, state_pair[1].address]))
        else:
            state_pair = _assert_state_pair(code, call_index, render_base, 'r4')
            result.append(dict(ordinal=ordinal + 1, address=call.address,
                               stage_argument=3, dimensions_row='row_0',
                               surface_source='special_surface', object_source='special_object',
                               surface_root_offset=SPECIAL_SURFACE_OFFSET,
                               object_root_offset=SPECIAL_OBJECT_OFFSET,
                               stack_argument='special_object_pointer',
                               state_base_sites=[state_pair[0].address, state_pair[1].address]))
    return result


def _configure_call_contract(view, action_entry, configure_entry, frame_entry,
                             next_entry, render_base, dimension_table):
    _, code = _code(view, action_entry)
    calls = _call_indices(code, configure_entry)
    if len(calls) != 5:
        raise ValueError('VGLIB action must contain exactly five vglib_configure_display call sites')
    patterns = [
        [('ldr', 'r3, [r5, r6, lsl #2]'), ('ldr', 'r2, [r3, #0x1c]'),
         ('uxtb', 'r8, r8'), ('str', 'r8, [sp]'), ('mov', 'r0, r4'),
         ('mov', 'r1, r7'), ('mov', 'r3, #0')],
        [('ldr', 'r3, [r4, r0, lsl #2]'), ('ldr', 'r2, [r3, #0x1c]'),
         ('uxtb', 'r8, r8'), ('str', 'r8, [sp]'), ('mov', 'r0, #0'),
         ('mov', 'r1, r5'), ('mov', 'r3, #1')],
        [('ldr', 'r3, [r4, r0, lsl #2]'), ('ldr', 'r2, [r3, #0x1c]'),
         ('uxtb', 'r6, r6'), ('str', 'r6, [sp]'), ('mov', 'r0, #3'),
         ('add', 'r1, r5, #0x30'), ('mov', 'r3, #0')],
        [('ldr', 'r3, [r4, r0, lsl #2]'), ('ldr', 'r2, [r3, #0x1c]'),
         ('uxtb', 'r7, r7'), ('str', 'r7, [sp]'), ('mov', 'r0, #0'),
         ('mov', 'r1, r5'), ('mov', 'r3, #1')],
        [('ldr', 'r3, [r4, r0, lsl #2]'), ('ldr', 'r2, [r3, #0x1c]'),
         ('uxtb', 'r6, r6'), ('str', 'r6, [sp]'), ('mov', 'r0, #5'),
         ('add', 'r1, r5, #0x50'), ('mov', 'r3, #0')],
    ]
    object_indices = [0x30, 0x30, 0x36, 0x30, 0x3a]
    option_registers = ['r8', 'r8', 'r6', 'r7', 'r6']
    frame_calls = _call_indices(code, frame_entry)
    if len(frame_calls) != 5:
        raise ValueError('Configure calls have no matching five-frame-call action')
    dimension_patterns = [
        None,
        ('r3', [('ldrh', 'r5, [r3]'), ('ldrh', 'r6, [r3, #2]')]),
        ('r5', [('ldrh', 'r6, [r5, #0x30]'), ('ldrh', 'r7, [r5, #0x32]')]),
        ('r3', [('ldrh', 'r5, [r3]'), ('ldrh', 'r6, [r3, #2]')]),
        ('r5', [('ldrh', 'r1, [r5]'), ('ldrh', 'r2, [r5, #2]')]),
    ]
    dimension_registers = ['r7', 'r5', 'r5', 'r5', 'r5']
    dimension_offsets = [None, 0, 0x30, 0, 0x50]
    result = []
    for ordinal, call_index in enumerate(calls):
        _expected_sequence(code, call_index, patterns[ordinal],
                           f'vglib_configure_display ordinal {ordinal + 1}')
        paired_frame_index = frame_calls[ordinal]
        if paired_frame_index >= call_index:
            raise ValueError('Configure call does not follow its frame result')
        ret_register = option_registers[ordinal]
        result_saved = [index for index in range(paired_frame_index + 1, call_index)
                        if code[index].mnemonic == 'mov' and _reg(code[index]) == ret_register
                        and _reg(code[index], 1) == 'r0']
        if len(result_saved) != 1:
            raise ValueError('Configure option is not the paired render_stage_frame result')
        saved_index = result_saved[0]
        uxtb_index = next((index for index in range(saved_index + 1, call_index)
                           if code[index].mnemonic == 'uxtb'
                           and _reg(code[index]) == ret_register
                           and _reg(code[index], 1) == ret_register), None)
        if uxtb_index is None or any(
                ret_register in _write_registers(ins)
                for ins in code[saved_index + 1:uxtb_index]):
            raise ValueError('Configure option register is not preserved from its frame result')
        if ordinal == 0:
            dimension_pattern = [('lsl', 'r2, r4, #4'), ('add', 'r7, r3, r2'),
                                 ('ldrh', 'r1, [r3, r2]'), ('ldrh', 'r2, [r7, #2]')]
            _table_pair_before(code, call_index, dimension_table['address'], 'r3', dimension_pattern)
            base_register = 'r5'
            object_index_pattern = [('add', 'r6, r6, r0'), ('add', 'r6, r6, #0x30')]
            if not _has_sequence(code[paired_frame_index + 1:call_index],
                                 object_index_pattern):
                raise ValueError('Normal configure native-object row is not selected by stage and buffer')
        else:
            table_register, table_pattern = dimension_patterns[ordinal]
            _table_pair_before(code, paired_frame_index, dimension_table['address'],
                               table_register, table_pattern)
            base_register = 'r4'
            row_register = dimension_registers[ordinal]
            row_offset = dimension_offsets[ordinal]
            if row_offset is None:
                raise ValueError('Unexpected dynamic dimension row')
            if row_offset == 0:
                pass
            elif not any(ins.mnemonic == 'add' and _reg(ins) == 'r1'
                         and _reg(ins, 1) == row_register and _imm(ins, 2) == row_offset
                         for ins in code[max(0, paired_frame_index - 20):call_index]):
                raise ValueError('Configure dimensions pointer does not select its table row')
        if ordinal != 0:
            next_calls = [index for index in _call_indices(code, next_entry)
                          if paired_frame_index < index < call_index]
            if not next_calls:
                raise ValueError('Configure native-object row has no preceding buffer selection')
            next_index = next_calls[-1]
            object_load = next((index for index in range(next_index + 1, call_index)
                                if code[index].mnemonic == 'ldr'
                                and code[index].op_str == 'r3, [r4, r0, lsl #2]'), None)
            if object_load is None:
                raise ValueError('Configure native-object array root differs')
            expected_index = ('add', f'r0, r0, #{object_indices[ordinal]:#x}')
            before_object_load = code[next_index + 1:object_load]
            writers = [ins for ins in before_object_load if 'r0' in _write_registers(ins)]
            if (len(writers) != 1 or writers[0].mnemonic != expected_index[0]
                    or writers[0].op_str != expected_index[1]):
                raise ValueError('Configure native-object buffer result is clobbered before indexing')
            if (object_load + 1 >= call_index
                    or code[object_load + 1].mnemonic != 'ldr'
                    or code[object_load + 1].op_str != 'r2, [r3, #0x1c]'):
                raise ValueError('Configure native-object pixel pointer does not use offset +0x1c')
        state_pair = _assert_state_pair(code, call_index, render_base, base_register)
        result.append(dict(ordinal=ordinal + 1, address=code[call_index].address,
                           stage_argument=('selected_stage' if ordinal == 0 else
                                            [0, 3, 0, 5][ordinal - 1]),
                           dimensions_row=('selected_stage' if ordinal == 0 else
                                          ['row_0', 'row_3', 'row_0', 'row_5'][ordinal - 1]),
                           native_object_buffer_offset=OBJECT_BUFFER_OFFSET,
                           native_object_row_word_offset=object_indices[ordinal],
                           primary_argument=[0, 1, 0, 1, 0][ordinal],
                           options_stack_argument='paired_frame_result',
                           state_base_sites=[state_pair[0].address, state_pair[1].address]))
    return result


def _screen_cache_source_contract(raw=None):
    path = ROOT / 'decomp/mods/lib/screen-cache/screen_cache.c'
    raw = path.read_bytes() if raw is None else raw
    compact = re.sub(rb'\s+', b'', raw)
    required = (
        b'vgc_set_float_vector(0x1121,4,(constfloat*)&render_state.viewport_parameter);',
        b'egl_copy_surface_to_pixmap(render_state.egl_display,(void*)surface,native_object)',
        b'((unsignedint*)native_object)[7]',
        b'returnrender_stage_frame(stage,width,height,surface,object);',
    )
    if any(item not in compact for item in required):
        raise ValueError('screen_cache.c no longer uses the checked renderer fields and five-argument call')
    hooks = {}
    for callee in (b'render_stage_frame', b'vglib_configure_display'):
        pattern = rb'FM_HOOK_CALL\(vglib_update_display_surfaces,' + callee + rb',([0-9]+),'
        ordinals = [int(value) for value in re.findall(pattern, compact)]
        if sorted(ordinals) != [1, 2, 3, 4, 5]:
            raise ValueError('screen_cache.c does not hook every native call: ' + callee.decode())
        hooks[callee.decode()] = ordinals
    return dict(path='decomp/mods/lib/screen-cache/screen_cache.c', sha256=sha256(raw).hexdigest(),
                native_fields=['render_state.viewport_parameter', 'render_state.egl_display'],
                hook_ordinals=hooks,
                object_pixel_pointer_offset=7 * 4,
                frame_call_arguments=['stage', 'width', 'height', 'surface', 'object'])


def _one_side(view, action_entry, frame_entry, configure_entry, next_entry,
              render_base, surface_table):
    dimensions = _dimension_table(view, action_entry, surface_table)
    frame_contract = _frame_renderer_contract(view, frame_entry, render_base)
    frame_sites = _frame_call_contract(view, action_entry, frame_entry, next_entry,
                                       render_base, dimensions)
    configure_sites = _configure_call_contract(view, action_entry, configure_entry,
                                               frame_entry, next_entry,
                                               render_base, dimensions)
    if len(frame_sites) != 5 or len(configure_sites) != 5:
        raise ValueError('Screen-cache hooks do not cover all native call sites')
    return dict(action=_pin(view, action_entry, 'vglib_update_display_surfaces'),
                render_stage_frame=frame_contract,
                configure_display=_pin(view, configure_entry, 'vglib_configure_display'),
                dimensions=dimensions, frame_calls=frame_sites,
                configure_calls=configure_sites)


def _match_complete_state_body(source, target, source_entry, target_entry,
                               source_base, target_base, offset, mnemonics, label):
    source_pin = _pin(source, source_entry, 'Source ' + label)
    target_pin = _pin(target, target_entry, 'Target ' + label)
    size = source_pin['size']
    if (source_pin['ranges'] != [[source_entry, source_entry + size]]
            or target_pin['ranges'] != [[target_entry, target_entry + size]]):
        raise ValueError(label + ' does not have matching complete contiguous bodies')
    fields = {}
    for index, mnemonic in enumerate(mnemonics):
        site = offset + index * 4
        shift = index * 16
        expected_source = (source_base >> shift) & 0xffff
        code = source.instructions(source_entry + site, 4)
        if (len(code) != 1 or code[0].mnemonic != mnemonic
                or _reg(code[0]) != 'r3' or _imm(code[0]) != expected_source):
            raise ValueError(label + ' conditional source-state construction differs')
        fields[site] = (mnemonic, 'r3', {(target_base >> shift) & 0xffff})
    found, proof = matched_routine(target, target.regions, source_entry, size,
                                  scalar_fields=fields)
    if found != target_entry:
        raise ValueError(label + ' complete instruction contract selects another function')
    return dict(source=source_pin, target=target_pin,
                conditional_state_pair_offset=offset)


def _match_recompiled_frame(source, target, source_entry, target_entry):
    """A render_stage_frame recompiled without the notification scale step.

    X30's body is a different compile: it masks the notification rectangle in
    unscaled coordinates, so it lacks the source's vglib_dimensions_for_mode
    call and float arithmetic. X-T1 5.52 has no notification step at all: no
    vglib_api_get_notification, no scale and no second vgc_client_mask_rectangle.
    The screen-cache hook wraps the call and reads neither. The target's direct
    calls must be the source's calls in order without those, each callee a
    complete body equal to the source callee's apart from call and movw/movt
    immediates."""
    def calls(view, entry):
        _, code = _code(view, entry)
        return [ins.operands[0].imm for ins in code
                if ins.mnemonic == 'bl' and ins.operands and ins.operands[0].type == 2]

    member = lambda name: compositor_layout._source_member(source, name)['key']['address']
    scale = member('vglib_dimensions_for_mode')
    notification = member('vglib_api_get_notification')
    mask = member('vgc_client_mask_rectangle')
    source_calls = calls(source, source_entry)
    if source_calls.count(scale) != 1 or source_calls.count(notification) != 1:
        raise ValueError('Source render_stage_frame does not scale its notification once')
    # X30 masks the notification unscaled: every call but the scale.
    unscaled = [callee for callee in source_calls if callee != scale]
    # X-T1 5.52 has no notification step: no lookup, scale or second mask.
    masked = source_calls.index(scale) + 1
    if source_calls[masked:masked + 1] != [mask]:
        raise ValueError('Source render_stage_frame does not mask its scaled notification')
    unmasked = [callee for index, callee in enumerate(source_calls)
                if callee not in (notification, scale) and index != masked]
    target_calls = calls(target, target_entry)
    if scale in target_calls or notification in target_calls:
        raise ValueError('render_stage_frame call sequence differs from the unscaled source')
    shapes = [(kind, omitted, expected) for kind, omitted, expected in (
        ('recompiled-call-sequence', [scale], unscaled),
        ('no-notification-call-sequence', [notification, scale, mask], unmasked))
        if len(expected) == len(target_calls)]
    if len(shapes) != 1:
        raise ValueError('render_stage_frame call sequence differs from the unscaled source')
    kind, omitted, expected = shapes[0]
    callees = []
    for source_callee, target_callee in zip(expected, target_calls):
        source_ranges = tuple(source.function_ranges(source_callee))
        target_ranges = tuple(target.function_ranges(target_callee))
        if (len(source_ranges) != 1 or len(target_ranges) != 1
                or source_ranges[0][0] != source_callee or target_ranges[0][0] != target_callee):
            raise ValueError('render_stage_frame callee lacks one complete body')
        size = source_ranges[0][1] - source_callee
        if target_ranges[0][1] - target_callee != size:
            raise ValueError('render_stage_frame callee body lengths differ')
        found, _ = matched_routine(target, [(target_callee, target.read(target_callee, size))],
                                   source_callee, size)
        if found != target_callee:
            raise ValueError('render_stage_frame callee body differs from the source')
        callees.append(dict(source=source_callee, target=target_callee, size=size))
    return dict(source=_pin(source, source_entry, 'Source render_stage_frame'),
                target=_pin(target, target_entry, 'Target render_stage_frame'),
                kind=kind, omitted_source_callees=omitted,
                callees=callees)


def locate_source():
    """Check the native X70 hook ABI without opening a target corpus."""
    from .corpus import Corpus

    source = Corpus(SOURCE)
    member = lambda name: compositor_layout._source_member(source, name)['key']['address']
    action = member('vglib_update_display_surfaces')
    frame = member('render_stage_frame')
    configure = member('vglib_configure_display')
    next_buffer = member('render_next_buffer')
    render_base = compositor_layout.menu_completion.locate(SOURCE)['render']['base']
    surfaces = compositor_layout._surface_table(source, member('render_manage_surface'))
    frame, _ = _find_frame_entry(source, action, frame, render_base)
    side = _one_side(source, action, frame, configure, next_buffer, render_base, surfaces)
    return dict(firmware_id=SOURCE, proof_kind='checked-source-contract',
                source=side, target=side,
                caller=dict(source=side['action'], target=side['action']),
                screen_cache_c=_screen_cache_source_contract(),
                call_counts=dict(render_stage_frame=5, vglib_configure_display=5))


def locate(target_id):
    if target_id not in TARGETS:
        raise ValueError('Screen-cache hook ABI is not qualified for ' + target_id)
    from .corpus import Corpus

    source = Corpus(SOURCE)
    target = Corpus(target_id)
    layout = compositor_layout._locate(source, target)
    transition = layout['render']['parameter_transition']
    source_action = transition['source_action']['entry']
    target_action = transition['target_action']['entry']
    source_frame = compositor_layout._source_member(source, 'render_stage_frame')['key']['address']
    source_configure, target_configure, source_configure_pin, target_configure_pin = \
        compositor_layout._paired(source, target, 'vglib_configure_display')
    next_source = layout['proofs']['render_functions']['render_next_buffer']['source']['entry']
    next_target = layout['proofs']['render_functions']['render_next_buffer']['target']['entry']
    source_frame, source_frame_contract = _find_frame_entry(
        source, source_action, source_frame, layout['render']['source_base'])
    target_frame, target_frame_contract = _find_frame_entry(
        target, target_action, source_frame, layout['render']['target_base'])
    action_comparison = _match_complete_state_body(source, target,
        source_action, target_action, layout['render']['source_base'],
        layout['render']['target_base'], 0x464, ('movwhi', 'movthi'),
        'vglib_update_display_surfaces')
    try:
        frame_comparison = _match_complete_state_body(source, target,
            source_frame, target_frame, layout['render']['source_base'],
            layout['render']['target_base'], 0x164, ('movwgt', 'movtgt'),
            'render_stage_frame')
    except ValueError:
        frame_comparison = _match_recompiled_frame(source, target, source_frame, target_frame)
    compositor_layout._match_ranges(source, target, source_configure,
                                    target_configure, 'vglib_configure_display')
    source_surface_table = compositor_layout._surface_table(
        source, layout['proofs']['render_functions']['render_manage_surface']['source']['entry'])
    target_surface_table = compositor_layout._surface_table(
        target, layout['proofs']['render_functions']['render_manage_surface']['target']['entry'])
    source_side = _one_side(source, source_action, source_frame, source_configure,
                            next_source, layout['render']['source_base'], source_surface_table)
    target_side = _one_side(target, target_action, target_frame, target_configure,
                            next_target, layout['render']['target_base'], target_surface_table)
    semantic_fields = ('dimensions', 'frame_calls', 'configure_calls')
    for field in semantic_fields:
        if source_side[field] != target_side[field]:
            # Addresses and body hashes are expected to differ. Compare the
            # semantic portions while retaining exact sites separately.
            if field == 'dimensions':
                if (source_side[field]['count'], source_side[field]['stride'],
                        source_side[field]['fields']) != (
                        target_side[field]['count'], target_side[field]['stride'],
                        target_side[field]['fields']):
                    raise ValueError('Source and target native dimensions table layouts differ')
            else:
                omit = {'address', 'state_base_sites'}
                normalize = lambda rows: [{key: value for key, value in row.items()
                                           if key not in omit} for row in rows]
                if normalize(source_side[field]) != normalize(target_side[field]):
                    raise ValueError('Source and target screen-cache call arguments differ')
    source_side['configure_display']['body'] = source_configure_pin
    target_side['configure_display']['body'] = target_configure_pin
    return dict(firmware_id=target_id, caller=dict(source=source_side['action'],
                                                   target=target_side['action']),
                source=source_side, target=target_side,
                screen_cache_c=_screen_cache_source_contract(),
                call_counts=dict(render_stage_frame=5, vglib_configure_display=5),
                complete_instruction_contracts=dict(action=action_comparison,
                                                    frame_renderer=frame_comparison))
