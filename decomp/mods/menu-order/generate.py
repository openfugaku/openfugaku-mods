#!/usr/bin/env python3
"""Bind the AE/AF & SCENE page to the selected body's stock AE/AF-LOCK MODE,
AE/AF-LOCK BUTTON and SCENE POSITION settings, the SHOOTING MENU rows that
open them and their popup tables."""
from hashlib import sha256
import json
from pathlib import Path
import struct

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs, StockInputError, run_generator

SETTINGS = (('AE_AF_LOCK_MODE', 'UI_SETP_AELOCK_TYPE'), ('AE_AF_LOCK_BUTTON', 'UI_SETP_AEAF_LOCK'),
            ('SCENE_POSITION', 'UI_SETP_REC_MODE_SP1'))
# Settings a body may carry without a SHOOTING MENU row (the X100T has the
# setting but no row for it): their macros and row code are skipped, and a
# guard macro tells ae_af_lock.c to compile without the row.
OPTIONAL = ('SCENE_POSITION',)
# order.c's stock rows, by the setting their SHOOTING MENU row opens. Keys are
# per body (DYNAMIC RANGE: X70 0x18, X100T 0x17); a row the body does not
# list exactly once gets no macro and order.c skips it.
ORDER_ROWS = (
    ('IMAGE_SIZE', 'UI_SETP_PIXEL'), ('IMAGE_QUALITY', 'UI_SETP_QUALITY'),
    ('FILM_SIMULATION', 'UI_SETP_FILM_SIM'), ('SELECT_CUSTOM_SETTING', 'UI_SETP_CUSTOM_SET_CALL'),
    ('EDIT_CUSTOM_SETTING', 'UI_SETP_CUSTOM_SET_SAVE'), ('ISO', 'UI_SETP_ISO'),
    ('WHITE_BALANCE', 'UI_SETP_WB'), ('DYNAMIC_RANGE', 'UI_SETP_DRANGE'),
    ('HIGHLIGHT_TONE', 'UI_SETP_HIGHLIGHT'), ('SHADOW_TONE', 'UI_SETP_SHADOW'),
    ('COLOR', 'UI_SETP_STILLCOLOR'), ('SHARPNESS', 'UI_SETP_SHARPNESS'),
    ('NOISE_REDUCTION', 'UI_SETP_NR'), ('LONG_EXPOSURE_NR', 'UI_SETP_R_NOISE_DEC'),
    ('AUTOFOCUS_SETTING', 'UI_SETP_REC_AUTO_FOCUS'), ('MF_ASSIST', 'UI_SETP_MF_ASSIST'),
    ('INTERLOCK_SPOT_AE', 'UI_SETP_AF_AREA_LINK'), ('ADVANCED_FILTER', 'UI_SETP_REC_ADV_MODE_FILTER'),
    ('SCENE_POSITION', 'UI_SETP_REC_MODE_SP1'), ('SELF_TIMER', 'UI_SETP_SELFTIMER'),
    ('INTERVAL_TIMER', 'UI_SETP_INTERVAL'), ('PHOTOMETRY', 'UI_SETP_PHOTOMETRYMODE'),
    ('SHUTTER_TYPE', 'UI_SETP_SHUTTER_TYPE'), ('WIDE_CONVERSION_LENS', 'UI_SETP_LENS_CONV_SETTING'),
    ('DIGITAL_TELE_CONV', 'UI_SETP_SUPER_RESOLUTION_ZOOM_STEP'),
    ('FILM_SIMULATION_BKT', 'UI_SETP_FILM_SIM_SELECT'), ('AE_AF_LOCK_MODE', 'UI_SETP_AELOCK_TYPE'),
    ('AE_AF_LOCK_BUTTON', 'UI_SETP_AEAF_LOCK'), ('CONTROL_RING', 'UI_SETP_CTLRING_SET'),
    ('TOUCH_SCREEN_MODE', 'UI_SETP_REC_TOUCH_MODE'), ('FLASH_SET_UP', 'UI_SETP_FLASH_SET'),
    ('MOVIE_SET_UP', 'UI_SETP_MOVIE_SET'))
END_KEY = 0x7ffffffe
# Focalized UI's name for UI_SETP_AEAF_LOCK where the body has an AF-L button.
# Stock's AF-LOCK MODE reads like AE/AF-LOCK MODE, the hold or toggle setting
# in the row above it.
AF_L_BUTTON_LABEL = 'AF-L BUTTON FUNCTION'
AE_LOCK_ONLY = 0


def offsets(firmware):
    """(children, records, setting) node offsets from the located menu descriptor:
    X70-family nodes are 36 bytes (0x18, 0x1c, 0x8), X30/X100T nodes 44 (0x20, 0x24, 0x8)."""
    descriptor = firmware.fact('menu_tree')['descriptor']
    return (descriptor['children_offset'], descriptor['records_offset'],
            descriptor['fields']['setting_id'])
MAX_ROWS = 512
MAX_VALUES = 16   # ae_af_lock.c MAX_VALUES


def word(firmware, address):
    return struct.unpack('<I', firmware.read(address, 4))[0]


def setting_id(firmware, name):
    by_name = {value: code for code, value in firmware.setting_names.items()}
    value = by_name.get(name)
    if type(value) is not int or not 0 < value < 0x7000:
        raise StockInputError('AE/AF & SCENE setting name is not located: ' + name)
    return value


def shooting_rows(firmware):
    """Key/child pairs of the SHOOTING MENU children table, through END."""
    children = word(firmware, firmware.symbol('ui_shooting_menu_node') + offsets(firmware)[0])
    table = []
    for index in range(MAX_ROWS):
        key, child = struct.unpack('<2I', firmware.read(children + 8*index, 8))
        if key == END_KEY:
            return table
        table.append((key, child))
    raise StockInputError('Unterminated SHOOTING MENU children table')


def row(firmware, rows, setting):
    """Key, row index and popup node of the only SHOOTING MENU row whose node
    reports this setting."""
    found = [(key, index, child) for index, (key, child) in enumerate(rows)
             if child and word(firmware, child + offsets(firmware)[2]) == setting]
    if len(found) != 1:
        raise StockInputError(f'SHOOTING MENU does not list setting {setting:#x} exactly once')
    return found[0]


def caption(firmware, index):
    """The stock row's caption resource (its record's first word)."""
    records = word(firmware, firmware.symbol('ui_shooting_menu_node') + offsets(firmware)[1])
    # Records are per body: 32 bytes on X70 and X100T, 20 on X-T1 (menu_tree descriptor).
    value = word(firmware, records + firmware.fact('menu_tree')['descriptor']['record_bytes']*index)
    if not 0 < value < 0x10000:
        raise StockInputError('AE/AF & SCENE row caption is not a catalog resource')
    return value


def popup_values(firmware, popup):
    """The popup's option keys; the page reads them live, this checks they fit."""
    children = word(firmware, popup + offsets(firmware)[0])
    keys = []
    for index in range(MAX_VALUES + 1):
        key = word(firmware, children + 8*index)
        if key == END_KEY:
            return keys
        keys.append(key)
    raise StockInputError(f'Popup {popup:#x} has more than {MAX_VALUES} values')


def read_bindings(firmware):
    """{macro: setting, row key, caption, popup and option keys} for each page row."""
    rows = shooting_rows(firmware)
    values = {}
    for macro, name in SETTINGS:
        setting = setting_id(firmware, name)
        try:
            key, index, popup = row(firmware, rows, setting)
        except StockInputError:
            if macro in OPTIONAL:
                # A body without this SHOOTING MENU row (the X100T's SCENE
                # POSITION): skip the macro, its row stays off the page.
                continue
            raise
        values[macro] = dict(setting=setting, key=key, caption=caption(firmware, index), popup=popup,
                             values=popup_values(firmware, popup))
    return values


def order_rows(firmware):
    """{macro: key} of order.c's stock rows on this body. WIRELESS COMMUNICATION
    opens no node, so it is the one row without a child."""
    rows = shooting_rows(firmware)
    by_name = {value: code for code, value in firmware.setting_names.items()}
    keys = {}
    for macro, name in ORDER_ROWS:
        setting = by_name.get(name)
        if type(setting) is not int:
            continue
        found = [key for key, child in rows
                 if child and word(firmware, child + offsets(firmware)[2]) == setting]
        if len(found) == 1:
            keys[macro] = found[0]
    childless = [key for key, child in rows if not child]
    if len(childless) == 1:
        keys['WIRELESS'] = childless[0]
    return keys


def bindings(firmware_id):
    """The page rows' stock bindings for one firmware, as the build generates them."""
    return read_bindings(StockInputs(firmware_id))


def row_labels(firmware_id, values):
    """{macro: the stock row's English name}. Bodies name one setting differently:
    UI_SETP_AEAF_LOCK is AE/AF-LOCK BUTTON on the X70 and AF-LOCK MODE on the X-E2S."""
    from decomp.mods.lib.resources import stock_text
    from tools.bringup.locators.corpus import Corpus
    captions = stock_text.Captions(Corpus(firmware_id))
    names = {}
    for macro, value in values.items():
        units = stock_text._text(captions.raw, captions.base, captions.table, value['caption'])
        # A row caption starts with its pictogram, a private-use character.
        name = ''.join(chr(unit) for unit in units or () if not 0xe000 <= unit < 0xf900).strip()
        if not name or not name.isascii() or not name.isprintable() or '"' in name or '\\' in name:
            raise StockInputError(f'{firmware_id}: {macro} row caption is not a plain name: {name!r}')
        names[macro] = name
    return names


def labels(firmware_id):
    """The page rows' stock names for one firmware, as the build generates them."""
    return row_labels(firmware_id, bindings(firmware_id))


def focalized_button_label(values):
    """Focalized UI's own name for the lock button row, or '' to keep stock's.
    A body with an AF-L button does not offer AE LOCK ONLY for it."""
    return '' if AE_LOCK_ONLY in values['AE_AF_LOCK_BUTTON']['values'] else AF_L_BUTTON_LABEL


def focalized_labels(firmware_id):
    """The page rows' names in Focalized UI for one firmware."""
    names = labels(firmware_id)
    own = focalized_button_label(bindings(firmware_id))
    return dict(names, AE_AF_LOCK_BUTTON=own or names['AE_AF_LOCK_BUTTON'])


def generate(out, firmware_id):
    firmware = StockInputs(firmware_id)
    values = read_bindings(firmware)
    names = row_labels(firmware_id, values)
    inputs = dict(firmware.inputs)
    from decomp.mods.lib.resources import stock_text
    from tools.bringup.locators import corpus, firmware_image, menu_captions
    for path in (HERE/'assets.json', HERE/'generate.py',
                 *(Path(module.__file__).resolve()
                   for module in (stock_text, corpus, firmware_image, menu_captions)),
                 ROOT/'decomp/mods/lib/resources/stock_choice_inputs.py',
                 ROOT/'tools/firmware_registry.py'):
        inputs[str(path.relative_to(ROOT))] = sha256(path.read_bytes()).hexdigest()
    out.mkdir(parents=True, exist_ok=True)
    lines = ['/* Generated from the selected firmware setting names and SHOOTING MENU table. */',
             '#ifndef AE_AF_LOCK_SETTING_GENERATED_H', '#define AE_AF_LOCK_SETTING_GENERATED_H']
    lines.append(f'#define FM_MENU_ORDER_SCENE_POSITION_PRESENT {1 if "SCENE_POSITION" in values else 0}')
    for macro, value in values.items():
        lines += [f'#define {macro}_SETTING {value["setting"]:#x}u',
                  f'#define {macro}_KEY {value["key"]:#x}',
                  f'#define {macro}_CAPTION {value["caption"]:#x}u',
                  f'#define {macro}_LABEL "{names[macro]}"',
                  f'#define {macro}_POPUP {value["popup"]:#x}u',
                  f'#define {macro}_CHOICE_KEYS ' + ', '.join(f'{key}u' for key in value['values'])]
    lines.append(f'#define AE_AF_LOCK_BUTTON_FOCALIZED_LABEL "{focalized_button_label(values)}"')
    lines.append('#endif\n')
    (out/'ae_af_lock_setting.generated.h').write_text('\n'.join(lines))
    rows = order_rows(firmware)
    (out/'menu_order_rows.generated.h').write_text('\n'.join(
        ['/* Generated: order.c\'s stock SHOOTING MENU rows, keyed for the selected body. */',
         '#ifndef MENU_ORDER_ROWS_GENERATED_H', '#define MENU_ORDER_ROWS_GENERATED_H']
        + [f'#define FM_MENU_ORDER_ROW_{macro} {key:#x}' for macro, key in rows.items()]
        + ['#endif\n']))
    receipt_settings = {name: dict(values[macro], label=names[macro]) for macro, name in SETTINGS if macro in values}
    (out/'ae_af_lock_setting.generated.json').write_text(json.dumps(dict(
        firmware_id=firmware_id, firmware_sha256=firmware.entry['source']['sha256'],
        settings=receipt_settings, absent=[macro for macro in OPTIONAL if macro not in values]),
        indent=2)+'\n')
    return inputs


if __name__ == '__main__':
    run_generator(generate)
