#!/usr/bin/env python3
"""Bind NOISE REDUCTION levels to the selected body's stock setting ID and
verify the stock node tables that the mod replaces."""
from hashlib import sha256
import json
from pathlib import Path
import struct

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[4]
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs, StockInputError, run_generator

SETTING_NAME = 'UI_SETP_NR'
END_KEY = 0x7ffffffe
STOCK_KEYS = (4, 3, 2, 1, 0)
STOCK_RECORDS = 5
NODE_TABLES = ('ui_noise_reduction_menu', 'ui_noise_reduction_q')
MAX_ROWS = 512
# cfgdata key tables read by the option-list stage lines (exr2/stage_lines.c). The
# decomp names the first two scan_extended_gain_base / scan_extended_gain_kind
# (file-local); the symbol map lists them by address only. Lengths: ISO classes x option_164 rows, and 10 classes x 5 NR.
KEY_TABLES = (('NOISE_REDUCTION_TEXTURE_BASE_KEYS', 'g_01448c1c', 10),
              ('NOISE_REDUCTION_TEXTURE_FACTOR_KEYS', 'g_01448ea4', 50),
              ('NOISE_REDUCTION_WIDE_FIELD_KEYS', 'scan_component_lower_keys', 10))


def setting_id(firmware):
    names = firmware.fact('menu_setting_names')
    if not isinstance(names, dict):
        raise StockInputError('NOISE REDUCTION setting-name table is not a mapping')
    value = names.get(SETTING_NAME)
    if type(value) is not int or not 0 < value < 0x7000:
        raise StockInputError('NOISE REDUCTION setting name is not located: ' + SETTING_NAME)
    if firmware.setting_names.get(value) != SETTING_NAME:
        raise StockInputError('NOISE REDUCTION setting ID is ambiguous: ' + SETTING_NAME)
    return value


def word(read, address):
    return struct.unpack('<I', read(address, 4))[0]


def rows(read, address):
    """Key/child pairs of a stock children table, through its END key."""
    table = []
    for index in range(MAX_ROWS):
        key, child = struct.unpack('<2I', read(address + 8*index, 8))
        table.append((key, child))
        if key == END_KEY:
            return table
    raise StockInputError(f'Unterminated stock children table at {address:#x}')


def node_layout(firmware):
    """Children/records node-field offsets from the located descriptor (X70
    36-byte nodes read them at +0x18/+0x1c; x100t's 44-byte EXR-II node at
    +0x20/+0x24)."""
    fields = firmware.fact('menu_tree')['descriptor']['fields']
    if 'item_array' not in fields or 'handlers_pointer' not in fields:
        raise StockInputError('Located menu descriptor lacks item_array/handlers_pointer')
    return fields['item_array'], fields['handlers_pointer']


def verify_node_table(firmware, name):
    """The node points at its children and records; keys 4..0 then END."""
    read = firmware.read
    child_offset, record_offset = node_layout(firmware)
    node = firmware.symbol(name + '_node')
    children = firmware.symbol(name + '_children')
    records = firmware.symbol(name + '_records')
    if word(read, node + child_offset) != children or word(read, node + record_offset) != records:
        raise StockInputError(f'NOISE REDUCTION node {name} does not point at its tables')
    table = rows(read, children)
    if [key for key, _ in table] != list(STOCK_KEYS) + [END_KEY] or any(child for _, child in table):
        raise StockInputError(f'NOISE REDUCTION children table {name} differs from the checked layout')
    read(records, 8*4*STOCK_RECORDS)  # the record table is fully mapped
    return node


def parent_key(firmware, parent_name, node):
    """The only key under which the parent's children table lists node."""
    parent = firmware.symbol(parent_name)
    child_offset, _ = node_layout(firmware)
    keys = [key for key, child in rows(firmware.read, word(firmware.read, parent + child_offset))
            if child == node and key != END_KEY]
    if len(keys) != 1:
        raise StockInputError(f'{parent_name} does not list the NOISE REDUCTION row exactly once')
    return keys[0]


def key_tables(firmware):
    """{macro: keys}: 16-bit cfgdata keys copied from the stock tables."""
    tables = {}
    for macro, name, count in KEY_TABLES:
        address = firmware.symbol(name)
        keys = list(struct.unpack(f'<{count}H', firmware.read(address, 2*count)))
        if any(not 0 < key < 0x10000 for key in keys):
            raise StockInputError(f'{name} does not hold cfgdata keys')
        tables[macro] = keys
    return tables


def generate(out, firmware_id):
    firmware = StockInputs(firmware_id)
    value = setting_id(firmware)
    menu = verify_node_table(firmware, NODE_TABLES[0])
    verify_node_table(firmware, NODE_TABLES[1])
    menu_key = parent_key(firmware, 'ui_shooting_menu_node', menu)
    firmware.json(firmware.entry['_dir']/'firmware.json')
    inputs = dict(firmware.inputs)
    for path in (HERE/'assets.json', HERE/'generate.py',
                 ROOT/'decomp/mods/lib/resources/stock_choice_inputs.py',
                 ROOT/'tools/firmware_registry.py'):
        inputs[str(path.relative_to(ROOT))] = sha256(path.read_bytes()).hexdigest()
    out.mkdir(parents=True, exist_ok=True)
    (out/'noise_reduction_setting.generated.h').write_text(
        '/* Generated from the selected firmware setting-name facts and stock node tables. */\n'
        '#ifndef NOISE_REDUCTION_SETTING_GENERATED_H\n#define NOISE_REDUCTION_SETTING_GENERATED_H\n'
        f'#define NOISE_REDUCTION_SETTING {value:#x}u\n'
        f'#define NOISE_REDUCTION_MENU_KEY {menu_key:#x}u\n'
        + ''.join(f'#define {macro} {{{", ".join(hex(k) for k in keys)}}}\n'
                  for macro, keys in key_tables(firmware).items())
        + '#endif\n')
    (out/'noise_reduction_setting.generated.json').write_text(json.dumps(dict(
        firmware_id=firmware_id, firmware_sha256=firmware.entry['source']['sha256'],
        settings={SETTING_NAME: value}, menu_key=menu_key,
        node_tables=list(NODE_TABLES), children=list(STOCK_KEYS)), indent=2)+'\n')
    return inputs


if __name__ == '__main__':
    run_generator(generate)
