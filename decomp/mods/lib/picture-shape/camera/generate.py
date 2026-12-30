#!/usr/bin/env python3
"""Bind shape setting IDs to the selected body's located name table."""
from hashlib import sha256
import json
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[4]
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs, StockInputError, run_generator

NAMES = {'ASPECT': 'UI_SETP_ASPECT', 'GUIDELINE': 'UI_SETP_OSD_FRAME',
         'GUIDELINE_DISPLAY': 'UI_SETP_LCD_CUSTOM_GUIDE'}


def setting_ids(firmware):
    return named_setting_ids(firmware.fact('menu_setting_names'))


def named_setting_ids(names):
    result = {}
    for field, name in NAMES.items():
        value = names.get(name)
        if type(value) is not int or not 0 < value < 0x7000:
            raise StockInputError('Shape setting name is not located: ' + name)
        if sum(candidate == value for candidate in names.values()) != 1:
            raise StockInputError('Shape setting ID is ambiguous: ' + name)
        result[field] = value
    return result


def generate(out, firmware_id, *, target=None):
    selector = target.get('device_selector') if target else None
    if selector is None:
        firmware = StockInputs(firmware_id)
        ids = setting_ids(firmware)
        firmware.json(firmware.entry['_dir']/'firmware.json')
        entry = firmware.entry
        inputs = dict(firmware.inputs)
    else:
        from tools import firmware_registry

        entry = firmware_registry.load(firmware_id)
        if type(selector) is not int or selector <= 0:
            raise StockInputError('Shape setting IDs require a registered device selector')
        path = ROOT / 'decomp/mods/targets' / firmware_id / f'device-{selector}' / f'{firmware_id}.json'
        try:
            data = path.read_bytes()
        except OSError as error:
            raise StockInputError(f'{firmware_id}: selected shape setting input is unavailable') from error
        selected = json.loads(data)
        if any(target.get(field) != selected.get(field) for field in
               ('firmware', 'firmware_sha256', 'device_selector', 'unit', 'shape_stock_ids')):
            raise StockInputError(f'{firmware_id}: shape setting input differs from the selected target')
        ids = named_setting_ids(selected.get('shape_stock_ids', {}))
        inputs = {
            str(item.relative_to(ROOT)): sha256(raw).hexdigest()
            for item, raw in ((path, data), (entry['_dir']/'firmware.json', (entry['_dir']/'firmware.json').read_bytes()))
        }
    for path in (HERE/'assets.json', HERE/'generate.py',
                 HERE.parents[1]/'resources/stock_choice_inputs.py',
                 ROOT/'tools/firmware_registry.py'):
        inputs[str(path.relative_to(ROOT))] = sha256(path.read_bytes()).hexdigest()
    out.mkdir(parents=True, exist_ok=True)
    (out/'shape_stock_ids.generated.h').write_text(
        '/* Generated from the selected firmware setting-name facts. */\n'
        '#ifndef SHAPE_STOCK_IDS_GENERATED_H\n#define SHAPE_STOCK_IDS_GENERATED_H\n' +
        ''.join(f'#define SHAPE_NATIVE_{field}_SETTING {value:#x}u\n' for field,value in ids.items()) +
        '#endif\n')
    (out/'shape_stock_ids.generated.json').write_text(json.dumps(dict(
        firmware_id=firmware_id, firmware_sha256=entry['source']['sha256'],
        settings={NAMES[field]: value for field,value in ids.items()}),indent=2)+'\n')
    return inputs


if __name__ == '__main__':
    run_generator(lambda out, target: generate(out, target['firmware'], target=target), target_context=True)
