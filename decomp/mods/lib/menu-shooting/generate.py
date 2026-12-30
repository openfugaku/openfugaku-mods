#!/usr/bin/env python3
"""Count the selected body's stock shooting-menu rows from its own tables.

Setting anchors are separate libraries (anchors.py): menu-shooting/dynamic-range
and menu-shooting/quality."""
from hashlib import sha256
from pathlib import Path
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs,StockInputError,run_generator

MAX_ROWS=256

def shooting_rows(stock):
    """Rows before the end key, with the node's located child/record pointers."""
    node=stock.menu_node(stock.symbol('ui_shooting_menu_node'))
    children=stock.symbol('ui_shooting_menu_children')
    if (node['item_array']!=children
            or node['handlers_pointer']!=stock.symbol('ui_shooting_menu_records')):
        raise StockInputError('Shooting menu node does not own the located child/record tables')
    rows=len(stock.menu_children(children,MAX_ROWS))
    if not rows:raise StockInputError('Shooting menu has no stock rows')
    return rows

def generate(out,firmware_id):
    stock=StockInputs(firmware_id)
    rows=shooting_rows(stock)
    out.mkdir(parents=True,exist_ok=True)
    (out/'menu_shooting_target.h').write_text(
        '/* Generated from the selected body\'s stock shooting-menu child table. */\n'
        '#ifndef FUJIMOD_MENU_SHOOTING_TARGET_H\n#define FUJIMOD_MENU_SHOOTING_TARGET_H\n'
        f'#define SHOOTING_ROWS {rows}\n'
        '#endif\n')
    path=Path(__file__).resolve()
    stock.inputs[str(path.relative_to(path.parents[4]))]=sha256(path.read_bytes()).hexdigest()
    return stock.inputs

if __name__=='__main__':run_generator(generate)
