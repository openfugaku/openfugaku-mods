"""Per-body stock setting fields and the SHOOTING MENU rows that open them.

Setting IDs, `ui_input_settings` offsets and row keys differ between bodies
(DYNAMIC RANGE: X70 0x1a4 at +0x90 on row 0x18, X100T 0x199 at +0x8c on row
0x17). Guides name a menu row by its stock `UI_SETP_*` setting and a field by
its X70 struct name (`drange`). Offsets come from the body's generated
`ui-input-settings-layout.generated.json` plus reviewed
`input-setting-fields.json`; row keys from the body's own stock menu tables.
A body with an `input-block.generated.json` has no `ui_input_settings`: its fields are bytes at the
addresses in that document (tools.bringup.input_block).
"""
from tools.walkthroughs.card_json import card_json
from functools import cache
from pathlib import Path

from tools import stock_facts
from tools.walkthroughs.target import stock_setting_row

ROOT = Path(__file__).resolve().parents[2]



def _table(firmware, name, base_symbol):
    path = stock_facts.ledger_file(firmware, name)
    try:
        document = card_json(path.read_text())
    except FileNotFoundError:
        raise ValueError(f'{firmware} has no reviewed {base_symbol} fields') from None
    if (document.get('schema') != 1 or document.get('firmware') != firmware
            or document.get('base_symbol') != base_symbol):
        raise ValueError(f'{path} does not describe {firmware} {base_symbol}')
    return document['fields']


@cache
def fields(firmware):
    """ui_input_settings fields by X70 struct name: name -> (offset, UI_SETP names).

    Generated from stock ui_apply_setting, plus reviewed fields it does not
    write (tools.bringup.input_settings_layout.fields)."""
    from tools.bringup.input_settings_layout import fields as layout
    return layout(firmware)


@cache
def controller_fields(firmware):
    """Reviewed record_controller_state pointer offsets (settings, work)."""
    return {name: int(row['offset'], 16)
            for name, row in _table(firmware, 'record-controller-fields.json', 'record_controller_state').items()}


@cache
def policy_fields(firmware):
    """Reviewed frame_policy field offsets (eddc_override). The layout differs
    between bodies whose code the corpus pairs as identical: it masks the movw
    immediate that holds the offset (X70 0xeddc, X-E2S and X-E2 0xdc70)."""
    return {name: int(row['offset'], 16)
            for name, row in _table(firmware, 'frame-policy-fields.json', 'frame_policy').items()}


def _field(camera, name):
    try:
        return fields(camera.catalog.entry['id'])[name]
    except KeyError:
        raise ValueError(f'{name} has no known ui_input_settings field') from None


def offset(camera, name):
    """The body's `ui_input_settings` offset of X70 struct field `name`."""
    return _field(camera, name)[0]


def firmware_id(camera):
    catalog = getattr(camera, 'catalog', None)
    entry = getattr(catalog, 'entry', None)
    return entry['id'] if entry else getattr(catalog, 'firmware_id', None)


def block_fields(camera):
    """The body's located `$INPUT` fields by X70 struct name: (address, width), or None for a
    body whose settings are the X70's `ui_input_settings` words."""
    from tools.bringup.input_block import fields as block
    firmware = firmware_id(camera)
    return None if firmware is None else block(firmware)


def record_mode(camera):
    """The exposure mode stock shoots in: 0x21 P, 0x22 S, 0x23 A, 0x24 M. The first
    field of `ui_input_settings` on every body that has that struct."""
    if block_fields(camera) is not None:
        return value(camera, 'record_mode')
    return camera.word(camera.symbols['ui_input_settings'])


def value(camera, name):
    """The stock value of `ui_input_settings` field `name` (X70 struct name)."""
    if (block := block_fields(camera)) is not None:
        if name not in block:
            raise ValueError(f'{firmware_id(camera)} has no located input field {name}')
        return int.from_bytes(bytes(camera.board.read_memory(*block[name], 0)), 'little')
    if name == 'focus_mode' and (address := camera.symbols.get('input_focus_mode')) is not None:
        # XPP targets without an input block locate this byte from the INPUT/INFO_REC
        # setter and the native manual-focus ring readers rather than the X70 struct.
        return camera.board.read_memory(address, 1, 0)[0]
    symbol, widths = storage(camera.catalog.entry['id'])
    address = camera.symbols[symbol] + offset(camera, name)
    size, signed = widths.get(name, (4, False))
    if size == 4 and not signed:
        return camera.word(address)
    return int.from_bytes(bytes(camera.board.read_memory(address, size, 0)), 'little', signed=signed)


@cache
def storage(firmware):
    """The block's target symbol and its reviewed fields' (bytes, signed) (tools.bringup.input_settings_layout)."""
    from tools.bringup.input_settings_layout import storage as layout
    return layout(firmware)


def controller_pointer(camera, controller, name):
    """The record controller's `settings` or `work` pointer."""
    return camera.word(controller + controller_fields(camera.catalog.entry['id'])[name])


def shooting_row(camera, name):
    """The SHOOTING MENU row that opens setting `name`."""
    return stock_setting_row('ui_shooting_menu_node', name, firmware=camera.catalog.entry['id'])
