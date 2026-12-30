#!/usr/bin/env python3
"""Locate the selected body's stock SHOOTING MENU rows that stock-rows can
proxy: their setting, row key, caption and popup node. A body whose SHOOTING
MENU lacks a setting emits nothing for it."""
from hashlib import sha256
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[3]
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs, StockInputError, run_generator

SETTINGS = (('DYNAMIC_RANGE', 'UI_SETP_DRANGE'),)
CAPTION_RECORD_BYTES = 8*4   # the caption is the first word of these records
MAX_ROWS = 512
MAX_VALUES = 16   # x70_stock_rows.h X70_STOCK_ROW_MAX_VALUES


def shooting_rows(firmware):
    node = firmware.menu_node(firmware.symbol('ui_shooting_menu_node'))
    return firmware.menu_children(node['item_array'], MAX_ROWS)


def popup_values(firmware, popup):
    return len(firmware.menu_children(firmware.menu_node(popup)['item_array'], MAX_VALUES))


def located(firmware, rows, name):
    """The one SHOOTING MENU row whose node reports this setting, or None."""
    by_name = {value: code for code, value in firmware.setting_names.items()}
    setting = by_name.get(name)
    if setting is None:
        return None
    found = [(key, index, child) for index, (key, child) in enumerate(rows)
             if child and firmware.menu_node(child)['setting_id'] == setting]
    if not found:
        return None
    if len(found) != 1:
        raise StockInputError(f'SHOOTING MENU lists {name} more than once')
    key, index, popup = found[0]
    if firmware.fact('menu_tree')['descriptor']['record_bytes'] != CAPTION_RECORD_BYTES:
        # LP64 (X-Processor 5) records are 0x60 bytes whose caption slot is not located.
        raise StockInputError(f'{name} row caption slot is located in 32-byte menu records only')
    records = firmware.menu_node(firmware.symbol('ui_shooting_menu_node'))['handlers_pointer']
    caption = firmware.word(records + CAPTION_RECORD_BYTES*index)
    if not 0 < caption < 0x10000:
        raise StockInputError(f'{name} row caption is not a catalog resource')
    popup_values(firmware, popup)
    return dict(setting=setting, key=key, caption=caption, popup=popup)


def generate(out, firmware_id):
    firmware = StockInputs(firmware_id)
    rows = shooting_rows(firmware)
    values = {macro: value for macro, name in SETTINGS if (value := located(firmware, rows, name))}
    inputs = dict(firmware.inputs)
    for path in (HERE/'assets.json', HERE/'generate.py',
                 ROOT/'decomp/mods/lib/resources/stock_choice_inputs.py'):
        inputs[str(path.relative_to(ROOT))] = sha256(path.read_bytes()).hexdigest()
    out.mkdir(parents=True, exist_ok=True)
    (out/'stock_rows_target.h').write_text(
        '/* Generated from the selected firmware setting names and SHOOTING MENU table. */\n'
        '#ifndef STOCK_ROWS_TARGET_H\n#define STOCK_ROWS_TARGET_H\n'
        + ''.join(f'#define X70_STOCK_ROW_{macro} 1\n'
                  f'#define X70_STOCK_ROW_{macro}_SETTING {value["setting"]:#x}u\n'
                  f'#define X70_STOCK_ROW_{macro}_KEY {value["key"]:#x}\n'
                  f'#define X70_STOCK_ROW_{macro}_CAPTION {value["caption"]:#x}u\n'
                  f'#define X70_STOCK_ROW_{macro}_POPUP {value["popup"]:#x}u\n'
                  for macro, value in values.items())
        + '#endif\n')
    return inputs


if __name__ == '__main__':
    run_generator(generate)
