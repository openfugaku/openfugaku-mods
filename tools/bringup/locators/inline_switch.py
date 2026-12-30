"""Verify bounded ARM32 PC-relative inline jump tables without execution.

This recognizer checks one common compiler shape:

    [optional SUB index, source, #base]
    [MOV/MOVW bound, #upper]   # when CMP uses a bound register
    CMP index, bound
    LDRLS pc, [pc, index, LSL #2]
    B default
    .word case_target[0..upper]

It proves the table extent from the checked unsigned bound and that each
decoded destination is aligned, mapped, decodable, and outside
the inline table. It does not prove what any case does or what input value
selects a particular semantic case.
"""
import hashlib

from capstone.arm_const import ARM_SFT_LSL


MAX_INLINE_SWITCH_ENTRIES = 4096


def _one_instruction(image, address):
    if address & 3:
        raise ValueError(f'ARM instruction address is unaligned: {address:#x}')
    code = image.instructions(address, 4)
    if len(code) != 1 or code[0].address != address or code[0].size != 4:
        raise ValueError(f'Expected one mapped ARM instruction at {address:#x}')
    return code[0]


def _register(ins, operand):
    if operand.type != 1:
        raise ValueError(f'Expected register operand at {ins.address:#x}')
    return ins.reg_name(operand.reg)


def _immediate(ins, operand):
    if operand.type != 2 or operand.shift.value:
        raise ValueError(f'Expected unshifted immediate at {ins.address:#x}')
    return operand.imm


def _mapped(image, address, size=4):
    """Require the whole range to lie in one of the image's mapped regions."""
    aliases = getattr(image, 'aliases', None)
    regions = getattr(image, 'regions', None)
    if not aliases or not regions:
        return False
    for alias in aliases:
        physical = address - alias
        for base, data in regions:
            if base <= physical and physical + size <= base + len(data):
                return True
    return False


def _target_instruction(image, address, table_start, table_end, label):
    if address & 3:
        raise ValueError(f'{label} target is not ARM-word aligned: {address:#x}')
    if address < table_end and table_start < address + 4:
        raise ValueError(f'{label} target overlaps the inline table: {address:#x}')
    if not _mapped(image, address, 4):
        raise ValueError(f'{label} target is not in a mapped region: {address:#x}')
    return _one_instruction(image, address)


def verify(image, dispatch_address, *, max_entries=MAX_INLINE_SWITCH_ENTRIES):
    """Return bounded evidence for an ARM32 ``LDRLS pc`` inline switch.

    The table has entries for unsigned indices zero through the checked CMP
    upper bound, inclusive. A directly preceding ``SUB`` is recorded as an
    index-base calculation; this verifier does not infer the caller's input
    domain or assign semantics to table entries.
    """
    if getattr(image, 'arch', None) != 'arm32':
        raise ValueError('Inline ARM switch verification requires an ARM32 image')
    if not isinstance(max_entries, int) or not 1 <= max_entries <= 0x10000:
        raise ValueError('Invalid inline-switch entry limit')
    if dispatch_address & 3:
        raise ValueError(f'ARM dispatch address is unaligned: {dispatch_address:#x}')

    dispatch = _one_instruction(image, dispatch_address)
    if dispatch.mnemonic != 'ldrls' or len(dispatch.operands) != 2:
        raise ValueError('Dispatch is not the checked unsigned LDRLS form')
    if _register(dispatch, dispatch.operands[0]) != 'pc':
        raise ValueError('Dispatch destination is not PC')
    memory = dispatch.operands[1]
    if memory.type != 3:
        raise ValueError('Dispatch source is not a memory operand')
    mem = memory.mem
    if (dispatch.reg_name(mem.base) != 'pc' or not mem.index or mem.disp != 0
            or getattr(mem, 'scale', 1) != 1
            or memory.shift.type != ARM_SFT_LSL or memory.shift.value != 2
            or not dispatch.reg_name(mem.index) or dispatch.writeback):
        raise ValueError('Dispatch is not [PC, index, LSL #2]')
    index_register = dispatch.reg_name(mem.index)

    compare = _one_instruction(image, dispatch_address - 4)
    if compare.mnemonic != 'cmp' or len(compare.operands) != 2:
        raise ValueError('LDRLS is not immediately preceded by CMP')
    if _register(compare, compare.operands[0]) != index_register:
        raise ValueError('CMP does not bound the dispatch index register')

    bound_operand = compare.operands[1]
    bound_setup = None
    if bound_operand.type == 2:
        upper_index = _immediate(compare, bound_operand)
    elif bound_operand.type == 1:
        bound_register = _register(compare, bound_operand)
        if bound_register == index_register:
            raise ValueError('CMP compares the dispatch index against itself')
        bound_setup = _one_instruction(image, dispatch_address - 8)
        if (bound_setup.mnemonic not in ('mov', 'movw')
                or len(bound_setup.operands) != 2
                or _register(bound_setup, bound_setup.operands[0]) != bound_register):
            raise ValueError('CMP bound register lacks an adjacent immediate setup')
        upper_index = _immediate(bound_setup, bound_setup.operands[1])
    else:
        raise ValueError('CMP upper bound is neither an immediate nor a checked register')

    if upper_index < 0:
        raise ValueError('CMP upper bound is negative')
    entry_count = upper_index + 1
    if entry_count > max_entries:
        raise ValueError(f'Inline switch exceeds the {max_entries}-entry bound')

    # Only recognize a base adjustment when it is immediately before the
    # checked upper-bound setup. It is metadata, not a claim about valid inputs.
    adjustment_address = dispatch_address - (12 if bound_setup else 8)
    try:
        adjustment = _one_instruction(image, adjustment_address)
    except ValueError:
        adjustment = None
    index_base = None
    input_register = index_register
    if (adjustment is not None and adjustment.mnemonic == 'sub'
            and len(adjustment.operands) == 3
            and _register(adjustment, adjustment.operands[0]) == index_register
            and adjustment.operands[1].type == 1
            and adjustment.operands[2].type == 2
            and adjustment.operands[2].shift.value == 0):
        index_base = _immediate(adjustment, adjustment.operands[2])
        input_register = _register(adjustment, adjustment.operands[1])

    default_branch = _one_instruction(image, dispatch_address + 4)
    if (default_branch.mnemonic != 'b' or len(default_branch.operands) != 1
            or default_branch.operands[0].type != 2):
        raise ValueError('LDRLS is not followed by an unconditional default branch')
    default_target = default_branch.operands[0].imm

    table_start = dispatch_address + 8
    table_size = entry_count * 4
    table_end = table_start + table_size
    table_bytes = image.read(table_start, table_size)
    targets = image.words(table_start, entry_count)
    _target_instruction(image, default_target, table_start, table_end, 'Default')

    checked_targets = set()
    for target in targets:
        if target not in checked_targets:
            _target_instruction(image, target, table_start, table_end, 'Case')
            checked_targets.add(target)

    proof_start = (adjustment.address if index_base is not None else
                   bound_setup.address if bound_setup else compare.address)
    proof_size = dispatch_address + 8 - proof_start
    return {
        'dispatch': {
            'address': proof_start,
            'size': proof_size,
            'sha256': hashlib.sha256(image.read(proof_start, proof_size)).hexdigest(),
        },
        'index_register': index_register,
        'input_register': input_register,
        'index_base': index_base,
        'upper_index': upper_index,
        'entry_count': entry_count,
        'default_target': default_target,
        'table': {
            'address': table_start,
            'size': table_size,
            'end': table_end,
            'sha256': hashlib.sha256(table_bytes).hexdigest(),
        },
        'case_targets': sorted(checked_targets),
    }


def main():
    import argparse
    import json
    from .firmware_image import FirmwareImage

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('firmware')
    parser.add_argument('dispatch', type=lambda value: int(value, 0))
    parser.add_argument('--unit', default='main')
    args = parser.parse_args()
    print(json.dumps(verify(FirmwareImage(args.firmware, unit=args.unit), args.dispatch), indent=2))


if __name__ == '__main__':
    main()
