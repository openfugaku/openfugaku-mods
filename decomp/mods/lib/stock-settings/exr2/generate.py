#!/usr/bin/env python3
"""Write fm_stock_action_facts.h: the stock setting ids and modes the stock
action provider's effects name, and the DRIVE choices, for one target.

Settings come from the target's `ui_setting_names` catalog, and stock's menu
context word and its modes from the `ui_mode` and `ui_modes` facts. A missing
fact is a target-input refusal that names it.

Run by the build as `generate.py --out OUT --target TARGET --inputs RECEIPT`
(decomp/tools/modassets.py, "generate").
"""
from hashlib import sha256
import json
from pathlib import Path
import struct

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[4]

from tools import firmware_registry as registry  # noqa: E402
from decomp.mods.lib.resources.native_state_inputs import fn_contract as native_fn_contract  # noqa: E402
from decomp.mods.lib.resources.stock_choice_inputs import StockInputError, StockInputs, display_levels, run_generator  # noqa: E402
from decomp.mods.lib.resources import stock_choices  # noqa: E402
from tools import stock_facts

# Stock setting names, without their UI_SETP_ prefix.
SETTINGS = ('QUALITY', 'REC_VIEW', 'MF_ASSIST', 'MF_ASSIST_AND_PEAKING', 'WORLDSELECT', 'LCD_BRIGHTNESS', 'LCD_CHROMA',
            'FILM_SIM', 'WB', 'WB_KELVIN', 'WB_TUNING_R', 'WB_TUNING_B', 'SHARPNESS', 'NR',
            'HIGHLIGHT', 'SHADOW', 'STILLCOLOR', 'DRANGE', 'DRANGE_MULTI_EXPO',
            'INTERVAL_TIMES',
            'ISO', 'ISO_PSAM', 'ISO_MULTI_EXPO', 'ISO_PANORAMA',
            'DATETIME_SET', 'DATE_FORMAT', 'WORLDSIGN', 'WORLDHOUR', 'WORLDMINUTES',
            'INTERVAL_HOUR', 'INTERVAL_MINUTE', 'INTERVAL_SECOND', 'INTERVAL_STATUS',
            'INTERVAL_START_HOUR', 'INTERVAL_START_MINUTE', 'INTERVAL_COUNT', 'CROSSKEY_SET')


def catalog_directory(firmware_id):
    for record in (ROOT / 'fujimod/catalog/firmware').glob('*/*/firmware.json'):
        if json.loads(record.read_text()).get('id') == firmware_id:
            return record.parent
    return None


def setting_lines(settings, firmware_id):
    lines = []
    for name in SETTINGS:
        stock = 'UI_SETP_' + name
        if stock not in settings:
            raise StockInputError(f'{firmware_id}: no setting {stock}')
        lines.append(f'#define FM_STOCK_SETTING_{name} {settings[stock]:#x}u')
    return lines


def check_mf_setting(settings, native_names, firmware_id):
    mf_id = settings['UI_SETP_MF_ASSIST_AND_PEAKING']
    if native_names.get(mf_id) != 'UI_SETP_MF_ASSIST_AND_PEAKING':
        raise StockInputError(f'{firmware_id}: MF ASSIST AND PEAKING catalog differs from located facts')


def quality_lines(native, settings, firmware_id):
    if firmware_id != 'x70-110':
        return ['#define FM_STOCK_QUALITY_NAME_COUNT 0u',
                '#define FM_STOCK_QUALITY_CAPTION_FIRST 0u',
                '#define FM_STOCK_QUALITY_NAMES {{0u, 0}}']
    # X70 current-value and apply cases map these combined JPEG/RAW modes;
    # the stock popup independently fixes each key and its caption resource.
    expected = [(0, 821), (1, 822), (2, 823), (3, 824), (4, 825)]
    signatures = [[(row['key'], row['record'][1]) for row in node['rows']]
                  for node in native.graph.nodes.values()
                  if node['setting'] == settings['UI_SETP_QUALITY'] and node['kind'] == 4]
    if expected not in signatures:
        raise StockInputError(f'{firmware_id}: IMAGE QUALITY popup differs from checked value mappings')
    return ['#define FM_STOCK_QUALITY_NAME_COUNT 5u',
            '#define FM_STOCK_QUALITY_CAPTION_FIRST 821u',
            '#define FM_STOCK_QUALITY_NAMES {{0u, "fine"}, {1u, "normal"}, {2u, "fine_raw"}, '
            '{3u, "normal_raw"}, {4u, "raw"}}']


def popup_lines(native, firmware_id):
    tree = native.optional_fact('menu_tree')
    if tree is None:
        return ['#define FM_STOCK_POPUP_RECORD_BYTES 0u']
    descriptor = tree['descriptor']
    size = descriptor['record_bytes']
    if (descriptor.get('pointer_bytes', 4) != 4 or descriptor['child_bytes'] != 8 or
            descriptor['end_key'] != 0x7ffffffe or size < 8 or size % 4):
        raise StockInputError(f'{firmware_id}: unsupported stock popup layout')
    return [f'#define FM_STOCK_POPUP_RECORD_BYTES {size}u']


def lcd_lines(settings, firmware_id, read=None):
    levels = display_levels(firmware_id, read)
    # The EVF row names EVF_CONTROL, but the display adjustment takes
    # EVF_BRIGHTNESS (X-E2 4.11 at 0x0108dff4). Neutral is level 5.
    if any(settings.get('UI_SETP_' + name) != value for name, value in levels.items()):
        raise StockInputError(f'{firmware_id}: brightness settings differ from checked binding')
    lines = [f'#define FM_STOCK_LEVEL_BRIGHTNESS_SETTING {levels.get("LCD_BRIGHTNESS", 0)}u',
             f'#define FM_STOCK_LEVEL_COLOR_SETTING {levels.get("LCD_CHROMA", 0)}u']
    if 'EVF_CONTROL' in levels:
        lines += [f'#define FM_STOCK_LEVEL_EVF_SETTING {levels["EVF_BRIGHTNESS"]}u',
                  f'#define FM_STOCK_LEVEL_EVF_ROW {levels["EVF_CONTROL"]}u']
    return lines


def tele_lines(settings, native_names, firmware_id):
    if firmware_id != 'x70-110':
        return ['#define FM_STOCK_TELE_SETTING 0u']
    name = 'UI_SETP_SUPER_RESOLUTION_ZOOM_STEP'
    setting = settings.get(name)
    if setting != 0x14 or native_names.get(setting) != name:
        raise StockInputError(f'{firmware_id}: DIGITAL TELE-CONV. catalog differs from checked binding')
    return [f'#define FM_STOCK_TELE_SETTING {setting}u']


PIXEL_SETTINGS = {'x70-110': 395, 'xe2s-111': 393, 'xe2-411': 393}
ASPECT_SETTINGS = {'x70-110': 399, 'xe2s-111': 397, 'xe2-411': 397}


def size_aspect_lines(native, settings, firmware_id):
    """Bind IMAGE SIZE and ASPECT RATIO as separate axes of stock PIXEL."""
    pixel = PIXEL_SETTINGS.get(firmware_id)
    aspect = ASPECT_SETTINGS.get(firmware_id)
    if pixel is None or aspect is None:
        return ['#define FM_STOCK_PIXEL_SETTING 0u', '#define FM_STOCK_ASPECT_SETTING 0u',
                '#define FM_STOCK_SIZE_KEYS {0u}', '#define FM_STOCK_ASPECT_KEYS {0u}']
    import struct
    import_table = native.fact('menu_symbol_tables')['code']
    pixel_table = import_table.get(str(pixel))
    aspect_table = import_table.get(str(aspect))
    expected_pixel = [(size, 0x7ffffffe, size, 0) for size in range(3) for _ in range(4)]
    expected_aspect = [(key, 0x7ffffffe, key, 0x7ffffffe) for _ in range(3) for key in range(4)]
    if (settings.get('UI_SETP_PIXEL') != pixel or native.setting_names.get(pixel) != 'UI_SETP_PIXEL' or
            not pixel_table or pixel_table['count'] != len(expected_pixel) or
            [struct.unpack('<4i', native.read(pixel_table['address'] + i * 16, 16)) for i in range(len(expected_pixel))]
            != expected_pixel):
        raise StockInputError(f'{firmware_id}: IMAGE SIZE codes differ from checked binding')
    if (settings.get('UI_SETP_ASPECT') != aspect or native.setting_names.get(aspect) != 'UI_SETP_ASPECT' or
            not aspect_table or aspect_table['count'] != len(expected_aspect) or
            [struct.unpack('<4i', native.read(aspect_table['address'] + i * 16, 16)) for i in range(len(expected_aspect))]
            != expected_aspect):
        raise StockInputError(f'{firmware_id}: ASPECT RATIO codes differ from checked binding')
    return [f'#define FM_STOCK_PIXEL_SETTING {pixel}u', f'#define FM_STOCK_ASPECT_SETTING {aspect}u',
            '#define FM_STOCK_SIZE_KEYS {1u, 5u, 9u}', '#define FM_STOCK_ASPECT_KEYS {1u, 2u, 3u}']


CHOICE_TABLE_SETTINGS = (
    ('AELOCK_MODE', 'UI_SETP_AELOCK_TYPE'),
    ('AEAF_LOCK_BUTTON', 'UI_SETP_AEAF_LOCK'),
    ('SCENE_POSITION', 'UI_SETP_REC_MODE_SP1'),
    ('LONG_NR', 'UI_SETP_R_NOISE_DEC'),
    ('LMO', 'UI_SETP_LEQ'),
    ('WITHOUT_LENS', 'UI_SETP_UNMOUNT_SHUTTER'),
    ('APERTURE', 'UI_SETP_FNUM'),
    ('AE_BKT_STEP', None),
)


def graph_choice(stock, name):
    """The setting and its popup keys from the checked menu graph, or None
    when the body has no such choice node."""
    by_name = {value: code for code, value in stock.setting_names.items()}
    setting = by_name.get(name)
    if type(setting) is not int or not 0 < setting < 0x7000:
        return None
    candidates = [node for node in stock.graph.nodes.values()
                  if node.get('setting') == setting and node.get('rows')]
    if not candidates:
        return None
    node = min(candidates, key=lambda item: item.get('address', 0))
    return setting, [row['key'] for row in node['rows']], [row['record'][1] for row in node['rows']]


def drive_ae_bkt_choice(stock):
    """The AE bracket step under the checked DRIVE row (root 0x80, key 7)."""
    roots = stock.graph.roots
    if len(roots) <= 0x80:
        return None
    drive = stock.graph.nodes.get(roots[0x80])
    if not drive:
        return None
    rows = [row for row in drive.get('rows') or [] if row['key'] == 7]
    if len(rows) != 1 or not rows[0].get('child'):
        return None
    node = stock.graph.nodes.get(rows[0]['child'])
    if not node or not node.get('setting') or not node.get('rows'):
        return None
    return (node['setting'], [row['key'] for row in node['rows']],
            [row['record'][1] for row in node['rows']])


def choice_table_lines(stock, firmware_id):
    """Stock popup settings the neutral service reads and applies by key.
    The stock records keep their captions; these keys only name the choices."""
    lines = []
    count = 0
    for macro, name in CHOICE_TABLE_SETTINGS:
        choice = (drive_ae_bkt_choice(stock) if firmware_id == 'x70-110' else None) \
            if name is None else graph_choice(stock, name)
        if choice is None:
            lines += [f'#define FM_STOCK_{macro}_SETTING 0u',
                      f'#define FM_STOCK_{macro}_KEYS {{0u}}',
                      f'#define FM_STOCK_{macro}_NAMES {{"unknown"}}',
                      f'#define FM_STOCK_{macro}_CAPTIONS {{0u}}']
            continue
        setting, keys, captions = choice
        count += 1
        lines += [f'#define FM_STOCK_{macro}_SETTING {setting:#x}u',
                  f'#define FM_STOCK_{macro}_KEYS ' + '{' + ', '.join(f'{key}u' for key in keys) + '}',
                  f'#define FM_STOCK_{macro}_NAMES ' + '{' +
                  ', '.join(f'"key_{key}"' for key in keys) + '}',
                  f'#define FM_STOCK_{macro}_CAPTIONS ' + '{' +
                  ', '.join(f'{caption}u' for caption in captions) + '}']
    lines.append(f'#define FM_STOCK_CHOICE_TABLE_COUNT {count}u')
    return lines


def photometry_lines(native, settings, firmware_id):
    if firmware_id != 'x70-110':
        return ['#define FM_STOCK_PHOTOMETRY_SETTING 0u']
    import struct
    name = 'UI_SETP_PHOTOMETRYMODE'
    setting = settings.get(name)
    table = native.fact('menu_symbol_tables')['code'].get(str(setting))
    if (native.setting_names.get(setting) != name or not table or table['count'] != 3 or
            [struct.unpack('<4I', native.read(table['address'] + i * 16, 16)) for i in range(3)] !=
            [(0, 0x7ffffffe, 0, 3), (1, 0x7ffffffe, 1, 4), (2, 0x7ffffffe, 2, 1)]):
        raise StockInputError(f'{firmware_id}: PHOTOMETRY codes differ from checked binding')
    return [f'#define FM_STOCK_PHOTOMETRY_SETTING {setting}u']


GUIDE_SETTINGS = {
    'x70-110': 230, 'xe2s-111': 229, 'xe2-411': 229,
    'x100t-111': 226, 'x30-103': 226, 'xt10-131': 229,
}
DRIVE_SETTINGS = {'x70-110': 616, 'xe2s-111': 613, 'xe2-411': 613, 'x100t-111': 584}
ADVANCED_SETTINGS = {'x70-110': 629, 'xe2s-111': 626}
BRACKET_SETTINGS = {'x70-110': 624, 'xe2s-111': 621, 'xe2-411': 621, 'x100t-111': 591}
# DRIVE's checked root child keys in row order. The X100T has no ADV. row; its
# last two are PANORAMA (11) and MOVIE (12).
DRIVE_CATEGORIES_X70 = [0, 1, 7, 8, 6, 9, 5, 15, 13]
DRIVE_CATEGORIES = {'x100t-111': [0, 1, 7, 8, 6, 9, 5, 11, 12]}


def guide_lines(native, settings, firmware_id):
    # The three stock guides store profile keys 0 (GRID 9), 1 (HD) and 3
    # (GRID 24); key 2 is absent. A catalog name alone does not establish
    # another body's key domain.
    checked = GUIDE_SETTINGS.get(firmware_id)
    if checked is None:
        return ['#define FM_STOCK_GUIDE_SETTING 0u']
    import struct
    name = 'UI_SETP_OSD_FRAME'
    setting = settings.get(name)
    table = native.fact('menu_symbol_tables')['code'].get(str(setting))
    expected = [(0, 0x7ffffffe, 0x7ffffffe, 1), (1, 0x7ffffffe, 0x7ffffffe, 3),
                (2, 0x7ffffffe, 0x7ffffffe, 0x7ffffffe), (3, 0x7ffffffe, 0x7ffffffe, 2)]
    if (setting != checked or native.setting_names.get(setting) != name or not table or table['count'] != 4 or
            [struct.unpack('<4I', native.read(table['address'] + i * 16, 16)) for i in range(4)] != expected):
        raise StockInputError(f'{firmware_id}: FRAMING GUIDELINE codes differ from checked binding')
    return [f'#define FM_STOCK_GUIDE_SETTING {setting}u']


def check_drive(native, settings, firmware_id, setting):
    """Refuse a DRIVE setting that differs from the checked binding; the
    curated DRIVE action writes FM_STOCK_DRIVE_SETTING."""
    # DRIVE's root child keys are the category domain callers read and test.
    checked = DRIVE_SETTINGS.get(firmware_id)
    if checked is None:
        return
    if setting != checked:
        raise StockInputError(f'{firmware_id}: curated DRIVE setting {setting:#x} differs from checked binding')
    name = 'UI_SETP_CONTINUOUS'
    setting = settings.get(name)
    expected = DRIVE_CATEGORIES.get(firmware_id, DRIVE_CATEGORIES_X70)
    rows = [[row['key'] for row in node.get('rows', [])] for node in native.graph.nodes.values()
            if node.get('setting') == setting and node.get('kind') == 7]
    if setting != checked or native.setting_names.get(setting) != name or expected not in rows:
        raise StockInputError(f'{firmware_id}: DRIVE categories differ from checked binding')


def advanced_lines(native, settings, firmware_id):
    # ADV. MODE stores profile keys 0 (panorama) and 1 (multiple exposure);
    # the code table carries their record-mode inputs.
    checked = ADVANCED_SETTINGS.get(firmware_id)
    if checked is None:
        return ['#define FM_STOCK_ADVANCED_SETTING 0u']
    import struct
    name = 'UI_SETP_ADV_MODE'
    setting = settings.get(name)
    table = native.fact('menu_symbol_tables')['code'].get(str(setting))
    expected = [(0, 0x7ffffffe, 29, 0x7ffffffe), (1, 0x7ffffffe, 31, 0x7ffffffe)]
    if (setting != checked or native.setting_names.get(setting) != name or not table or table['count'] != 2 or
            [struct.unpack('<4I', native.read(table['address'] + i * 16, 16)) for i in range(2)] != expected):
        raise StockInputError(f'{firmware_id}: ADV. MODE codes differ from checked binding')
    return [f'#define FM_STOCK_ADVANCED_SETTING {setting}u']


def bracket_lines(native, settings, firmware_id):
    # FILM SIMULATION BKT is a command row: its apply enters the capture plan
    # and its read reports the drive category that plan owns.
    checked = BRACKET_SETTINGS.get(firmware_id)
    if checked is None:
        return ['#define FM_STOCK_BRACKET_SETTING 0u']
    name = 'UI_SETP_FSIM_BKT'
    setting = settings.get(name)
    table = native.fact('menu_symbol_tables')['code'].get(str(setting))
    if setting != checked or native.setting_names.get(setting) != name or not table or table['count'] != 1:
        raise StockInputError(f'{firmware_id}: FILM SIMULATION BKT differs from checked binding')
    return [f'#define FM_STOCK_BRACKET_SETTING {setting}u']


def ui_task_lines(native, firmware_id):
    checked = {
        'x70-110': ('9c3a07e3f83040e318300be5', 0x00f87a9c),
        'xe2s-111': ('c4350de3fa3040e318300be5', 0x00fad5c4),
        'xe2-411': ('64390ee3f93040e318300be5', 0x00f9e964),
        'x100t-111': ('fc3108e3f83040e318300be5', 0x00f881fc),
        'x30-103': ('243a04e3fc3040e318300be5', 0x00fc4a24),
        'xt10-131': ('b0330de3fa3040e318300be5', 0x00fad3b0),
    }
    if firmware_id not in checked:
        return ['#define FM_STOCK_UI_TASK_NUMBER 0u', '#define FM_STOCK_UI_CURRENT_TASK_ADDRESS 0u',
                '#define FM_STOCK_UI_CORE_INDEX_ADDRESS 0u']
    entry_bytes, entry = checked[firmware_id]
    create = native.symbol('ui_create_task_for_range30_5c')
    if (native.read(create + 0x30, 8) != bytes.fromhex('0130a0e328300be5') or
            native.read(create + 0x54, 12) != bytes.fromhex(entry_bytes) or
            native.symbol('ui_record_dispatch_loop_candidate') != entry):
        raise StockInputError(f'{firmware_id}: UI task creation differs from the checked task binding')
    current = native.symbol('dispatch_current_task')
    core = native.symbol('interface_core_index')
    return ['#define FM_STOCK_UI_TASK_NUMBER 1u', f'#define FM_STOCK_UI_CURRENT_TASK_ADDRESS {current:#x}u',
            f'#define FM_STOCK_UI_CORE_INDEX_ADDRESS {core:#x}u']


def fn_lines(native, firmware_id):
    if firmware_id != 'x70-110':
        return ['#define FM_STOCK_FN_BUTTON_COUNT 0u', '#define FM_STOCK_FN_SETTING 0u',
                '#define FM_STOCK_FN_BUTTONS_ADDRESS 0u']
    buttons = native.symbol('ui_qfn_fn_buttons_node')
    assignment = native.symbol('ui_qfn_fn_assignment_node')
    rows = native.graph.nodes[buttons]['rows']
    if (not 1 <= len(rows) <= 32 or [row['key'] for row in rows] != list(range(len(rows))) or
            any(row['child'] != assignment for row in rows)):
        raise StockInputError(f'{firmware_id}: Fn buttons differ from the checked selector binding')
    setting = native.native_node(assignment)[2]
    if not setting:
        raise StockInputError(f'{firmware_id}: Fn assignment has no setting')
    return [f'#define FM_STOCK_FN_BUTTON_COUNT {len(rows)}u', f'#define FM_STOCK_FN_SETTING {setting}u',
            f'#define FM_STOCK_FN_BUTTONS_ADDRESS {buttons:#x}u']


def wb_lines(native, settings, firmware_id):
    if firmware_id != 'x70-110':
        return ['#define FM_STOCK_WB_COUNT 0u']
    import struct
    setting = settings['UI_SETP_WB']
    table = native.fact('menu_symbol_tables')['code'].get(str(setting))
    if not table or table['count'] != 11:
        raise StockInputError(f'{firmware_id}: WHITE BALANCE code table differs')
    inputs = [struct.unpack('<4I', native.read(table['address'] + i * 16, 16))[2] for i in range(11)]
    if inputs != [0, 8, 9, 10, 1, 2, 3, 4, 5, 6, 7]:
        raise StockInputError(f'{firmware_id}: WHITE BALANCE input codes differ')
    table = native.fact('menu_symbol_tables')['code'].get(str(settings['UI_SETP_WB_KELVIN']))
    kelvins = [10000, 9100, 8300, 7700, 7100, 6700, 6300, 5900, 5600, 5300, 5000, 4800,
               4500, 4300, 4200, 4000, 3800, 3700, 3600, 3400, 3300, 3200, 3100, 3000,
               2950, 2850, 2800, 2700, 2650, 2550, 2500]
    if not table or table['count'] != len(kelvins):
        raise StockInputError(f'{firmware_id}: WHITE BALANCE temperature table differs')
    rows = [struct.unpack('<4I', native.read(table['address'] + i * 16, 16)) for i in range(len(kelvins))]
    if any(row[0] != i or row[2] != 30 - i or row[3] != kelvins[i] for i, row in enumerate(rows)):
        raise StockInputError(f'{firmware_id}: WHITE BALANCE temperature codes differ')
    modes = ('AUTO', 'CLEAR', 'CLOUDY', 'F_LAMP1', 'F_LAMP2', 'F_LAMP3', 'BULB', 'UNDERWATER',
             'CUSTOM', None, 'KELVIN')
    lines = ['#define FM_STOCK_WB_COUNT 11u', '#define FM_STOCK_DR_MULTIPLE_RECORD_MODE 31u',
             '#define FM_STOCK_PANORAMA_RECORD_MODE 29u']
    for axis in ('R', 'B'):
        name = 'UI_SETP_WB_TUNING_' + axis
        table = native.fact('menu_symbol_tables')['code'].get(str(settings[name]))
        if not table or table['count'] != 19:
            raise StockInputError(f'{firmware_id}: {name} code table differs')
        rows = [struct.unpack('<4i', native.read(table['address'] + i * 16, 16)) for i in range(19)]
        if any(row[0] != i or row[2] != 9 - i for i, row in enumerate(rows)):
            raise StockInputError(f'{firmware_id}: {name} shift codes differ')
        ids = [settings[name + '_' + mode] if mode else 0 for mode in modes]
        if any(mode and native.setting_names.get(value) != name + '_' + mode
               for mode, value in zip(modes, ids)):
            raise StockInputError(f'{firmware_id}: {name} mode fields differ')
        lines.append(f'#define FM_STOCK_WB_SHIFT_{axis}_FIELDS {{{", ".join(str(i) + "u" for i in ids)}}}')
    table = native.fact('menu_symbol_tables')['code'].get(str(settings['UI_SETP_SHARPNESS']))
    if not table or table['count'] != 5:
        raise StockInputError(f'{firmware_id}: SHARPNESS code table differs')
    rows = [struct.unpack('<4i', native.read(table['address'] + i * 16, 16)) for i in range(5)]
    if any(row[0] != i or row[2] != 4 - i or row[3] != 20 - 10 * i for i, row in enumerate(rows)):
        raise StockInputError(f'{firmware_id}: SHARPNESS codes differ')
    table = native.fact('menu_symbol_tables')['code'].get(str(settings['UI_SETP_NR']))
    if not table or table['count'] != 5:
        raise StockInputError(f'{firmware_id}: NOISE REDUCTION code table differs')
    rows = [struct.unpack('<4i', native.read(table['address'] + i * 16, 16)) for i in range(5)]
    if any(row[0] != i or row[2] != i or row[3] != 4096 * (4 - i) for i, row in enumerate(rows)):
        raise StockInputError(f'{firmware_id}: NOISE REDUCTION codes differ')
    for name in ('DRANGE', 'DRANGE_MULTI_EXPO'):
        table = native.fact('menu_symbol_tables')['code'].get(str(settings['UI_SETP_' + name]))
        if not table or table['count'] < 4:
            raise StockInputError(f'{firmware_id}: {name} code table differs')
        rows = [struct.unpack('<4i', native.read(table['address'] + i * 16, 16)) for i in range(4)]
        if any(row[0] != i or row[2] != i or row[3] != [65535, 100, 200, 400][i]
               for i, row in enumerate(rows)):
            raise StockInputError(f'{firmware_id}: {name} codes differ')
    iso_inputs = [7, 8, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29]
    for name in ('ISO', 'ISO_PSAM', 'ISO_MULTI_EXPO', 'ISO_PANORAMA'):
        table = native.fact('menu_symbol_tables')['code'].get(str(settings['UI_SETP_' + name]))
        if not table or table['count'] != 31:
            raise StockInputError(f'{firmware_id}: {name} code table differs')
        rows = [struct.unpack('<4i', native.read(table['address'] + i * 16, 16)) for i in range(31)]
        if (rows[0] != (0, 0, 0, 65535) or
                [row[0] for row in rows[6:28]] != list(range(9, 31)) or
                [row[2] for row in rows[6:28]] != iso_inputs or
                [row[0] for row in rows[28:31]] != [1, 2, 3]):
            raise StockInputError(f'{firmware_id}: {name} ISO codes differ')
    axes = (('BASE', list(range(25, 9, -1)) + [8], list(range(17))),
            ('MAX', [5, 4, 3, 2, 1], [4, 0, 1, 2, 3]),
            ('LOWSPD_SHUT', list(range(14, -1, -1)), list(range(15))))
    banks = ('PSAM', 'ADV_MULTI_EXPO', 'PANORAMA')
    for axis, inputs, profiles in axes:
        bank_fields = []
        for bank in banks:
            fields = []
            for profile in (1, 2, 3):
                name = 'UI_SETP_ISOAUTO' + (str(profile) if profile > 1 else '') + '_SET_' + axis + '_' + bank
                setting = settings[name]
                table = native.fact('menu_symbol_tables')['code'].get(str(setting))
                if native.setting_names.get(setting) != name or not table or table['count'] != len(inputs):
                    raise StockInputError(f'{firmware_id}: {name} code table differs')
                rows = [struct.unpack('<4i', native.read(table['address'] + i * 16, 16)) for i in range(len(inputs))]
                if [row[0] for row in rows] != profiles or [row[2] for row in rows] != inputs:
                    raise StockInputError(f'{firmware_id}: {name} codes differ')
                fields.append(str(setting) + 'u')
            bank_fields.append('{' + ', '.join(fields) + '}')
        lines.append(f'#define FM_STOCK_ISOAUTO_{axis}_FIELDS {{{", ".join(bank_fields)}}}')
    return lines


def tone_lines(native, settings, firmware_id):
    # HIGHLIGHT, SHADOW and COLOR keep the same five profile/input keys on the
    # checked EXR II bodies; the provider's catalog is the menu index order.
    import struct
    for name in ('HIGHLIGHT', 'SHADOW', 'STILLCOLOR'):
        table = native.fact('menu_symbol_tables')['code'].get(str(settings['UI_SETP_' + name]))
        if not table or table['count'] != 5:
            raise StockInputError(f'{firmware_id}: {name} code table differs')
        rows = [struct.unpack('<4i', native.read(table['address'] + i * 16, 16)) for i in range(5)]
        profiles = [3, 4, 0, 6, 5] if name == 'STILLCOLOR' else list(range(5))
        inputs = [2, 3, 0, 5, 4] if name == 'STILLCOLOR' else list(range(5))
        if any(row[0] != profiles[i] or row[2] != inputs[i] or row[3] != 20 - 10 * i
               for i, row in enumerate(rows)):
            raise StockInputError(f'{firmware_id}: {name} codes differ')
    return []


def film_field_lines(firmware_id, inputs):
    """FILM SIMULATION's ui_input_settings offset on this body (X70 +0x8c,
    X100T +0x88), from its checked layout; a body without one keeps the X70
    struct member."""
    from tools.bringup.input_settings_layout import fields
    for path in (stock_facts.ledger_file(firmware_id, 'ui-input-settings-layout.generated.json'),
                 stock_facts.ledger_file(firmware_id, 'input-setting-fields.json')):
        if path.is_file():
            inputs[str(path.relative_to(ROOT))] = sha256(path.read_bytes()).hexdigest()
    try:
        offset = fields(firmware_id).get('fsim', (None,))[0]
    except ValueError:
        offset = None
    if offset is None:
        return ['#define FM_STOCK_FSIM_OFFSET offsetof(struct shared_ui_input_settings, fsim)']
    return [f'#define FM_STOCK_FSIM_OFFSET {offset:#x}u']


def generate(out, firmware_id):
    entry = registry.load(firmware_id)
    inputs = {}

    def read(path):
        data = path.read_bytes()
        inputs[str(path.relative_to(ROOT))] = sha256(data).hexdigest()
        return json.loads(data)

    def member(value, name, qualified):
        if not isinstance(value, dict) or value.get(name) is None:
            raise StockInputError(f'{firmware_id}: no {qualified} fact')
        return value[name]

    def identity(document, name):
        if (document.get('firmware_id') != firmware_id
                or document.get('firmware_sha256') != entry['source']['sha256']):
            raise StockInputError(f'{firmware_id}: {name} fact identity differs')

    directory = catalog_directory(firmware_id)
    setting_path = directory / 'ui-setting-names.generated.json' if directory else None
    if setting_path is None or not setting_path.is_file():
        raise StockInputError(f'{firmware_id}: no ui_setting_names fact')
    setting_document = read(setting_path)
    identity(setting_document, 'ui_setting_names')
    settings = member(setting_document, 'ui_setting_names', 'ui_setting_names')
    fact_path = stock_facts.firmware_file(entry, 'facts.json')
    if not fact_path.is_file():
        raise StockInputError(f'{firmware_id}: no facts document')
    fact_document = read(fact_path)
    identity(fact_document, 'stock inputs')
    facts = member(fact_document, 'facts', 'facts')

    def fact(name):
        return member(member(facts, name, name), 'value', name)

    lines = [f'/* Generated by generate.py for {firmware_id} from its ui_setting_names,',
             ' * ui_mode and ui_modes facts. */',
             '#ifndef FM_STOCK_ACTION_FACTS_H', '#define FM_STOCK_ACTION_FACTS_H', '']
    lines += setting_lines(settings, firmware_id)
    modes = fact('ui_modes')
    if 'rec' not in modes:
        raise StockInputError(f'{firmware_id}: ui_modes has no rec')
    lines.append(f'#define FM_STOCK_MODE_REC {modes["rec"]}u')
    lines.append(f'#define FM_STOCK_MODE_ADDRESS {fact("ui_mode"):#x}u')
    lines += film_field_lines(firmware_id, inputs)
    native = StockInputs(firmware_id)
    check_mf_setting(settings, native.setting_names, firmware_id)
    lines += quality_lines(native, settings, firmware_id)
    lines += popup_lines(native, firmware_id)
    lines += lcd_lines(settings, firmware_id, read)
    lines += tele_lines(settings, native.setting_names, firmware_id)
    lines += size_aspect_lines(native, settings, firmware_id)
    lines += choice_table_lines(native, firmware_id)
    lines += photometry_lines(native, settings, firmware_id)
    lines += guide_lines(native, settings, firmware_id)
    lines += advanced_lines(native, settings, firmware_id)
    lines += bracket_lines(native, settings, firmware_id)
    lines += ui_task_lines(native, firmware_id)
    lines += fn_lines(native, firmware_id)
    lines += wb_lines(native, settings, firmware_id)
    lines += tone_lines(native, settings, firmware_id)
    state, _ = native_fn_contract(native)
    native_fn = member(state, 'FN_OPERATION_ADDRESS', 'native Fn operation selector')
    lines.append(f'#define FUJIMOD_NATIVE_FN_OPERATION_ADDRESS {native_fn:#x}u')
    inputs.update(native.inputs)
    # DRIVE as stock's DRIVE menu lists it; a mode-variant row (CH, CL)
    # applies its mode key with the row's DRIVE key. A row's list setting is
    # the one stock's DRIVE menu applies when the row is chosen.
    drive = next((action for action in stock_choices.curated(firmware_id) if action['id'] == 'drive'), None)
    values = drive['values'] if drive else []
    check_drive(native, settings, firmware_id, drive['setting'] if drive else 0)
    lines.append(f'#define FM_STOCK_DRIVE_SETTING {drive["setting"] if drive else 0:#x}u')
    lines.append(f'#define FM_STOCK_DRIVE_CHOICE_COUNT {len(values)}u')
    lines.append('#define FM_STOCK_DRIVE_CHOICES \\')
    lines += [f'    {{{v["key"]:#x}u, {v["apply_key"]:#x}u, {v["mode_setting"]:#x}u, {v["mode_key"]:#x}u, '
              f'{v["caption"]:#x}u, {v["list_setting"]:#x}u, "{v["name"]}"}}, \\' for v in values]
    lines.append('')
    inputs.update(stock_choices.inputs(firmware_id).inputs)
    for dependency in ('decomp/mods/lib/resources/native_state_inputs.py',
                       'decomp/mods/lib/resources/stock_choices.py',
                       'tools/bringup/locators/state_hints.py',
                       'tools/bringup/key_trace.py',
                       'tools/bringup/locators/record_input.py'):
        path = ROOT / dependency
        inputs[dependency] = sha256(path.read_bytes()).hexdigest()
    lines += ['', '#endif']
    out.mkdir(parents=True, exist_ok=True)
    (out / 'fm_stock_action_facts.h').write_text('\n'.join(lines) + '\n')
    return inputs


if __name__ == '__main__':
    run_generator(generate)
