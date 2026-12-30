#!/usr/bin/env python3
"""Bind the tone extensions to the selected body's stock HIGHLIGHT, SHADOW and
COLOR settings and verify the stock SHOOTING MENU and Q node tables they extend."""
from hashlib import sha256
from pathlib import Path
import struct

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs, StockInputError, run_generator

END_KEY = 0x7ffffffe
MAX_ROWS = 512
# Shown row orders, +4 .. -2 (extensions.c reads them through TONE_*_ORDER): HIGHLIGHT and SHADOW put the
# added +4 .. +2.5 (keys 13..10) first and interleave the half steps (6..9); COLOR puts +4/+3 first, -3/-4 last.
ORDERS = dict(tone=[13, 12, 11, 10, 0, 6, 1, 7, 2, 8, 3, 9, 4], color=[6, 7, 0, 1, 2, 3, 4, 8, 9])


def node(firmware, pointer):
    """The node's fields at the offsets of the node ABI this body compiles."""
    return dict(zip(firmware.NATIVE_NODE_FIELDS, firmware.native_node(pointer)))


def setting_id(firmware, name):
    by_name = {value: code for code, value in firmware.setting_names.items()}
    value = by_name.get(name)
    if type(value) is not int or not 0 < value < 0x7000:
        raise StockInputError('Tone setting name is not located: ' + name)
    return value


def shooting_rows(firmware, menu='ui_shooting_menu_node'):
    """Key/child pairs of a menu's children table, through END."""
    read = firmware.read
    children = node(firmware, firmware.symbol(menu))['item_array']
    table = []
    for index in range(MAX_ROWS):
        key, child = struct.unpack('<2I', read(children + 8*index, 8))
        if key == END_KEY:
            return table
        table.append((key, child))
    raise StockInputError('Unterminated SHOOTING MENU children table')


def stock_names(firmware, stem, node, children, records):
    """Declarations of the named stock node and tables at the located addresses.
    Hooks name them, so each target's stock words are checked through its map."""
    lines = [f'extern struct x70_menu_node ui_{stem}_node;']
    for suffix, address, kind in (('node', node, None), ('children', children, 'x70_menu_child'),
                                  ('records', records, 'x70_menu_record')):
        if address is None:
            continue
        symbol = f'ui_{stem}_{suffix}'
        if firmware.symbol(symbol) != address:
            raise StockInputError(f'{symbol} is not the located {suffix} {address:#x}')
        if kind:
            lines.append(f'extern const struct {kind} {symbol}[];')
    return lines


def setting_row(firmware, rows, setting, label):
    """The child node of the one row whose node reports this setting
    (X70 keys: SHOOTING MENU HIGHLIGHT 0x1d, SHADOW 0x1e, COLOR 3, SHARPNESS
    0x1c; RAW CONVERSION 8, 9, 5)."""
    found = [child for key, child in rows if child and node(firmware, child)['setting_id'] == setting]
    if len(found) != 1:
        raise StockInputError(f'{label} does not list setting {setting:#x} exactly once')
    return found[0]


def generate_extensions(out, firmware):
    from decomp.mods.lib.resources.stock_choices import rows as choice_rows
    groups = [('highlight', 'UI_SETP_HIGHLIGHT', 'highlight_tone'),
              ('shadow', 'UI_SETP_SHADOW', 'shadow_tone'), ('color', 'UI_SETP_STILLCOLOR', 'color')]
    menu_rows = shooting_rows(firmware)
    raw_rows = shooting_rows(firmware, 'ui_raw_conversion_node')
    lines = ['/* Generated from checked native menu and Q nodes. */',
             '#define TONE_HS_ORDER {'+','.join(map(str, ORDERS['tone']))+'}',
             '#define TONE_COLOR_ORDER {'+','.join(map(str, ORDERS['color']))+'}']
    for name, setting_name, stem in groups:
        setting = setting_id(firmware, setting_name)
        menu = setting_row(firmware, menu_rows, setting, 'SHOOTING MENU')
        qparent = firmware.native_node(firmware.symbol('ui_qfn_catalog_node'))
        quick = [r['child'] for r in choice_rows(firmware, qparent)
                 if firmware.native_node(r['child'])[2] == setting]
        if len(quick) != 1:
            raise StockInputError('Tone extension requires one Q node')
        # RAW CONVERSION's row: its own setting, the same five stock choices.
        raw_name = 'UI_SETP_RAW_DEV_' + name.upper()
        raw_setting = setting_id(firmware, raw_name)
        raw = setting_row(firmware, raw_rows, raw_setting, 'RAW CONVERSION')
        lines += [f'#define TONE_{name.upper()}_SETTING {setting}u',
                  f'#define TONE_{name.upper()}_RAW_SETTING {raw_setting}u']
        for surface, address, node_stem in [('menu', menu, stem), ('quick', quick[0], stem + '_q'),
                                            ('raw', raw, 'raw_' + stem)]:
            located = firmware.native_node(address)
            rows = choice_rows(firmware, located)
            if len(rows) != 5 or any(r['child'] or r['key'] >= 6 for r in rows):
                raise StockInputError('Tone extension stock child keys changed')
            # Index order is numeric +2 .. -2 on both stock surfaces.
            keys = [r['key'] for r in rows]
            if keys != list(range(5)):
                raise StockInputError('Tone stock keys no longer run +2 through -2')
            records = [r['record'] for r in rows]
            # +4 .. -2: added keys 6..9 (half steps) and 10..13 (+2.5 .. +4), or COLOR's 6..9.
            order = ORDERS['color' if name=='color' else 'tone']
            children = [k if k>=6 else keys[k] for k in order]
            prefix = f'TONE_{name}_{surface}'.upper()
            lines += stock_names(firmware, node_stem, address, located[6], located[7])
            lines += [f'#define {prefix}_NODE ui_{node_stem}_node',
                      f'#define {prefix}_CHILDREN ui_{node_stem}_children',
                      f'#define {prefix}_RECORDS ui_{node_stem}_records',
                      f'#define {prefix}_ORDER {{'+','.join('{'+str(k)+',0}' for k in children)+',{X70_MENU_CHILD_END_KEY,0}}',
                      f'#define {prefix}_KEYS {{{", ".join(str(k) for k in keys)}}}',
                      f'#define {prefix}_DATA {{'+','.join('{{'+','.join(hex(w)+'u' for w in r)+'}}' for r in records)+'}']
    # SHARPNESS keeps its five stock choices; only their popup names change.
    setting = setting_id(firmware, 'UI_SETP_SHARPNESS')
    node_pointer = setting_row(firmware, menu_rows, setting, 'SHOOTING MENU')
    sharpness = firmware.native_node(node_pointer)
    rows = choice_rows(firmware, sharpness)
    if [r['key'] for r in rows] != list(range(5)) or any(r['child'] for r in rows):
        raise StockInputError('SHARPNESS stock child keys changed')
    lines += stock_names(firmware, 'sharpness', node_pointer, None, sharpness[7])
    lines += ['#define TONE_SHARPNESS_MENU_NODE ui_sharpness_node',
              '#define TONE_SHARPNESS_MENU_RECORDS ui_sharpness_records',
              '#define TONE_SHARPNESS_MENU_DATA {'+','.join('{{'+','.join(hex(w)+'u' for w in r['record'])+'}}' for r in rows)+'}']
    out.mkdir(parents=True, exist_ok=True)
    (out/'tone_extensions.generated.h').write_text('\n'.join(lines)+'\n')


def generate(out, firmware_id):
    firmware = StockInputs(firmware_id)
    generate_extensions(out, firmware)
    inputs = dict(firmware.inputs)
    for path in (HERE/'assets.json', HERE/'generate.py',
                 ROOT/'decomp/mods/lib/resources/stock_choice_inputs.py',
                 ROOT/'tools/firmware_registry.py'):
        inputs[str(path.relative_to(ROOT))] = sha256(path.read_bytes()).hexdigest()
    return inputs


if __name__ == '__main__':
    run_generator(generate)
