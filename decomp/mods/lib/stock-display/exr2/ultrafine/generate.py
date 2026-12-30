#!/usr/bin/env python3
"""The selected body's FINE display items and the ULTRAFINE artwork that replaces them."""
from hashlib import sha256
import json
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[5]
from tools import stock_facts
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs, StockInputError, run_generator

SETTING_NAME = 'UI_SETP_QUALITY'
# IMAGE SIZE: the information screen classifies its value 0..11 as L, M or S.
PIXEL_SETTING_NAME = 'UI_SETP_PIXEL'


def setting_id(firmware, name=SETTING_NAME):
    names = firmware.fact('menu_setting_names')
    if not isinstance(names, dict):
        raise StockInputError('JPEG Max setting-name table is not a mapping')
    value = names.get(name)
    if type(value) is not int or not 0 < value < 0x7000:
        raise StockInputError('JPEG Max setting name is not located: ' + name)
    names = firmware.setting_names
    if names.get(value) != name:
        raise StockInputError('JPEG Max setting ID is ambiguous: ' + name)
    return value


ARTWORK = frozenset({'jpeg_ultra_fine_sidebar', 'jpeg_ultra_fine_q', 'jpeg_ultra_fine_message',
                     'jpeg_ultra_fine_letter',
                     'jpeg_ultra_fine_quality', 'jpeg_ultra_fine_size_s', 'jpeg_ultra_fine_size_m',
                     'jpeg_ultra_fine_size_l'})


def resource_id(text, where):
    if not isinstance(text, str) or not text.startswith('0x'):
        raise StockInputError(where + ' must be a hexadecimal resource ID string')
    value = int(text, 16)
    if not 0 < value <= 0xffffffff:
        raise StockInputError(where + ' is outside the resource ID range')
    return value


def display(path, firmware_id):
    """The body's FINE artwork that ULTRAFINE replaces, from its reviewed table."""
    if not path.is_file():
        raise StockInputError('JPEG Max display table is not reviewed: ' + str(path.relative_to(ROOT)))
    document = json.loads(path.read_text())
    if document.get('schema') != 1 or document.get('firmware_id') != firmware_id:
        raise StockInputError('JPEG Max display table names another firmware or schema')
    rows = document.get('replacements')
    if not isinstance(rows, list) or not rows:
        raise StockInputError('JPEG Max display table has no replacements')
    replacements = {}
    for index, row in enumerate(rows):
        stock = resource_id(row.get('stock'), f'replacements[{index}].stock')
        if row.get('artwork') not in ARTWORK or stock in replacements:
            raise StockInputError(f'replacements[{index}] names unknown artwork or repeats a stock ID')
        if row.get('box', 'stock') not in ('stock', 'artwork'):
            raise StockInputError(f'replacements[{index}].box must be stock or artwork')
        replacements[stock] = (row['artwork'], int(row.get('box') == 'artwork'))
    plate = document.get('info_plate')
    plate = None if plate is None else resource_id(plate, 'info_plate')
    captions = document.get('fn_captions')
    if captions is not None:
        if not isinstance(captions, dict) or set(captions) != {'fine', 'fine_raw'}:
            raise StockInputError('fn_captions must name the fine and fine_raw templates')
        captions = {key: resource_id(value, 'fn_captions.' + key) for key, value in captions.items()}
    return replacements, plate, captions


def generate(out, firmware_id):
    firmware = StockInputs(firmware_id)
    value = setting_id(firmware)
    firmware.json(firmware.entry['_dir']/'firmware.json')
    inputs = dict(firmware.inputs)
    table = stock_facts.ledger_file(firmware_id, 'jpeg-max-display.json')
    replacements, plate, captions = display(table, firmware_id)
    inputs[str(table.relative_to(ROOT))] = sha256(table.read_bytes()).hexdigest()
    for path in (HERE/'assets.json', HERE/'generate.py',
                 ROOT/'decomp/mods/lib/resources/stock_choice_inputs.py',
                 ROOT/'tools/firmware_registry.py'):
        inputs[str(path.relative_to(ROOT))] = sha256(path.read_bytes()).hexdigest()
    out.mkdir(parents=True, exist_ok=True)
    (out/'jpeg_max_display.generated.h').write_text(
        '/* Generated from the selected firmware jpeg-max-display.json. */\n'
        '#ifndef JPEG_MAX_DISPLAY_GENERATED_H\n#define JPEG_MAX_DISPLAY_GENERATED_H\n'
        f'#define JPEG_MAX_QUALITY_SETTING {value:#x}u\n'
        '#define JPEG_MAX_DISPLAY_ARTWORK(X) '
        + ' '.join(sorted(f'X({name})' for name in {name for name, _ in replacements.values()})) + '\n'
        '#define JPEG_MAX_DISPLAY_REPLACEMENTS(X) '
        + ' '.join(f'X({stock:#x}u, {name}, {box})' for stock, (name, box) in replacements.items()) + '\n'
        + (f'#define JPEG_MAX_INFO_PLATE {plate:#x}u\n'
           f'#define JPEG_MAX_PIXEL_SETTING {setting_id(firmware, PIXEL_SETTING_NAME):#x}u\n'
           if plate is not None else '')
        + (f'#define JPEG_MAX_FN_CAPTION_FINE {captions["fine"]:#x}u\n'
           f'#define JPEG_MAX_FN_CAPTION_FINE_RAW {captions["fine_raw"]:#x}u\n' if captions else '')
        + '#endif\n')
    return inputs


if __name__ == '__main__':
    run_generator(generate)
