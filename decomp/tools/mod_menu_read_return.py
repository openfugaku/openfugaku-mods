"""Select X30 packet-reader call sites for the menu read-return hooks."""
import json

from decomp.tools import stock_code


CALLER = 'ui_record_dispatch_loop_candidate'
READER = 'ui_caller_00f87a9c_helper_4'
HOOKS = {
    'x70_menu_read_return_a': (0x64, 0xe1500005, 0x58),
    'x70_menu_read_return_b': (0x1a8, 0xe3500000, 0x190),
}
TARGET_COMPARE = 0xe3500000


def _instruction(read, address):
    ins = stock_code.instruction(read, address)
    return ins.mnemonic, ins.op_str


def _branch_target(read, address):
    mnemonic, operands = _instruction(read, address)
    if mnemonic != 'bl' or not operands.startswith('#'):
        return None
    try:
        return int(operands[1:], 0)
    except ValueError:
        return None


def _ranges(row, side):
    ranges = json.loads(row[side + '_ranges'])
    if not ranges or any(lo % 4 or hi % 4 or hi <= lo for lo, hi in ranges):
        raise stock_code.SymbolError('Menu read-return requires aligned function ranges')
    return ranges


def _contains(ranges, address):
    return any(lo <= address and address + 4 <= hi for lo, hi in ranges)


def _reader_calls(read, ranges, target):
    return [address for lo, hi in ranges for address in range(lo, hi, 4)
            if _branch_target(read, address) == target]


def site_policy(target, rows):
    """Map the two X70 compare hooks onto X30's reader calls and return checks."""
    if target.get('firmware') != 'x30-103':
        return lambda hook, row, lr, rr, address: None

    def verify(hook, row, lr, rr, address):
        spec = HOOKS.get(hook.get('name'))
        if spec is None:
            return None
        source_offset, source_compare, target_call_offset = spec
        if (hook.get('kind') != 5 or hook.get('site') != (CALLER, source_offset)
                or hook.get('expected') != source_compare or hook.get('expected_symbol')
                or row.get('name') != CALLER):
            raise stock_code.SymbolError('Menu read-return hook declaration differs')

        caller = rows.get(CALLER)
        reader = rows.get(READER)
        if (not caller or caller.get('kind') != 'function'
                or not reader or reader.get('kind') != 'function'):
            raise stock_code.SymbolError('Menu read-return requires mapped caller and reader functions')
        source_entry = int(caller['x70_address'], 0)
        target_entry = int(caller['other_address'], 0)
        source_call = source_entry + source_offset - 4
        target_call = target_entry + target_call_offset
        source_site = source_entry + source_offset
        target_compare = target_call + 4
        if address != source_site:
            raise stock_code.SymbolError('Menu read-return source site differs')

        source_ranges = _ranges(caller, 'x70')
        target_ranges = _ranges(caller, 'other')
        if not all(_contains(ranges, site) for ranges, site in (
                (source_ranges, source_call - 4), (source_ranges, source_call), (source_ranges, source_site),
                (target_ranges, target_call - 4), (target_ranges, target_call), (target_ranges, target_compare))):
            raise stock_code.SymbolError('Menu read-return call or compare escapes the mapped caller')

        source_reader = int(reader['x70_address'], 0)
        target_reader = int(reader['other_address'], 0)
        source_calls = _reader_calls(lr, source_ranges, source_reader)
        target_calls = _reader_calls(rr, target_ranges, target_reader)
        if len(source_calls) != 2 or source_call not in source_calls:
            raise stock_code.SymbolError('Menu read-return source must have the two mapped reader calls')
        if len(target_calls) != 2 or target_call not in target_calls:
            raise stock_code.SymbolError('Menu read-return target must have exactly two mapped reader calls')
        if source_calls.index(source_call) != target_calls.index(target_call):
            raise stock_code.SymbolError('Menu read-return call ordinal differs')
        if _instruction(lr, source_call - 4) != ('mov', 'r0, r4'):
            raise stock_code.SymbolError('Menu read-return source call lacks the checked r4 argument')
        if _branch_target(lr, source_call) != source_reader:
            raise stock_code.SymbolError('Menu read-return source call target differs')
        if _branch_target(rr, target_call) != target_reader:
            raise stock_code.SymbolError('Menu read-return target call target differs')
        if _instruction(rr, target_call - 4) != ('mov', 'r0, r5'):
            raise stock_code.SymbolError('Menu read-return target call lacks the checked r5 argument')
        if _instruction(rr, target_compare) != ('cmp', 'r0, #0'):
            raise stock_code.SymbolError('Menu read-return target return comparison differs')

        source_word = int.from_bytes(lr(source_site, 4), 'little')
        target_word = int.from_bytes(rr(target_compare, 4), 'little')
        if source_word != source_compare or target_word != TARGET_COMPARE:
            raise stock_code.SymbolError('Menu read-return expected compare word differs')
        return dict(name=hook['name'], symbol=CALLER, kind=hook['kind'],
                    offset=target_call_offset + 4, x70_address=source_site, address=target_compare,
                    other_unit=caller.get('other_unit', 'main'),
                    x70_word=source_word, stock_word=target_word,
                    expected_word=target_word, normalized=None,
                    semantic_site=dict(menu_read_return=dict(
                        reader=READER, source_call=source_call,
                        target_call=target_call, target_compare=target_compare,
                        target_compare_word=target_word)))

    return verify
