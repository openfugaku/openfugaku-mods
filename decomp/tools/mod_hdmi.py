"""Checked HDMI through-start panel hook selection for native handlers."""
import hashlib
import json
from tools.bringup.locators import operation_through, symbol_resolution
from decomp.tools import stock_code

SYMBOL = operation_through.SYMBOL
HOOK = 'hdmi_rec_movdc_thunk'
SOURCE_OFFSET = 0x288


def _checked_body(read, row, side, firmware):
    if row.get('kind') != 'function' or row.get('name') != SYMBOL:
        raise ValueError('HDMI through hook requires its checked function mapping')
    if row.get('x70_unit' if side == 'x70' else 'other_unit', 'main') != 'main':
        raise ValueError('HDMI through hook requires the checked main unit')
    entry = int(row[side + '_address'], 0)
    if firmware == 'x70-110' and entry != symbol_resolution.reference_symbols()[SYMBOL]:
        raise ValueError('HDMI through hook canonical source entry differs')
    ranges = json.loads(row[side + '_ranges'])
    size = 864 if firmware == 'x70-110' else 860
    if ranges != [[entry, entry + size]]:
        raise ValueError('HDMI through hook requires one complete handler extent')
    digest = hashlib.sha256(read(entry, size)).hexdigest()
    mapped_digest = row.get(side + '_sha256')
    if (digest != operation_through.BODY_HASHES[firmware]
            or mapped_digest is not None and digest != mapped_digest
            or firmware != 'x70-110' and not mapped_digest):
        raise ValueError('HDMI through hook complete handler hash differs')
    offsets = operation_through.PANEL_WINDOWS[firmware]
    for field, mnemonic, operands in (
            ('panel', 'ldr', 'r3, [r3, #0x128]'),
            ('compare_zero', 'cmp', 'r3, r2'),
            ('compare_three', 'cmpne', 'r3, #3'),
            ('state_value', 'mov', 'r2, #3'),
            ('state_store', 'str', 'r2, [r3, #0x1c]')):
        ins = stock_code.instruction(read, entry + offsets[field])
        if (ins.mnemonic, ins.op_str) != (mnemonic, operands):
            raise ValueError('HDMI through handler panel/state instruction differs: ' + field)
    zero = stock_code.instruction(read, entry + operation_through.PANEL_ZERO_OFFSETS[firmware])
    if (zero.mnemonic, zero.op_str) != ('mov', 'r2, #0'):
        raise ValueError('HDMI through panel comparison lacks checked zero register')
    site = entry + offsets['compare_zero']
    word = int.from_bytes(read(site, 4), 'little')
    if word != 0xe1530002:
        raise ValueError('HDMI through comparison word differs')
    return dict(entry=entry, ranges=ranges, size=size, sha256=digest,
                offset=offsets['compare_zero'], address=site,
                resume_offset=offsets['compare_three'], expected_word=word)


def resolve_pair(target, rows, source_read, target_read):
    firmware = target.get('firmware')
    if firmware not in operation_through.BODY_HASHES:
        raise ValueError('HDMI through hook has no reviewed native contract')
    row = rows.get(SYMBOL)
    if not row:
        raise ValueError('HDMI through handler mapping is unavailable')
    source = _checked_body(source_read, row, 'x70', 'x70-110')
    selected = _checked_body(target_read, row, 'other', firmware)
    if source['offset'] != SOURCE_OFFSET:
        raise ValueError('HDMI source panel hook offset differs')
    return dict(source=source, target=selected)


def site_policy(target, rows):
    context = None
    def verify(hook, row, source_read, target_read, source_address):
        nonlocal context
        if hook.get('mod') != 'lib-screen/exr2/panel-mirror' or hook.get('name') != HOOK:
            return None
        if (hook.get('kind') != 5 or hook.get('site') != (SYMBOL, SOURCE_OFFSET)
                or hook.get('expected') != 0xe1530002 or hook.get('expected_symbol')):
            raise ValueError('HDMI through panel hook declaration differs')
        if context is None:
            context = resolve_pair(target, rows, source_read, target_read)
        source, selected = context['source'], context['target']
        if source_address != source['address']:
            raise ValueError('HDMI source panel hook address differs')
        return dict(name=HOOK, symbol=SYMBOL, offset=selected['offset'],
                    x70_address=source_address, address=selected['address'],
                    other_unit=row.get('other_unit', 'main'),
                    x70_word=source['expected_word'], stock_word=selected['expected_word'],
                    expected_word=selected['expected_word'], normalized=None, kind=5,
                    semantic_site=dict(hdmi_through_panel=context))
    return verify
