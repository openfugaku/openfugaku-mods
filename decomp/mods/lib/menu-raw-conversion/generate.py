#!/usr/bin/env python3
"""Count the selected body's stock RAW CONVERSION rows from its own tables."""
from hashlib import sha256
from pathlib import Path
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs,StockInputError,run_generator

END_KEY=0x7ffffffe
MAX_ROWS=64

# record_transition_state's playback view step: stock sets it to 3 while one
# of its RAW CONVERSION pickers is open and MENU/OK returns it to 2. lib/menu
# opens its own pickers and sets it as stock would. The halfword is the body's
# located RAW_CONVERSION_PICKER_STEP (tools/bringup/locators/raw_conversion.py):
# X70 1.10 +0x108, X100T 1.11 +0x11a, X20 1.03 +0x120.
PICKER_STEP='RAW_CONVERSION_PICKER_STEP'

def picker_step_offset(stock):
    """The located record_transition_state halfword of the picker step."""
    field=stock.fact('mod_layouts')['fields'].get(PICKER_STEP) or {}
    if field.get('status')!='reviewed':
        raise StockInputError(f'{stock.firmware_id}: {PICKER_STEP} is not located: '
                              +str(field.get('reason') or 'not published'))
    return field['constants']['OFFSET']

def raw_conversion_rows(stock):
    """Rows before the end key, with the node's located child/record words."""
    descriptor=stock.fact('menu_tree')['descriptor']
    node=stock.symbol('ui_raw_conversion_node')
    children=stock.symbol('ui_raw_conversion_children')
    records=stock.symbol('ui_raw_conversion_records')
    if (descriptor['child_bytes']!=8 or descriptor['end_key']!=END_KEY
            or stock.word(node+descriptor['children_offset'])!=children
            or stock.word(node+descriptor['records_offset'])!=records):
        raise StockInputError('RAW CONVERSION node does not own the located child/record tables')
    for row in range(MAX_ROWS):
        if stock.word(children+row*8)==END_KEY:
            if not row:raise StockInputError('RAW CONVERSION has no stock rows')
            return row
    raise StockInputError('RAW CONVERSION child table has no end key')

def generate(out,firmware_id):
    stock=StockInputs(firmware_id)
    rows=raw_conversion_rows(stock)
    step=picker_step_offset(stock)
    out.mkdir(parents=True,exist_ok=True)
    (out/'menu_raw_conversion_target.h').write_text(
        '/* Generated from the selected body\'s stock RAW CONVERSION child table. */\n'
        '#ifndef FUJIMOD_MENU_RAW_CONVERSION_TARGET_H\n#define FUJIMOD_MENU_RAW_CONVERSION_TARGET_H\n'
        f'#define RAW_CONVERSION_ROWS {rows}\n'
        f'#define RAW_CONVERSION_VIEW_STEP_OFFSET {step:#x}u\n'
        '#endif\n')
    path=Path(__file__).resolve()
    stock.inputs[str(path.relative_to(path.parents[4]))]=sha256(path.read_bytes()).hexdigest()
    return stock.inputs

if __name__=='__main__':run_generator(generate)
