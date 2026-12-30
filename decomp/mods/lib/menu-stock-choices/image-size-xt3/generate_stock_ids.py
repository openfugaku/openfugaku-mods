#!/usr/bin/env python3
"""Generate the stock setting IDs of the EXR II IMAGE SIZE lists for the selected firmware."""
from hashlib import sha256
import json
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[4]
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs, StockInputError, run_generator

NAMES = {
    'PIXEL': 'UI_SETP_PIXEL',
    'MOVIE_PIXEL_MODE': 'UI_SETP_MOVIE_PIXEL_MODE',
    'GPS_SET': 'UI_SETP_GPS_SET',
    'UNDERWATER': 'UI_SETP_UNDERWATER',
}


def setting_ids(firmware):
    names = firmware.fact('menu_setting_names')
    if not isinstance(names, dict):
        raise StockInputError('Located menu setting name table is not a map')
    result = {}
    for field, name in NAMES.items():
        value = names.get(name)
        if type(value) is not int or not 0 < value < 0x7000:
            raise StockInputError('Aspect-ratio setting name is not located: ' + name)
        if sum(type(candidate) is int and candidate == value for candidate in names.values()) != 1:
            raise StockInputError('Aspect-ratio setting ID is ambiguous: ' + name)
        result[field] = value
    return result


def size_texts(firmware):
    """IMAGE SIZE's L/M/S 3:2 label texts (its popup records' word 1 for keys
    1, 5, 9): 0x30e/0x316/0x31e on the X70 and X-E2S, 0x2cb/0x2d3/0x2db on the
    X100T."""
    from decomp.mods.lib.resources.stock_choices import rows
    node = firmware.symbol('ui_image_size_picker_node')
    node = node.get('address') if isinstance(node, dict) else node
    records = {row['key']: row['record'] for row in rows(firmware, firmware.native_node(node))}
    result = {}
    for field, key in (('L', 1), ('M', 5), ('S', 9)):
        text = records.get(key, (None, None))[1]
        if type(text) is not int or not 0 < text < 0x10000:
            raise StockInputError('IMAGE SIZE label text is not located: ' + field)
        result[field] = text
    return result


def generate(out, firmware_id):
    firmware = StockInputs(firmware_id)
    ids = setting_ids(firmware)
    texts = size_texts(firmware)
    firmware.json(firmware.entry['_dir']/'firmware.json')
    inputs = dict(firmware.inputs)
    for path in (HERE/'assets.json', HERE/'generate_stock_ids.py',
                 HERE.parents[1]/'resources/stock_choice_inputs.py',
                 ROOT/'tools/firmware_registry.py'):
        inputs[str(path.relative_to(ROOT))] = sha256(path.read_bytes()).hexdigest()
    out.mkdir(parents=True, exist_ok=True)
    settings = {NAMES[field]: value for field, value in ids.items()}
    (out/'shape_aspect_ratio_stock_ids.generated.h').write_text(
        '/* Generated from the selected firmware setting-name facts. */\n'
        '#ifndef SHAPE_ASPECT_RATIO_STOCK_IDS_GENERATED_H\n'
        '#define SHAPE_ASPECT_RATIO_STOCK_IDS_GENERATED_H\n' +
        ''.join(f'#define SHAPE_ASPECT_RATIO_NATIVE_{field}_SETTING {value:#x}u\n'
                for field, value in ids.items()) +
        ''.join(f'#define SHAPE_ASPECT_RATIO_NATIVE_SIZE_{field}_TEXT {value:#x}u\n'
                for field, value in texts.items()) +
        '#endif\n')
    (out/'shape_aspect_ratio_stock_ids.generated.json').write_text(json.dumps(dict(
        firmware_id=firmware_id, firmware_sha256=firmware.entry['source']['sha256'],
        settings=settings, size_texts=texts), indent=2)+'\n')
    return inputs


if __name__ == '__main__':
    run_generator(generate)
