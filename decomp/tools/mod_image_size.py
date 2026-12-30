#!/usr/bin/env python3
"""Checked selector for the stock IMAGE SIZE current-value case.

This is a static byte scanner. It resolves a target-local setting ID through
the checked A32 switch, then proves the unique two-field, twelve-row lookup
and its shared value-return epilogue before reporting the MOVT hook site.
"""
import hashlib
import json
import re
import sys
from pathlib import Path

from decomp.tools import stock_code

ROOT = Path(__file__).resolve().parents[2]


class ImageSizeError(ValueError):
    """The checked function does not contain one proven IMAGE SIZE case."""


def _sha256(data):
    return hashlib.sha256(data).hexdigest()


def _address(value):
    return int(value, 0) if isinstance(value, str) else int(value)


def _ranges(row, side):
    value = row.get(side + '_ranges')
    if isinstance(value, str):
        value = json.loads(value)
    if not isinstance(value, list) or not value:
        raise ImageSizeError(f'{side}: checked function ranges are missing')
    result = []
    previous = -1
    for pair in value:
        if not isinstance(pair, (tuple, list)) or len(pair) != 2:
            raise ImageSizeError(f'{side}: malformed function range')
        lo, hi = map(int, pair)
        if lo % 4 or hi % 4 or lo < 0 or hi <= lo or lo < previous:
            raise ImageSizeError(f'{side}: unaligned, empty, or overlapping function range')
        result.append((lo, hi))
        previous = hi
    return result


def _in_ranges(address, size, ranges):
    return any(lo <= address and address + size <= hi for lo, hi in ranges)


def _checked_function(read, row, side):
    if row.get('kind') != 'function' or row.get('name') != 'ui_setting_current_value':
        raise ImageSizeError('expected the checked ui_setting_current_value function row')
    entry = _address(row.get(side + '_address'))
    ranges = _ranges(row, side)
    if not _in_ranges(entry, 4, ranges):
        raise ImageSizeError(f'{side}: entry is outside the checked function ranges')
    expected = row.get(side + '_sha256')
    actual = stock_code.range_hash(read, ranges)
    if not expected or actual != expected:
        raise ImageSizeError(f'{side}: full function byte hash does not match the checked row')
    prologue = (
        ('push', '{r4, r5, r6, r7, r8, sl, fp, lr}'),
        ('add', 'fp, sp, #0x1c'),
        ('sub', 'sp, sp, #8'),
        ('mov', 'r5, r0'),
        ('mvn', 'r3, #0x80000001'),
        ('str', 'r3, [fp, #-0x20]'),
    )
    actual_prologue = []
    for offset in range(0, len(prologue) * 4, 4):
        item = _instruction(read, entry + offset)
        actual_prologue.append((item.mnemonic, item.op_str))
    # The stack frame size is the one legitimate divergence between bodies that
    # share this setter: x100t-111 reserves 0x110 bytes where X70/x30/xt1 reserve
    # 8. Every other prologue instruction, and the two-field twelve-row IMAGE
    # SIZE lookup below, still proves the function identity, so the frame is
    # checked only as a `sub sp, sp, #imm` allocation rather than a fixed byte
    # count.
    frame = re.fullmatch(r'sp, sp, (#(?:0x[0-9a-fA-F]+|[0-9]+))', actual_prologue[2][1])
    if (actual_prologue[2][0] != 'sub' or not frame
            or tuple(actual_prologue[:2] + actual_prologue[3:]) != prologue[:2] + prologue[3:]):
        raise ImageSizeError(f'{side}: stock current-value prologue does not match')
    return entry, ranges, actual


def _instruction(read, address):
    try:
        return stock_code.instruction(read, address)
    except Exception as exc:
        raise ImageSizeError(f'cannot decode checked A32 instruction at {address:#x}: {exc}') from exc


def _immediate(operand):
    match = re.fullmatch(r'#(0x[0-9a-fA-F]+|[0-9]+)', operand.strip())
    return int(match.group(1), 0) if match else None


def _dispatch(read, entry, ranges):
    first = next((lo for lo, hi in ranges if lo <= entry < hi), None)
    hi = next((end for lo, end in ranges if lo == first), None)
    if first != entry or hi is None:
        raise ImageSizeError('switch prologue is not at the checked function entry')

    matches = []
    # Include starts only when the complete four-instruction switch is inside
    # the checked code range. The table data itself is read separately below.
    for address in range(entry, min(entry + 0x80, hi - 16 + 4), 4):
        try:
            a = _instruction(read, address)
            b = _instruction(read, address + 4)
            c = _instruction(read, address + 8)
            d = _instruction(read, address + 12)
        except ImageSizeError:
            continue
        sub = re.fullmatch(r'(r\d+), (r\d+), (#(?:0x[0-9a-f]+|[0-9]+))', a.op_str)
        movw = re.fullmatch(r'(r\d+), (#(?:0x[0-9a-f]+|[0-9]+))', b.op_str)
        cmp = re.fullmatch(r'(r\d+), (r\d+)', c.op_str)
        load = re.fullmatch(r'pc, \[pc, (r\d+), lsl #2\]', d.op_str)
        if (a.mnemonic == 'sub' and b.mnemonic == 'movw' and c.mnemonic == 'cmp'
                and d.mnemonic == 'ldrls' and sub and movw and cmp and load
                and sub.group(1) == cmp.group(1) == load.group(1)
                and movw.group(1) == cmp.group(2)
                and sub.group(2) == 'r0'):
            base = _immediate(sub.group(3))
            bound = _immediate(movw.group(2))
            if base is not None and bound is not None:
                matches.append((address, base, bound))
    if len(matches) != 1:
        raise ImageSizeError(f'expected one checked setting switch, found {len(matches)}')
    address, base, bound = matches[0]
    if bound > 0xffff or bound + 1 > 0x10000:
        raise ImageSizeError('setting switch table bound is unreasonable')
    dispatch_address = address + 12
    table_address = dispatch_address + 8
    table_size = (bound + 1) * 4
    try:
        table = read(table_address, table_size)
    except Exception as exc:
        raise ImageSizeError(f'setting switch table is not mapped: {exc}') from exc
    if len(table) != table_size:
        raise ImageSizeError('setting switch table read was short')
    return dispatch_address, base, bound, table_address, table


def _parse_case(read, start, ranges):
    """Recognize the complete two-field, stride-16, twelve-row lookup."""
    if not _in_ranges(start, 21 * 4, ranges):
        return None
    ins = [_instruction(read, start + offset * 4) for offset in range(21)]
    ops = [(item.mnemonic, item.op_str) for item in ins]

    def pair(index, low_mnemonic, high_mnemonic):
        low_m = re.fullmatch(r'(r\d+), (#(?:0x[0-9a-f]+|[0-9]+))', ops[index][1])
        high_m = re.fullmatch(r'(r\d+), (#(?:0x[0-9a-f]+|[0-9]+))', ops[index + 1][1])
        return (low_m and high_m and ops[index][0] == low_mnemonic
                and ops[index + 1][0] == high_mnemonic
                and low_m.group(1) == high_m.group(1))

    if not pair(0, 'movw', 'movt'):
        return None
    state = ops[0][1].split(',', 1)[0]
    # The two compared fields sit at struct offsets that shifted between bodies
    # (X70: 0x58/0x68; x100t-111: 0x54/0x64), but the IMAGE SIZE (still-size)
    # lookup is the one whose fields are 0x10 apart; the adjacent movie-size
    # lookup reads its pair 0x8 apart. Requiring the 0x10 gap, together with the
    # stride-16 twelve-row shape below, keeps the case unique across both.
    field_a = re.fullmatch(r'(r\d+|ip), \[' + re.escape(state) + r', (#(?:0x[0-9a-f]+|[0-9]+))\]', ops[2][1])
    field_b = re.fullmatch(r'(r\d+|ip), \[' + re.escape(state) + r', (#(?:0x[0-9a-f]+|[0-9]+))\]', ops[3][1])
    zero = re.fullmatch(r'(r\d+), #0', ops[4][1])
    count = re.fullmatch(r'(r\d+), (r\d+)', ops[5][1])
    if not (ops[2][0] == ops[3][0] == 'ldr' and field_a and field_b
            and ops[4][0] == 'mov' and zero and ops[5][0] == 'mov' and count
            and count.group(2) == zero.group(1)):
        return None
    if _immediate(field_b.group(2)) - _immediate(field_a.group(2)) != 0x10:
        return None

    offset_reg, count_reg = zero.group(1), count.group(1)
    if offset_reg == count_reg:
        return None
    if not pair(6, 'movw', 'movt'):
        return None
    table_reg = ops[6][1].split(',', 1)[0]
    value_load = re.fullmatch(r'(r\d+|ip), \[' + re.escape(offset_reg) + r', '
                              + re.escape(table_reg) + r'\]', ops[8][1])
    if ops[8][0] != 'ldr' or not value_load:
        return None
    value_reg = value_load.group(1)
    cmp_a = re.fullmatch(re.escape(value_reg) + r', ' + re.escape(field_a.group(1)), ops[9][1])
    branch_to_step = re.fullmatch(r'#(0x[0-9a-f]+)', ops[10][1])
    table_sum = re.fullmatch(r'(r\d+|ip), ' + re.escape(offset_reg) + r', '
                             + re.escape(table_reg), ops[11][1])
    second_load = re.fullmatch(r'(' + re.escape(value_reg) + r'), \['
                               + (re.escape(table_sum.group(1)) if table_sum else r'(?!)')
                               + r', #4\]', ops[12][1])
    cmp_b = re.fullmatch(re.escape(value_reg) + r', ' + re.escape(field_b.group(1)), ops[13][1])
    store = re.fullmatch(r'(' + re.escape(count_reg) + r'), \[fp, #-0x20\]', ops[14][1])
    branch_match = re.fullmatch(r'#(0x[0-9a-f]+)', ops[15][1])
    add_count = re.fullmatch(re.escape(count_reg) + r', ' + re.escape(count_reg) + r', #1', ops[16][1])
    add_offset = re.fullmatch(re.escape(offset_reg) + r', ' + re.escape(offset_reg)
                              + r', (#(?:0x[0-9a-f]+|[0-9]+))', ops[17][1])
    cmp_count = re.fullmatch(re.escape(count_reg) + r', (#(?:0x[0-9a-f]+|[0-9]+))', ops[18][1])
    loop_branch = re.fullmatch(r'#(0x[0-9a-f]+)', ops[19][1])
    exhausted_branch = re.fullmatch(r'#(0x[0-9a-f]+)', ops[20][1])

    shape_ok = (ops[9][0] == 'cmp' and cmp_a and ops[10][0] == 'bne' and branch_to_step
                and ops[11][0] == 'add' and table_sum and ops[12][0] == 'ldr'
                and second_load and ops[13][0] == 'cmp' and cmp_b
                and ops[14][0] == 'streq' and store and ops[15][0] == 'beq'
                and branch_match and ops[16][0] == 'add' and add_count
                and ops[17][0] == 'add' and add_offset and ops[18][0] == 'cmp'
                and cmp_count and ops[19][0] == 'bne' and loop_branch
                and ops[20][0] == 'b' and exhausted_branch)
    if not shape_ok:
        return None

    def canonical(register):
        return {'ip': 'r12', 'fp': 'r11', 'sp': 'r13',
                'lr': 'r14', 'pc': 'r15'}.get(register, register)

    field_a_reg = canonical(field_a.group(1))
    field_b_reg = canonical(field_b.group(1))
    offset_reg = canonical(offset_reg)
    count_reg = canonical(count_reg)
    table_reg = canonical(table_reg)
    value_reg = canonical(value_reg)
    scratch_reg = canonical(table_sum.group(1))
    if field_a_reg == field_b_reg:
        raise ImageSizeError(f'case at {start:#x}: compared fields alias one register')
    if len({count_reg, offset_reg, table_reg}) != 3:
        raise ImageSizeError(f'case at {start:#x}: count, offset, and table registers alias')
    live_fields = {field_a_reg, field_b_reg}
    if live_fields & {count_reg, offset_reg, table_reg, scratch_reg}:
        raise ImageSizeError(f'case at {start:#x}: a loop register aliases a live compared field')
    if value_reg in live_fields | {count_reg, offset_reg, table_reg}:
        raise ImageSizeError(f'case at {start:#x}: value load overwrites a live compared field or loop register')
    if scratch_reg in live_fields | {count_reg, offset_reg, table_reg}:
        raise ImageSizeError(f'case at {start:#x}: scratch register overwrites a live field or loop register')

    row_address = start + 8 * 4
    step_address = start + 16 * 4
    epilogue_a = int(branch_match.group(1), 16)
    epilogue_b = int(exhausted_branch.group(1), 16)
    if (int(branch_to_step.group(1), 16) != step_address
            or int(loop_branch.group(1), 16) != row_address
            or epilogue_a != epilogue_b):
        raise ImageSizeError(f'case at {start:#x}: branches do not form one bounded lookup')
    stride = _immediate(add_offset.group(1))
    bound = _immediate(cmp_count.group(1))
    if stride != 0x10:
        raise ImageSizeError(f'case at {start:#x}: row stride is {stride}, expected 16')
    if bound != 12:
        raise ImageSizeError(f'case at {start:#x}: row count is {bound}, expected 12')
    state_pointer_pair = stock_code.mov_pointer(read, start)
    if not state_pointer_pair or not stock_code.mov_pointer(read, start + 24):
        raise ImageSizeError(f'case at {start:#x}: table pointer is not an adjacent MOVW/MOVT pair')
    return dict(start=start, hook=start + 28, row_address=row_address,
                return_address=epilogue_a, stride=stride, row_count=bound,
                state_pointer=state_pointer_pair[3])


def _case_candidates(read, ranges):
    found = []
    malformed = []
    # The case has an adjacent MOVW/MOVT state pointer, then two field loads.
    # That prefix is specific enough to distinguish its stride/bound failures
    # from unrelated switch cases before the rest of the structure is checked.
    for lo, hi in ranges:
        for address in range(lo, hi - 16 + 1, 4):
            try:
                first = _instruction(read, address)
                if first.mnemonic != 'movw':
                    continue
                second = _instruction(read, address + 4)
                if second.mnemonic != 'movt':
                    continue
                field_a = _instruction(read, address + 8)
                if field_a.mnemonic != 'ldr':
                    continue
                field_b = _instruction(read, address + 12)
            except ImageSizeError:
                continue
            if (first.mnemonic != 'movw' or second.mnemonic != 'movt'
                    or not re.fullmatch(r'(r\d+), (#(?:0x[0-9a-f]+|[0-9]+))', first.op_str)
                    or second.op_str.split(',', 1)[0] != first.op_str.split(',', 1)[0]
                    or field_a.mnemonic != 'ldr' or field_b.mnemonic != 'ldr'):
                continue
            # The compared fields shift between bodies, but the still-size case
            # is always the pair 0x10 apart (movie-size is 0x8 apart). Check the
            # offsets here so the expensive full-structure parse is only reached
            # by a plausible still-size prefix.
            state = first.op_str.split(',', 1)[0]
            a_off = re.fullmatch(r'(?:r\d+|ip), \[' + re.escape(state) + r', (#(?:0x[0-9a-f]+|[0-9]+))\]', field_a.op_str)
            b_off = re.fullmatch(r'(?:r\d+|ip), \[' + re.escape(state) + r', (#(?:0x[0-9a-f]+|[0-9]+))\]', field_b.op_str)
            if not a_off or not b_off or _immediate(b_off.group(1)) - _immediate(a_off.group(1)) != 0x10:
                continue
            try:
                candidate = _parse_case(read, address, ranges)
            except ImageSizeError as exc:
                malformed.append(str(exc))
                continue
            if candidate:
                found.append(candidate)
    if malformed:
        raise ImageSizeError('; '.join(malformed))
    if len(found) != 1:
        raise ImageSizeError(f'expected one two-field IMAGE SIZE lookup, found {len(found)}')
    return found[0]


def _return_epilogue(read, ranges):
    found = []
    for lo, hi in ranges:
        for address in range(lo, hi - 12 + 1, 4):
            try:
                a = _instruction(read, address)
                if a.mnemonic != 'ldr' or a.op_str != 'r0, [fp, #-0x20]':
                    continue
                b = _instruction(read, address + 4)
                if b.mnemonic != 'sub' or b.op_str != 'sp, fp, #0x1c':
                    continue
                c = _instruction(read, address + 8)
            except ImageSizeError:
                continue
            if (a.mnemonic == 'ldr' and a.op_str == 'r0, [fp, #-0x20]'
                    and b.mnemonic == 'sub' and b.op_str == 'sp, fp, #0x1c'
                    and c.mnemonic == 'pop'
                    and c.op_str == '{r4, r5, r6, r7, r8, sl, fp, pc}'):
                found.append(address)
    if len(found) != 1:
        raise ImageSizeError(f'expected one shared value-return epilogue, found {len(found)}')
    return found[0]


# --- EXR Processor Pro (X-Pro1) variant ------------------------------------
# The X-Pro1 ui_setting_current_value diverges from the X70 contract above: a
# six-register prologue, the setting code in param_3 (r5), two-field lookup
# fields at different struct offsets, and a case-local `beq` to a
# `mov r0,rN; pop` epilogue that returns the matched row index instead of
# storing it to [fp,#-0x20]. The X70 path (also used by x30/xt1) is unchanged;
# this parallel path is selected by the prologue.

XPRO1_PROLOGUE = (
    ('push', '{r4, r5, r6, r7, fp, lr}'),
    ('add', 'fp, sp, #0x14'),
    ('mov', 'r4, r1'),
    ('mov', 'r5, r2'),
    ('mov', 'r6, r3'),
)


def _xpro1_prologue_matches(read, entry):
    try:
        for index, (mnemonic, operands) in enumerate(XPRO1_PROLOGUE):
            item = _instruction(read, entry + index * 4)
            if item.mnemonic != mnemonic or item.op_str != operands:
                return False
    except ImageSizeError:
        return False
    return True


def _xpro1_checked_function(read, row):
    if row.get('kind') != 'function' or row.get('name') != 'ui_setting_current_value':
        raise ImageSizeError('expected the checked ui_setting_current_value function row')
    entry = _address(row.get('other_address'))
    ranges = _ranges(row, 'other')
    if not _in_ranges(entry, 4, ranges):
        raise ImageSizeError('xpro1: entry is outside the checked function ranges')
    expected = row.get('other_sha256')
    actual = stock_code.range_hash(read, ranges)
    if not expected or actual != expected:
        raise ImageSizeError('xpro1: full function byte hash does not match the checked row')
    if not _xpro1_prologue_matches(read, entry):
        raise ImageSizeError('xpro1: stock current-value prologue does not match')
    return entry, ranges, actual


def _parse_xpro1_case(read, start, ranges):
    """Recognize the X-Pro1 two-field, stride-16, twelve-row lookup whose match
    branches to a case-local `mov r0,rN; pop` epilogue (18 instructions)."""
    if not _in_ranges(start, 18 * 4, ranges):
        return None
    ins = [_instruction(read, start + i * 4) for i in range(18)]
    ops = [(it.mnemonic, it.op_str) for it in ins]

    def movw_movt(index):
        low = re.fullmatch(r'(r\d+), (#(?:0x[0-9a-f]+|[0-9]+))', ops[index][1])
        high = re.fullmatch(r'(r\d+), (#(?:0x[0-9a-f]+|[0-9]+))', ops[index + 1][1])
        return (ops[index][0] == 'movw' and ops[index + 1][0] == 'movt'
                and low and high and low.group(1) == high.group(1))

    if not movw_movt(0):
        return None
    state = ops[0][1].split(',', 1)[0]
    field_a = re.fullmatch(r'(r\d+|ip), \[' + re.escape(state) + r', (#0x[0-9a-f]+)\]', ops[2][1])
    field_b = re.fullmatch(r'(r\d+|ip), \[' + re.escape(state) + r', (#0x[0-9a-f]+)\]', ops[3][1])
    if not (ops[2][0] == 'ldr' and ops[3][0] == 'ldr' and field_a and field_b):
        return None
    field_a_reg, field_b_reg = field_a.group(1), field_b.group(1)
    if not movw_movt(4):
        return None
    table = ops[4][1].split(',', 1)[0]
    count = re.fullmatch(r'(r\d+), #0', ops[6][1])
    if ops[6][0] != 'mov' or not count:
        return None
    count_reg = count.group(1)
    value = re.fullmatch(r'(r\d+|ip), \[' + re.escape(table) + r'\]', ops[7][1])
    if ops[7][0] != 'ldr' or not value:
        return None
    value_reg = value.group(1)
    cmp_a = re.fullmatch(re.escape(value_reg) + r', ' + re.escape(field_a_reg), ops[8][1])
    step = re.fullmatch(r'#(0x[0-9a-f]+)', ops[9][1])
    value_b = re.fullmatch(re.escape(value_reg) + r', \[' + re.escape(table) + r', #4\]', ops[10][1])
    cmp_b = re.fullmatch(re.escape(value_reg) + r', ' + re.escape(field_b_reg), ops[11][1])
    match = re.fullmatch(r'#(0x[0-9a-f]+)', ops[12][1])
    add_count = re.fullmatch(re.escape(count_reg) + r', ' + re.escape(count_reg) + r', #1', ops[13][1])
    add_table = re.fullmatch(re.escape(table) + r', ' + re.escape(table)
                             + r', (#(?:0x[0-9a-f]+|[0-9]+))', ops[14][1])
    cmp_count = re.fullmatch(re.escape(count_reg) + r', (#(?:0x[0-9a-f]+|[0-9]+))', ops[15][1])
    loop = re.fullmatch(r'#(0x[0-9a-f]+)', ops[16][1])
    exhausted = re.fullmatch(r'#(0x[0-9a-f]+)', ops[17][1])
    shape = (ops[8][0] == 'cmp' and cmp_a and ops[9][0] == 'bne' and step
             and ops[10][0] == 'ldr' and value_b and ops[11][0] == 'cmp' and cmp_b
             and ops[12][0] == 'beq' and match and ops[13][0] == 'add' and add_count
             and ops[14][0] == 'add' and add_table and ops[15][0] == 'cmp' and cmp_count
             and ops[16][0] == 'bne' and loop and ops[17][0] == 'b' and exhausted)
    if not shape:
        return None
    # A two-field lookup that is not the 12-row, stride-16 table is a different
    # setting (e.g. the adjacent 4-row/stride-12 case), not a malformed IMAGE
    # SIZE case: skip it rather than reject the whole scan.
    if _immediate(add_table.group(1)) != 0x10 or _immediate(cmp_count.group(1)) != 12:
        return None
    step_address = start + 13 * 4
    loop_address = start + 7 * 4
    if int(step.group(1), 16) != step_address or int(loop.group(1), 16) != loop_address:
        raise ImageSizeError(f'xpro1 case at {start:#x}: branches do not form one bounded lookup')
    state_pair = stock_code.mov_pointer(read, start)
    if not state_pair or not stock_code.mov_pointer(read, start + 16):
        raise ImageSizeError(f'xpro1 case at {start:#x}: state/table pointer is not an adjacent MOVW/MOVT pair')
    epilogue = int(match.group(1), 16)
    # The match epilogue returns the matched row index: `mov r0,count; pop`.
    pop_entry = _instruction(read, epilogue)
    pop_tail = _instruction(read, epilogue + 4)
    canon = {'ip': 'r12', 'fp': 'r11', 'sp': 'r13', 'lr': 'r14', 'pc': 'r15'}
    returns_count = (pop_entry.mnemonic == 'mov'
                     and pop_entry.op_str == f'r0, {count_reg}'
                     and pop_tail.mnemonic == 'pop'
                     and pop_tail.op_str.endswith('pc}'))
    if not returns_count:
        raise ImageSizeError(f'xpro1 case at {start:#x}: match does not reach a count-returning epilogue')
    return dict(start=start, hook=start, return_address=epilogue,
                state_pointer=state_pair[3], count_register=count_reg,
                field_offsets=(field_a.group(2), field_b.group(2)))


def scan_xpro1(read, function_row):
    """Locate the X-Pro1 IMAGE SIZE case and its case-local return epilogue.

    Unlike the X70 scan, the setting ID is not required up front: the case is
    the unique two-field twelve-row lookup; its switch index is reported so the
    caller can recover UI_SETP_PIXEL's ID by reverse mapping.
    """
    entry, ranges, body_hash = _xpro1_checked_function(read, function_row)
    found, malformed = [], []
    for lo, hi in ranges:
        for address in range(lo, hi - 16 + 1, 4):
            try:
                first = _instruction(read, address)
                if first.mnemonic != 'movw':
                    continue
                second = _instruction(read, address + 4)
                field_a = _instruction(read, address + 8)
                field_b = _instruction(read, address + 12)
            except ImageSizeError:
                continue
            if (second.mnemonic != 'movt' or field_a.mnemonic != 'ldr'
                    or field_b.mnemonic != 'ldr'
                    or second.op_str.split(',', 1)[0] != first.op_str.split(',', 1)[0]):
                continue
            state = first.op_str.split(',', 1)[0]
            if f'[{state}, #' not in field_a.op_str or f'[{state}, #' not in field_b.op_str:
                continue
            try:
                case = _parse_xpro1_case(read, address, ranges)
            except ImageSizeError as exc:
                malformed.append(str(exc))
                continue
            if case:
                found.append(case)
    if malformed:
        raise ImageSizeError('; '.join(malformed))
    if len(found) != 1:
        raise ImageSizeError(f'expected one X-Pro1 IMAGE SIZE lookup, found {len(found)}')
    case = found[0]
    hook = case['hook']
    return dict(
        function=function_row['name'], side='other',
        function_address=entry, function_sha256=body_hash,
        case_address=case['start'], hook_address=hook,
        hook_expected_word=int.from_bytes(read(hook, 4), 'little'),
        return_address=case['return_address'],
        return_offset=case['return_address'] - entry,
        hook_offset=hook - entry, state_pointer=case['state_pointer'],
        count_register=case['count_register'], field_offsets=case['field_offsets'])


def xpro1_hook_sites(target, rows, target_read):
    """Resolve the X-Pro1 IMAGE SIZE hook site into shared-return header values.

    The EXR Processor Pro reader does not share the X70 value-return contract
    that ``scan``/``resolve_pair`` prove: it carries no ``UI_SETP_*`` name
    strings, its case returns the matched row index in r4 through a case-local
    epilogue, its hook offset is not family-stable with X70, and its
    ``ui_input_settings`` state pointer is not in the checked symbol map. So
    this is the X-Pro1 analogue of ``resolve_pair``'s selector: it drives
    ``scan_xpro1`` against the target's own bytes, cross-checks the scanned
    function entry against the mapped ``ui_setting_current_value``, and reports
    the three ``shape_image_size_hook_sites.h`` macro values plus the state
    pointer the scanner recovered.
    """
    firmware_id = target.get('firmware')
    row = rows.get('ui_setting_current_value')
    if not isinstance(row, dict) or row.get('kind') != 'function':
        raise ImageSizeError('target lacks a checked ui_setting_current_value function row')
    result = scan_xpro1(target_read, row)
    mapped_entry = _address(row.get('other_address'))
    if result['function_address'] != mapped_entry:
        raise ImageSizeError(
            f'scanned IMAGE SIZE function {result["function_address"]:#x} differs from '
            f'mapped ui_setting_current_value {mapped_entry:#x}')
    return dict(
        firmware=firmware_id, setting_name='UI_SETP_PIXEL', target=result,
        hook_offset=result['hook_offset'], return_offset=result['return_offset'],
        expected_word=result['hook_expected_word'],
        state_pointer=result['state_pointer'])


def _xpro1_hook_sites_header(result):
    """Render the X-Pro1 shape_image_size_hook_sites.h from a scanned result."""
    return (
        '#ifndef SHAPE_IMAGE_SIZE_HOOK_SITES_H\n'
        '#define SHAPE_IMAGE_SIZE_HOOK_SITES_H\n'
        f'#define SHAPE_IMAGE_SIZE_CURRENT_HOOK_OFFSET {result["hook_offset"]:#x}\n'
        f'#define SHAPE_IMAGE_SIZE_CURRENT_RETURN_OFFSET {result["return_offset"]:#x}\n'
        f'#define SHAPE_IMAGE_SIZE_CURRENT_EXPECTED_WORD {result["expected_word"]:#x}\n'
        '#endif\n')


def scan(read, function_row, setting_id, *, side):
    """Resolve one target-local setting ID to a verified MOVT hook site.

    ``side`` selects the byte image and range/hash columns in a checked symbol
    row: ``x70`` for X70 bytes or ``other`` for the paired target's bytes.
    The callback must read the exact mapped stock image, including the switch
    table bytes just outside the function body's executable ranges.
    """
    if side not in ('x70', 'other'):
        raise ImageSizeError("side must be 'x70' or 'other'")
    setting_id = int(setting_id)
    entry, ranges, body_hash = _checked_function(read, function_row, side)
    dispatch, id_base, max_index, table_address, table = _dispatch(read, entry, ranges)
    index = setting_id - id_base
    if index < 0 or index > max_index:
        raise ImageSizeError(f'setting ID {setting_id:#x} is outside the checked switch')
    case_address = int.from_bytes(table[index * 4:index * 4 + 4], 'little')
    if not _in_ranges(case_address, 4, ranges):
        raise ImageSizeError(f'setting ID {setting_id:#x} selects code outside the checked function')

    candidate = _case_candidates(read, ranges)
    if case_address != candidate['start']:
        raise ImageSizeError(f'setting ID {setting_id:#x} selects {case_address:#x}, '
                             f'not the unique IMAGE SIZE case {candidate["start"]:#x}')
    epilogue = _return_epilogue(read, ranges)
    if candidate['return_address'] != epilogue:
        raise ImageSizeError(f'IMAGE SIZE case returns to {candidate["return_address"]:#x}, '
                             f'not the unique value epilogue {epilogue:#x}')
    hook = candidate['hook']
    pair = stock_code.mov_pointer(read, hook - 4)
    if not pair or pair[2] != hook:
        raise ImageSizeError(f'MOVT hook at {hook:#x} has no checked adjacent MOVW')
    try:
        dispatch_bytes = read(dispatch - 12, 16)
        return_bytes = read(epilogue, 12)
        case_bytes = read(candidate['start'], 21 * 4)
        pair_bytes = read(hook - 4, 8)
    except Exception as exc:
        raise ImageSizeError(f'could not retain scanner byte evidence: {exc}') from exc

    return dict(
        function=function_row['name'], side=side, setting_id=setting_id,
        function_address=entry, function_sha256=body_hash,
        dispatch_address=dispatch, dispatch_sha256=_sha256(dispatch_bytes),
        switch_table_address=table_address, switch_table_sha256=_sha256(table),
        switch_id_base=id_base, switch_max_index=max_index,
        case_address=candidate['start'], case_sha256=_sha256(case_bytes),
        state_pointer=candidate['state_pointer'],
        row_address=candidate['row_address'], row_stride=candidate['stride'],
        row_count=candidate['row_count'], hook_address=hook,
        hook_expected_word=int.from_bytes(read(hook, 4), 'little'),
        hook_pointer=pair[3], hook_pair_sha256=_sha256(pair_bytes),
        return_address=epilogue, return_sha256=_sha256(return_bytes))


def pixel_setting_id(setting_names):
    """Return UI_SETP_PIXEL's ID from one checked target-local name table."""
    matches = [setting for setting, name in setting_names.items() if name == 'UI_SETP_PIXEL']
    if len(matches) != 1 or type(matches[0]) is not int:
        raise ImageSizeError('checked menu_setting_names must identify UI_SETP_PIXEL exactly once')
    return matches[0]


def resolve(read, function_row, stock_inputs, *, side):
    """Resolve the checked target-local UI_SETP_PIXEL case and its mapped state."""
    try:
        setting = pixel_setting_id(stock_inputs.setting_names)
        state = stock_inputs.symbol('ui_input_settings')
    except (KeyError, ValueError, AttributeError) as exc:
        raise ImageSizeError(f'{stock_inputs.firmware_id}: checked IMAGE SIZE inputs unavailable: {exc}') from exc
    result = scan(read, function_row, setting, side=side)
    if result['state_pointer'] != state:
        raise ImageSizeError(f'{stock_inputs.firmware_id}: IMAGE SIZE state pointer '
                             f'{result["state_pointer"]:#x} differs from mapped ui_input_settings {state:#x}')
    result['setting_name'] = 'UI_SETP_PIXEL'
    return result


def _stock_inputs(firmware_id):
    resources = ROOT / 'decomp/mods/lib/resources'
    try:
        from decomp.mods.lib.resources.stock_choice_inputs import StockInputs
        return StockInputs(firmware_id)
    except (ImportError, KeyError, ValueError) as exc:
        raise ImageSizeError(f'{firmware_id}: checked stock input unavailable: {exc}') from exc


def _x70_function_row(stock_inputs, read):
    """Build the source row from X70's own symbols and checked body ranges."""
    row = stock_inputs.rows.get('ui_setting_current_value')
    if not isinstance(row, dict) or row.get('kind') != 'function':
        raise ImageSizeError('X70 checked stock inputs lack ui_setting_current_value')
    if _address(row.get('x70_address')) != stock_inputs.symbol('ui_setting_current_value'):
        raise ImageSizeError('X70 function row differs from its checked symbol address')
    result = dict(row)
    result['x70_sha256'] = stock_code.range_hash(read, _ranges(result, 'x70'))
    return result


def resolve_pair(target, rows, source_read, target_read):
    """Resolve source and target sites through one checked selector contract."""
    firmware_id = target.get('firmware')
    if not isinstance(firmware_id, str):
        raise ImageSizeError('target firmware identity is missing')
    source_inputs = _stock_inputs('x70-110')
    target_inputs = source_inputs if firmware_id == 'x70-110' else _stock_inputs(firmware_id)
    source_row = _x70_function_row(source_inputs, source_read)
    if firmware_id == 'x70-110':
        target_row = source_row
        target_side = 'x70'
    else:
        target_row = rows.get('ui_setting_current_value')
        target_side = 'other'
    input_row = rows.get('ui_input_settings')
    if not source_row.get('x70_sha256'):
        raise ImageSizeError('X70 current-value function lacks its checked body hash')
    if target_side == 'other' and (
            not isinstance(target_row, dict) or not target_row.get('other_sha256')):
        raise ImageSizeError('target current-value function lacks its checked body hash')
    if not input_row or input_row.get('kind') != 'data':
        raise ImageSizeError('ui_input_settings lacks a checked data mapping')
    source = resolve(source_read, source_row, source_inputs, side='x70')
    selected_target = resolve(target_read, target_row, target_inputs, side=target_side)
    source_input = int(input_row['x70_address'], 0)
    target_input = int(input_row['x70_address' if target_side == 'x70' else 'other_address'], 0)
    return dict(firmware_id=firmware_id, source_inputs=source_inputs,
                target_inputs=target_inputs, source_row=source_row,
                target_row=target_row, target_side=target_side, input_row=input_row,
                source=source, target=selected_target,
                source_ui_input_settings=source_input,
                target_ui_input_settings=target_input)


def site_policy(target, rows):
    """Select this mod's current-value hook from checked per-target stock code."""
    context = None

    def selected_context(lr, rr):
        nonlocal context
        if context is not None:
            return context
        context = resolve_pair(target, rows, lr, rr)
        return context

    def verify(hook, row, lr, rr, source_address):
        if hook.get('mod') != 'lib-menu-stock-choices/image-size-xt3' or hook.get('name') != 'shape_image_size_current':
            return None
        if hook.get('kind') != 5 or not hook.get('site') or hook['site'][0] != 'ui_setting_current_value':
            raise ImageSizeError('IMAGE SIZE current-value hook has an unexpected declaration')
        context = selected_context(lr, rr)
        source = context['source']
        target_result = context['target']
        if source_address != source['hook_address']:
            raise ImageSizeError(f'X70 hook site {source_address:#x} differs from scanned '
                                 f'IMAGE SIZE MOVT {source["hook_address"]:#x}')
        source_word = int.from_bytes(lr(source_address, 4), 'little')
        if source_word != source['hook_expected_word'] or hook['expected'] != source_word:
            raise ImageSizeError('X70 IMAGE SIZE source expected-word guard differs from scanned MOVT')
        target_address = target_result['hook_address']
        target_word = int.from_bytes(rr(target_address, 4), 'little')
        if target_word != target_result['hook_expected_word']:
            raise ImageSizeError('target IMAGE SIZE MOVT differs from its exact scanned word')
        proof = dict(source=source, target=target_result,
                     source_ui_input_settings=context['source_ui_input_settings'],
                     target_ui_input_settings=context['target_ui_input_settings'])
        return dict(name=hook['name'], symbol='ui_setting_current_value',
                    offset=target_address - target_result['function_address'],
                    x70_address=source_address, address=target_address,
                    other_unit=row.get('other_unit', 'main'), x70_word=source_word,
                    stock_word=target_word, expected_word=target_word, normalized=None,
                    kind=hook['kind'], semantic_site=dict(image_size_current_value=proof))

    return verify
