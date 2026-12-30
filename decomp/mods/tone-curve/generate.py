#!/usr/bin/env python3
"""Bind TONE CURVE to the selected body's stock HIGHLIGHT and SHADOW TONE
setting IDs and to the SHOOTING MENU rows that open them."""
from hashlib import sha256
import json
from pathlib import Path
import struct

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs, StockInputError, run_generator
from decomp.mods.lib.session_ui.native_inputs import ui_hold_offset

SETTINGS = (('HIGHLIGHT', 'UI_SETP_HIGHLIGHT'), ('SHADOW', 'UI_SETP_SHADOW'))
# The function lock stock's SHOOTING MENU row query applies to both rows.
FUNCTION_LOCK = 'UI_SETP_FUNCLOCK_REC_MENU'
END_KEY = 0x7ffffffe
MAX_ROWS = 512


def node(firmware, pointer):
    """The node's fields at the offsets of the node ABI this body compiles."""
    return dict(zip(firmware.NATIVE_NODE_FIELDS, firmware.native_node(pointer)))


def setting_id(firmware, name):
    by_name = {value: code for code, value in firmware.setting_names.items()}
    value = by_name.get(name)
    if type(value) is not int or not 0 < value < 0x7000:
        raise StockInputError('TONE CURVE setting name is not located: ' + name)
    return value


def shooting_rows(firmware):
    """Key/child pairs of the SHOOTING MENU children table, through END."""
    read = firmware.read
    children = node(firmware, firmware.symbol('ui_shooting_menu_node'))['item_array']
    table = []
    for index in range(MAX_ROWS):
        key, child = struct.unpack('<2I', read(children + 8*index, 8))
        if key == END_KEY:
            return table
        table.append((key, child))
    raise StockInputError('Unterminated SHOOTING MENU children table')


def row(firmware, rows, setting):
    """Key and row index of the only SHOOTING MENU row whose node reports
    this setting."""
    found = [(key, index) for index, (key, child) in enumerate(rows)
             if child and node(firmware, child)['setting_id'] == setting]
    if len(found) != 1:
        raise StockInputError(f'SHOOTING MENU does not list setting {setting:#x} exactly once')
    return found[0]


def caption(firmware, index):
    """The stock row's caption resource (its record's first word): the
    TONE CURVE row shows its icon glyph."""
    records = node(firmware, firmware.symbol('ui_shooting_menu_node'))['handlers_pointer']
    record_bytes = firmware.fact('menu_tree')['descriptor']['record_bytes']
    value = struct.unpack('<I', firmware.read(records + record_bytes*index, 4))[0]
    if not 0 < value < 0x10000:
        raise StockInputError('HIGHLIGHT TONE row caption is not a catalog resource')
    return value


def generate(out, firmware_id):
    firmware = StockInputs(firmware_id)
    rows = shooting_rows(firmware)
    values = {}
    for macro, name in SETTINGS:
        setting = setting_id(firmware, name)
        key, index = row(firmware, rows, setting)
        values[macro] = dict(setting=setting, key=key, caption=caption(firmware, index))
    function_lock = setting_id(firmware, FUNCTION_LOCK)
    hold = ui_hold_offset(firmware)
    inputs = dict(firmware.inputs)
    for path in (HERE/'assets.json', HERE/'generate.py',
                 ROOT/'decomp/mods/lib/resources/stock_choice_inputs.py',
                 ROOT/'decomp/mods/lib/session-ui/native_inputs.py',
                 ROOT/'tools/firmware_registry.py'):
        inputs[str(path.relative_to(ROOT))] = sha256(path.read_bytes()).hexdigest()
    out.mkdir(parents=True, exist_ok=True)
    (out/'tone_curve_setting.generated.h').write_text(
        '/* Generated from the selected firmware setting names and SHOOTING MENU table. */\n'
        '#ifndef TONE_CURVE_SETTING_GENERATED_H\n#define TONE_CURVE_SETTING_GENERATED_H\n'
        + ''.join(f'#define TONE_CURVE_{macro}_SETTING {value["setting"]:#x}u\n'
                  f'#define TONE_CURVE_{macro}_KEY {value["key"]:#x}\n'
                  f'#define TONE_CURVE_{macro}_CAPTION {value["caption"]:#x}u\n'
                  for macro, value in values.items())
        + f'#define TONE_CURVE_FUNCTION_LOCK_SETTING {function_lock:#x}\n'
        + f'#define TONE_CURVE_UI_HOLD_OFFSET {hold:#x}u\n'
        + '#endif\n')
    (out/'tone_curve_setting.generated.json').write_text(json.dumps(dict(
        firmware_id=firmware_id, firmware_sha256=firmware.entry['source']['sha256'],
        settings={name: values[macro] for macro, name in SETTINGS},
        function_lock={FUNCTION_LOCK: function_lock}, ui_hold_offset=hold), indent=2)+'\n')
    return inputs


if __name__ == '__main__':
    run_generator(generate)
