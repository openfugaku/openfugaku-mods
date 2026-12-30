#!/usr/bin/env python3
"""Bind ULTRAFINE to the selected body's located IMAGE QUALITY setting ID."""
from hashlib import sha256
import json
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[5]
from tools import stock_facts
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs, StockInputError, run_generator

SETTING_NAME = 'UI_SETP_QUALITY'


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


def quality_fields(firmware_id):
    """IMAGE QUALITY's JPEG quality and RAW mode ui_input_settings offsets."""
    from tools.bringup.input_settings_layout import fields
    try:
        layout = fields(firmware_id)
    except ValueError as error:
        raise StockInputError(str(error)) from error
    offsets = []
    for name in ('quality', 'ccd_raw'):
        offset, settings = layout.get(name, (None, frozenset()))
        if offset is None or SETTING_NAME not in settings:
            raise StockInputError(name + ' is not an IMAGE QUALITY field in this body\'s layout')
        if offset % 4 or not 0 <= offset < 0x1000:
            raise StockInputError(name + ' offset is not an aligned ui_input_settings word')
        offsets.append(offset)
    return offsets


def generate(out, firmware_id):
    firmware = StockInputs(firmware_id)
    value = setting_id(firmware)
    firmware.json(firmware.entry['_dir']/'firmware.json')
    inputs = dict(firmware.inputs)
    jpeg_field, raw_field = quality_fields(firmware_id)
    for name in ('ui-input-settings-layout.generated.json', 'input-setting-fields.json'):
        layout = stock_facts.ledger_file(firmware_id, name)
        if layout.is_file():
            inputs[str(layout.relative_to(ROOT))] = sha256(layout.read_bytes()).hexdigest()
    layout_tool = ROOT/'tools/bringup/input_settings_layout.py'
    inputs[str(layout_tool.relative_to(ROOT))] = sha256(layout_tool.read_bytes()).hexdigest()
    for path in (HERE/'assets.json', HERE/'generate.py',
                 ROOT/'decomp/mods/lib/resources/stock_choice_inputs.py',
                 ROOT/'tools/firmware_registry.py'):
        inputs[str(path.relative_to(ROOT))] = sha256(path.read_bytes()).hexdigest()
    out.mkdir(parents=True, exist_ok=True)
    (out/'jpeg_max_setting.generated.h').write_text(
        '/* Generated from the selected firmware setting-name facts. */\n'
        '#ifndef JPEG_MAX_SETTING_GENERATED_H\n#define JPEG_MAX_SETTING_GENERATED_H\n'
        f'#define JPEG_MAX_QUALITY_SETTING {value:#x}u\n'
        f'#define JPEG_MAX_QUALITY_JPEG_FIELD {jpeg_field:#x}u\n'
        f'#define JPEG_MAX_QUALITY_RAW_FIELD {raw_field:#x}u\n'
        '#endif\n')
    (out/'jpeg_max_setting.generated.json').write_text(json.dumps(dict(
        firmware_id=firmware_id, firmware_sha256=firmware.entry['source']['sha256'],
        settings={SETTING_NAME: value}), indent=2)+'\n')
    return inputs


if __name__ == '__main__':
    run_generator(generate)
