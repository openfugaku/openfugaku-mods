#!/usr/bin/env python3
"""Bind ui_input_settings field offsets to the selected body's checked layout.

A field the body's layout locates (ui-input-settings-layout.generated.json or
the reviewed input-setting-fields.json, through tools.bringup.input_settings_layout)
is read at its offset. A field it does not locate, and every field on a body with
no layout, stays the X70 struct member, the read the C made before this library
existed; the generated header names each field's source. A provider of another
interface runs this generator from its own assets.json: the offsets are data, and
a provider links no other interface's provider.
"""
from hashlib import sha256
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[5]
from decomp.mods.lib.resources.stock_choice_inputs import StockInputError, run_generator
from tools import stock_facts

# The fields mods read through FM_UI_INPUT, with their X70 struct types (iso is in an
# anonymous union there, which the EXR II compiler's offsetof cannot name).
# record_mode is offset 0 on every body.
FIELDS = {'aspect': 'int', 'ea_pixel': 'int', 'iso': 'int', 'noise_reduction': 'int', 'fsim': 'int',
          'cont_mode': 'int', 'ccd_raw': 'int', 'super_resolution_zoom': 'int', 'super_resolution_zoom_step': 'int'}


def offsets(firmware_id):
    """Field -> located offset, or None where the X70 struct offset stays."""
    from tools.bringup.input_settings_layout import fields
    try:
        layout = fields(firmware_id)
    except ValueError:
        return dict.fromkeys(FIELDS)
    result = {}
    for name in FIELDS:
        offset = layout[name][0] if name in layout else None
        if offset is not None and (offset % 4 or not 0 <= offset < 0x1000):
            raise StockInputError(f'{firmware_id} {name}: offset is not an aligned ui_input_settings word')
        result[name] = offset
    return result


def header(firmware_id, located):
    lines = ['/* Generated from ' + firmware_id + "'s ui_input_settings layout. */",
             '#ifndef FM_UI_INPUT_H', '#define FM_UI_INPUT_H', '',
             "/* A stock ui_input_settings field at the selected body's offset. Assignable,",
             " * and & gives its address. The caller includes the stock struct's header. */",
             '#define FM_UI_INPUT(field) FM_UI_INPUT_##field', '']
    for name, kind in FIELDS.items():
        offset = located[name]
        if offset is None:
            lines.append(f'/* {name}: not located on this body; the X70 struct member. */')
            lines.append(f'#define FM_UI_INPUT_{name} (ui_input_settings.{name})')
        else:
            lines.append(f'#define FM_UI_INPUT_{name} '
                         f'(*({kind} *)((unsigned char *)&ui_input_settings + {offset:#x}u))')
    lines.append('#endif')
    return '\n'.join(lines) + '\n'


def generate(out, firmware_id):
    located = offsets(firmware_id)
    inputs = {}
    for path in (stock_facts.ledger_file(firmware_id, 'ui-input-settings-layout.generated.json'),
                 stock_facts.ledger_file(firmware_id, 'input-setting-fields.json'),
                 ROOT/'tools/bringup/input_settings_layout.py', HERE/'generate.py'):
        if path.is_file():
            inputs[str(path.relative_to(ROOT))] = sha256(path.read_bytes()).hexdigest()
    out.mkdir(parents=True, exist_ok=True)
    (out/'fm_ui_input.h').write_text(header(firmware_id, located))
    return inputs


if __name__ == '__main__':
    run_generator(generate)
