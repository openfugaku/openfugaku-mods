#!/usr/bin/env python3
"""Generate stock_screen_facts.h, the classifier's numbers for one target.

Scenes come from the target's `ui_scene_names` catalog fact, settings from its
`ui_setting_names` catalog, stock's menu context word and its modes from the
`ui_mode` and `ui_modes` facts, and the menu cursor from its code-located
layout. State-array fields come from `mod_layouts`, the root roles from
`menu_roots`, and categories from the named `ui_event_codes` catalog. A
missing fact is a target-input refusal that names it, so the mod's
availability reports what the body lacks.

Run by the build as `gen_stock_screen.py --out OUT --target TARGET --inputs RECEIPT`
(decomp/tools/modassets.py, "generate").
"""
from hashlib import sha256
import json
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]

from tools import firmware_registry as registry  # noqa: E402
from decomp.mods.lib.resources.stock_choice_inputs import StockInputError, display_levels, run_generator  # noqa: E402
from tools import stock_facts

# Stock scenes the classifier names, without their UILIB_SUB_SCR_ prefix.
SCENES = ('RECMODE', 'RECMENU', 'SETUP', 'PLAYMENU', 'RECQMENU', 'DPOFALLCANCEL',
          'PLAYSTART', 'PLAYINFO2_EVF_H', 'LCDOFF', 'LCDSET', 'CWB', 'CWB_GOOD')
# The shooting display through a shot, from the half-press to live view's
# return: each scene whose name starts with one of these. Its numbers differ by
# body. Movie, panorama and multi-frame scenes stay stock's.
SHOT_PREFIXES = ('RECSTART', 'RECMODE', 'RECS1START', 'FOCUSLOCK', 'SELFTIMER', 'INTERVAL_REC',
                 'CAFCONTINUOUS', 'POSTVIEW', 'CONTPOSTVIEW', 'RECSECPREV', 'CONTSAVE',
                 'BULB_COUNT', 'S2SHADESTART', 'OSDOFF')
# Stock's: other modes, the self-timer and interval settings, and the reviews
# that take keys of their own.
SHOT_STOCK_WORDS = ('MOVIE', 'PANORAMA', 'MULTIFRAME', 'SELFTIMERMODE', 'SET_MENU', 'START_TIME',
                    'ZOOM', 'THUMB', 'RECSECPREV_MULTIEXP')
# The ones every shot passes through.
SHOT_REQUIRED = ('RECS1START', 'FOCUSLOCK', 'OSDOFF_NOERR')
FOCUS_SCENES = (
    'AFAREASTART', 'AFAREASTART_EVF_H', 'AFAREA', 'AFAREA_EVF_H',
    'AFAREA_ZONETRACKSTART', 'AFAREA_ZONETRACKSTART_EVF_H',
    'AFAREA_ZONETRACK', 'AFAREA_ZONETRACK_EVF_H',
)
NETWORK_SCENES = (
    'WLANSEARCHING', 'WLANSEARCHING_EXWIFI', 'WLANSEARCHTIMEOUT',
    'WLANSEARCHHELP', 'WLANSEARCHHELP_EXWIFI', 'WLANSEARCHOK',
    'WLANSEARCHSTOP', 'WLANSEARCHSTOP_EXWIFI', 'WLANSENDCONFIRM', 'WLANSEND',
    'WLANSENDING', 'WLANSENDOK', 'WLANSENDSTOP', 'WLANSENDSTOP_EXWIFI',
    'WLANERROR', 'WLANERROR_EXWIFI',
    'WLAN_EASY_SET', 'WLAN_EASY_SET_CONNECT', 'WLAN_EASY_SET_CONNECT_OK', 'WLAN_EASY_SET_SEND',
    'WLAN_EASY_SET_SEND_OK', 'WLAN_EASY_SET_ERROR', 'PC_SAVE_ERR', 'PC_SAVE_CONNECT',
    'PC_SAVE_SEARCH', 'PC_SAVE_CONNECT_OK', 'PC_SAVE_CONFIRMING', 'PC_SAVE_SAVING', 'PC_SAVE_END',
    'PC_SAVE_TARGET_SELECT_VIEW', 'WLAN_ROUTER_CHOICE', 'WLANSSIDSET',
    'WLAN_SECURITY_MENU', 'WLANPASSSET', 'WLAN_SELECTSTART', 'WLAN_SELECT', 'WLAN_SELECTOK',
    'INSTAX_CONNECT', 'INSTAX_IMAGE_SELECT', 'INSTAX_SEND', 'INSTAX_END', 'INSTAX_CANCEL',
    'INSTAX_ERROR',
)
NETWORK_SETTINGS = ('WLAN_SSID', 'WLAN_SSID_LENGTH', 'SMARTPHONE_ID', 'SMARTPHONE_CONNECTED',
                    'PC_SAVE_MANUAL')
SHORTCUT_SETTINGS = ('WB_KELVIN', 'CONTINUOUS', 'FOCUS', 'SELFTIMER', 'FLASH', 'PIXEL', 'DRANGE', 'PHOTOMETRYMODE', 'LENS_CONV_SETTING', 'SHUTTER_TYPE', 'CUSTOM_SET_CALL', 'FACEDETECT', 'FLASH_COM', 'FILM_SIM_SET', 'THROUGH_EXP_PREV', 'CMD_DIAL', 'CTLRING_SET')
MODES = ('rec', 'play', 'setup_rec', 'setup_play')
LAYOUTS = {
    'MENU_CURSOR_CLASSIFIER': ('BASE', 'NODE_OFFSET', 'START_OFFSET', 'SAVED_OFFSET',
        'SAVED_STRIDE', 'SAVED_COUNT', 'DEPTH_OFFSET', 'ACTIVE_OFFSET'),
    'RECORD_TRANSITION_STATE': ('BASE', 'ELEMENT_BYTES', 'RECORD_OFFSET', 'MENU_OFFSET',
        'SHOOTING_DISPLAY', 'MENU', 'QUICK_MENU'),
}
EVENTS = ('UI_EVTID_REC_SETPARAM', 'UI_EVTID_SYS_SETPARAM')
# Stock setting names Focalized UI's rows compare, without their UI_SETP_ prefix.
SETTINGS = ('MENUCOM_ITEM', 'WILESS_PCSAVE_SET', 'PC_SAVE', 'REC_AUTO_FOCUS',
            'MF_ASSIST', 'PLAY_ERASE', 'PLAY_PROTECT', 'PLAY_RESIZE', 'PLAY_RAWDEVELOP',
            'PLAY_AUTOPLAY', 'PLAY_DPOF', 'QUALITY', 'ISO', 'WB', 'WILESS_COM_INIT',
            'FORMAT', 'PLAY_REDEYE', 'FILM_SIM', 'WB_TUNING_R', 'WB_TUNING_B',
            'REC_VIEW', 'WORLDSELECT', 'WORLDSIGN', 'WORLDHOUR', 'WORLDMINUTES',
            'GPS_TIME_DEAL', 'WORLDTIME', 'DATETIME', 'DATETIME_SET', 'DATE_FORMAT', 'INTERVAL',
            'INTERVAL_STATUS',
            'INTERVAL_HOUR', 'INTERVAL_MINUTE', 'INTERVAL_SECOND', 'INTERVAL_TIMES',
            'INTERVAL_START_HOUR', 'INTERVAL_START_MINUTE', 'LCD_BRIGHTNESS', 'LCD_CHROMA', 'EVF_CONTROL',
            'CUSTOM_SET_SAVE', 'CROSSKEY_SET', 'FUNC_SET', 'EXPOSURE', 'RESET_CATEGORY')
# Settings only some bodies have. A body without one gets a setting no node
# holds, so its declarations match nothing there.
OPTIONAL_SETTINGS = ('MNT_ADPT',)
# instax PRINTER CONNECTION SETTING: the SSID and password, and each of their digits.
INSTAX_SETTINGS = ('INSTAX_SSID', 'INSTAX_PASSWORD',
                   *(f'INSTAX_SSID_DIGIT{digit}' for digit in range(1, 9)),
                   *(f'INSTAX_PASSWORD_DIGIT{digit}' for digit in range(1, 5)))
NO_SETTING = 0xffffffff


def shot_ranges(firmware_id, scenes):
    """[first, last] scene numbers of the shooting display through a shot."""
    names = {name.removeprefix('UILIB_SUB_SCR_'): number for name, number in scenes.items()}
    for name in SHOT_REQUIRED:
        if name not in names:
            raise StockInputError(f'{firmware_id}: no scene UILIB_SUB_SCR_{name}')
    ranges = []
    for number in sorted({number for name, number in names.items()
                          if name.startswith(SHOT_PREFIXES)
                          and not any(word in name for word in SHOT_STOCK_WORDS)}):
        if ranges and ranges[-1][1] == number - 1:
            ranges[-1][1] = number
        else:
            ranges.append([number, number])
    return ranges


def catalog_directory(firmware_id):
    for record in (ROOT / 'fujimod/catalog/firmware').glob('*/*/firmware.json'):
        if json.loads(record.read_text()).get('id') == firmware_id:
            return record.parent
    return None


def generate(out, firmware_id):
    entry = registry.load(firmware_id)
    inputs = {}

    def read(path):
        data = path.read_bytes()
        inputs[str(path.relative_to(ROOT))] = sha256(data).hexdigest()
        return json.loads(data)

    directory = catalog_directory(firmware_id)
    def member(value, name, qualified):
        if not isinstance(value, dict) or value.get(name) is None:
            raise StockInputError(f'{firmware_id}: no {qualified} fact')
        return value[name]

    def identity(document, name):
        if (document.get('firmware_id') != firmware_id
                or document.get('firmware_sha256') != entry['source']['sha256']):
            raise StockInputError(f'{firmware_id}: {name} fact identity differs')

    scene_path = directory / 'ui-scene-names.generated.json' if directory else None
    if scene_path is None or not scene_path.is_file():
        raise StockInputError(f'{firmware_id}: no ui_scene_names fact')
    scene_document = read(scene_path)
    identity(scene_document, 'ui_scene_names')
    scenes = member(scene_document, 'ui_scene_names', 'ui_scene_names')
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

    lines = [f'/* Generated by gen_stock_screen.py for {firmware_id} from its ui_scene_names,',
             ' * ui_setting_names, ui_mode, ui_modes, mod_layouts, menu_roots and',
             ' * ui_event_codes facts. */',
             '#ifndef FOCALIZED_STOCK_SCREEN_FACTS_H', '#define FOCALIZED_STOCK_SCREEN_FACTS_H', '']
    owned_controls = firmware_id in ('x70-110', 'xe2-411')
    levels = display_levels(firmware_id, read)
    if 'EVF_CONTROL' in levels:
        lines.append('#define FOCALIZED_DIRECT_EVF_BRIGHTNESS 1')
    if 'LCD_BRIGHTNESS' in levels:
        lines.append('#define FOCALIZED_DIRECT_LCD_BRIGHTNESS 1')
    extra_scenes = FOCUS_SCENES + NETWORK_SCENES if owned_controls else ()
    for name in SCENES + extra_scenes:
        stock = 'UILIB_SUB_SCR_' + name
        if stock not in scenes:
            raise StockInputError(f'{firmware_id}: no scene {stock}')
        lines.append(f'#define FOCALIZED_SCENE_{name} {scenes[stock]:#x}u')
    lines.append('#define FOCALIZED_SHOT_SCENES ' + ', '.join(
        f'{{{first:#x}u, {last:#x}u}}' for first, last in shot_ranges(firmware_id, scenes)))
    extra_settings = ('PLAY_DISPMODE',) + NETWORK_SETTINGS if owned_controls else ()
    if owned_controls or firmware_id == 'xe2s-111':
        extra_settings += SHORTCUT_SETTINGS
    for name in SETTINGS + extra_settings:
        stock = 'UI_SETP_' + name
        if stock not in settings:
            raise StockInputError(f'{firmware_id}: no setting {stock}')
        lines.append(f'#define FOCALIZED_SETP_{name} {settings[stock]:#x}u')
    for name in INSTAX_SETTINGS + OPTIONAL_SETTINGS:
        lines.append(f'#define FOCALIZED_SETP_{name} {settings.get("UI_SETP_" + name, NO_SETTING):#x}u')
    modes = fact('ui_modes')
    for name in MODES:
        if name not in modes:
            raise StockInputError(f'{firmware_id}: ui_modes has no {name}')
        lines.append(f'#define FOCALIZED_UI_MODE_{name.upper()} {modes[name]}u')
    lines.append(f'#define FOCALIZED_UI_MODE_ADDRESS {fact("ui_mode"):#x}u')
    fields = member(fact('mod_layouts'), 'fields', 'mod_layouts.fields')
    located = {}
    for layout, names in LAYOUTS.items():
        field = member(fields, layout, 'mod_layouts.'+layout)
        if field.get('status') != 'reviewed':
            raise StockInputError(f'{firmware_id}: no reviewed mod_layouts.{layout} fact')
        constants = member(field, 'constants', 'mod_layouts.'+layout+'.constants')
        located[layout] = {name: member(constants, name, 'mod_layouts.'+layout+'.'+name) for name in names}
        for name, value in located[layout].items():
            if type(value) is not int or not 0 <= value < 2**32:
                raise StockInputError(f'{firmware_id}: invalid mod_layouts.{layout}.{name} fact')
            lines.append(f'#define FOCALIZED_{layout}_{name} {value:#x}u')
    cursor = located['MENU_CURSOR_CLASSIFIER']
    # The legacy scalar names the row word, not the object. Its checked row
    # offset must agree before publishing the object address for field reads.
    if fact('menu_cursor') != cursor['BASE'] + cursor['START_OFFSET']:
        raise StockInputError(f'{firmware_id}: menu_cursor fact differs from mod_layouts.MENU_CURSOR_CLASSIFIER')
    lines.append(f'#define FOCALIZED_MENU_CURSOR_ADDRESS {cursor["BASE"]:#x}u')
    roots = member(fact('menu_roots'), 'roles', 'menu_roots.roles')
    for role, name in (('shooting', 'SHOOTING'), ('setup', 'SETUP'),
                       ('playback', 'PLAYBACK'), ('quick_menu', 'QUICK_MENU')):
        value = member(roots, role, 'menu_roots.'+role)
        lines.append(f'#define FOCALIZED_MENU_ROOT_{name} {value:#x}u')
    event_path = directory / 'ui-event-codes.generated.json'
    if not event_path.is_file():
        raise StockInputError(f'{firmware_id}: no ui_event_codes fact')
    events = read(event_path)
    identity(events, 'ui_event_codes')
    codes = member(events, 'ui_event_codes', 'ui_event_codes')
    for name in EVENTS:
        value = member(codes, name, 'ui_event_codes.'+name)
        lines.append(f'#define FOCALIZED_{name} {value:#x}u')
    lines += ['', '#endif']
    out.mkdir(parents=True, exist_ok=True)
    (out / 'stock_screen_facts.h').write_text('\n'.join(lines) + '\n')
    return inputs


if __name__ == '__main__':
    run_generator(generate)
