"""The X-Processor 4 Focal root and menu model read each body's stock ids as
target facts (FOCAL_XP4_*), not per-body #if blocks: every fact a body's
sources name is defined for that body, as a 32-bit number.
"""
import json
import re
from pathlib import Path

import pytest
from tools import firmware_registry, stock_facts

MODS = Path(__file__).resolve().parents[2]
ROOT = MODS.parents[1]
MOD = MODS / 'focalized-ui'
MENU_MODEL = MODS / 'lib/focal/xpp-menu-model'
FACT = re.compile(r'\bFOCAL_XP4_[A-Z0-9_]*[A-Z0-9]\b')
HEADER_DEFINE = re.compile(r'^#define\s+(FOCAL_XP4_\w+)\s+(\S+)', re.M)
# A fact the sources take from this symbol where the target names it.
BY_SYMBOL = {'FOCAL_XP4_STOCK_UI_REQUESTS': 'ui_outstanding_requests',
             'FOCAL_XP4_STOCK_UI_MACHINES': 'ui_machine_states'}
# Facts a body may leave out, whole groups of them: the sources ask with #ifdef. Without the first group the hidden
# warm-up waits a fixed time for the camera's start; without the second no key code is a switch's state; without the
# third GRAIN EFFECT is one list (X-T3).
OPTIONAL = [{'FOCAL_XP4_KEY_CAMERA_READY', 'FOCAL_XP4_KEY_STABILIZER_ON'},
            {'FOCAL_XP4_KEY_STATES_FROM', 'FOCAL_XP4_KEY_SWITCH_FIRST', 'FOCAL_XP4_KEY_SWITCH_LAST'},
            {'FOCAL_XP4_PROPERTY_GRAIN_ROUGHNESS'}]
BODIES = sorted(json.loads((MENU_MODEL / 'lib.json').read_text())['xpp']['target_sources'])


def used_facts(body):
    mod = json.loads((MOD / 'mod.json').read_text())
    lib = json.loads((MENU_MODEL / 'lib.json').read_text())
    sources = [MOD / name for name in mod['xp4']['sources'] + mod['xp4']['target_sources'][body]]
    sources += [MENU_MODEL / name for name in lib['sources'] + lib['xpp']['target_sources'][body]]
    headers = list(MOD.glob('*.h')) + list((MENU_MODEL / 'include').glob('*.h'))
    names = set()
    for path in sources + headers:
        text = re.sub(r'/\*.*?\*/', '', path.read_text(encoding='utf-8'), flags=re.S)
        names |= set(FACT.findall(text))
    return names


def defined_facts(body):
    target = json.loads((MODS / f'targets/{body}.json').read_text())
    if 'header' in target:
        text = (ROOT / target['header']).read_text(encoding='utf-8')
        return {name: int(value.rstrip('uU'), 0) for name, value in HEADER_DEFINE.findall(text)}
    return {name: int(str(value), 0) for name, value in target.get('defines', {}).items()
            if name.startswith('FOCAL_XP4_')}


def test_every_xp4_body_has_menu_model_sources():
    assert BODIES == ['xe4-201', 'xs10-311', 'xt3-511', 'xt4-212']


@pytest.mark.parametrize('body', BODIES)
def test_each_fact_a_body_uses_is_defined_for_it(body):
    used, defined = used_facts(body), defined_facts(body)
    symbols = json.loads((MODS / f'targets/{body}.json').read_text()).get('symbols', {})
    named = {fact for fact, symbol in BY_SYMBOL.items() if symbol in symbols}
    assert used, body
    assert not named & set(defined), 'one fact written twice'
    left_out = [group for group in OPTIONAL if not group & set(defined)]
    assert sorted(used - named - set(defined) - set().union(*left_out)) == []
    assert all(0 <= value <= 0xffffffff for value in defined.values())


# The setting each FOCAL_XP4_PROPERTY_* fact names, by the firmware's own name for it. CUSTOM_EDIT and CUSTOM_SAVE are
# not here: no body with published names has the X-T3's settings of those two pages.
PROPERTIES = {
    'AUTHOR_INFO': 'ARTIST', 'BRIGHTNESS': 'BRIGHTNESS', 'BUTTON': 'INF_SET_LEFT1', 'COMMANDER': 'FLASH_GR',
    'COPYRIGHT_INFO': 'SHOOTER_COPYRIGHT', 'CREATE_FOLDER': 'KEYBORD_LARGE_FOLDER_CREATE',
    'CUSTOM_SELECT': 'CUSTOM_SET_CALL', 'DATE_FORMAT': 'DATE_FORMAT', 'DATE_TIME': 'DATETIME',
    'EDIT_CUSTOM_NAME': 'CUSTOM_SAVE_NAME', 'EDIT_FILE_NAME_FIRST': 'FILE_NAME_ADOBERGB',
    'EDIT_FILE_NAME_SECOND': 'FILE_NAME_SRGB', 'FACE_DETECTION': 'FACEDETECTANDEYEAF', 'FILM': 'FILM_SIM',
    'FLASH_CHANNEL': 'FLASH_WIRELESS_CH', 'FLASH_FUNCTION': 'FLASH_PATTERN_MENU', 'FN': 'FUNC_SET',
    'GRAIN_ROUGHNESS': 'GRAIN',
    'IMAGE_SIZE': 'PIXEL', 'INFO_PICKER': 'MOVIE_CODEC', 'INTERVAL': 'INTERVAL_HOUR', 'ISO_AUTO': 'ISO',
    'LED_LIGHT': 'FLASH_LEDSET', 'MOVIE_MODE': 'MOVIE_MODE_MENU', 'MOVIE_RATE': 'MOVIE_FPS',
    'MOVIE_SIZE': 'MOVIE_PIXEL', 'QUICK_SLOT': 'Q_MENU_SELECT1', 'SETUP_LCD_BRIGHTNESS': 'LCD_BRIGHTNESS',
    'TOUCH': 'TOUCH_MODE'}
# What the X-T4, whose menu is the menu tree (lib/menu-provider-stock/xp4), names besides.
MENU_TREE_PROPERTIES = {
    'AF_RANGE': 'FOCUS_LIMIT', 'AF_RANGE_APPLY': 'FOCUS_LIMIT_FOCUS_RANGE_EFFECT', 'CONNECTION': 'PCSHOOT_MODE',
    'DEVICE_NAMES': 'PAIRING_DEV_NAME', 'EVF_BRIGHTNESS': 'EVF_CONTROL', 'EVF_LEVEL': 'EVF_BRIGHTNESS',
    'FOCUS_BKT': 'FOCUS_BKT_SELECT', 'GRAIN_EFFECT': 'GRAIN_SETTING',
    'GRAIN_SIZE': 'GRAIN_SIZE', 'HIGH_SPEED_REC': 'HS_MOVIE_MODE', 'LOCK': 'FUNCLOCK_KIND',
    'LOCK_FIRST': 'FUNCLOCK_FOCUSMODE', 'LOCK_LAST': 'FUNCLOCK_AREA_DATE_TIME', 'PAIRING_DELETE': 'PAIRING_DELETE',
    'QUICK_COUNT': 'Q_MENU_DISPNUM', 'QUICK_COUNT_MOVIE': 'Q_MENU_DISPNUM_MOVIE',
    'START_TIME': 'TIMECODE_RECTIME_SET', 'TIME_DIFFERENCE': 'WORLDSELECT', 'WB': 'WB',
    'ZONE_HOME': 'TIMEZONE_ITEM_HOME', 'ZONE_LOCAL': 'TIMEZONE_ITEM_LOCAL'}
UNNAMED_PROPERTIES = {'CUSTOM_EDIT', 'CUSTOM_SAVE'}
NAMED_BODIES = [('xe4-201', 'xe4-201'), ('xs10-311', 'xs10-311'), ('xt4-212', 'xt4-212')]


@pytest.mark.parametrize('body, firmware', NAMED_BODIES)
def test_each_property_is_the_bodys_own_setting(body, firmware):
    """A setting's number differs per body: a number copied from another one names some other setting (the X-T3's
    copyright text, 0x370, is the X-E4's INFORMATION CONTRAST ADJ.)."""
    facts = json.loads(stock_facts.firmware_file(firmware_registry.load(firmware), 'facts.json').read_text(encoding='utf-8'))
    names = facts['facts']['menu_setting_names']['value']
    prefix = 'FOCAL_XP4_PROPERTY_'
    defined = {name[len(prefix):]: value for name, value in defined_facts(body).items() if name.startswith(prefix)}
    expected = dict(PROPERTIES)
    if body == 'xt4-212':
        expected.update({name: setting for name, setting in MENU_TREE_PROPERTIES.items() if name in defined})
    assert set(defined) == set(expected) | UNNAMED_PROPERTIES
    assert {name: hex(defined[name]) for name in expected} == \
        {name: hex(names[f'UI_SETP_{setting}']) for name, setting in expected.items()}


STOCK_ROWS = {
    'FOCAL_XT3_MENU_WB_PROPERTY': 'WB', 'FOCAL_XT3_MENU_WB_MOVIE_PROPERTY': 'WB_MOVIE',
    'FOCAL_XT3_LIST_MY_MENU': 'MYMENU', 'FOCAL_XT3_LIST_SELECT_FOLDER': 'FOLDER_NAME_SELECT',
    'FOCAL_XT3_LIST_PAIRING_SELECT': 'PAIRING_SELECT', 'FOCAL_XT3_LIST_PAIRING_DELETE': 'PAIRING_DELETE',
    'FOCAL_XT3_LIST_BT_DEVICES': 'BT_DEVICE_LIST', 'FOCAL_XT3_LIST_PC_SAVE_DELETE': 'WILESS_PCSAVE_CANCEL',
    'FOCAL_XT3_LIST_PLAY_PHOTOBOOK': 'PLAY_PHOTOBOOK', 'FOCAL_XT3_LIST_PLAY_PC_SAVE': 'PLAY_PC_SAVE'}
XT4_STOCK_LISTS = [
    'FORMAT', 'MYMENU_MOVIE', 'FOCUS_LIMIT', 'RESET_CATEGORY', 'WORLDSELECT', 'PCSHOOT_MODE', 'PCSHOOT_CHECK',
    'AE_BKT_SHOT_TYPE', 'AE_BKT_SEQUENCE', 'MNT_ADPT', 'HS_MOVIE_MODE', 'TIMECODE_RECTIME_SET', 'AFC_SET_CALL',
    'INTERVAL', 'DUST_REDUCTION', 'ADDRESS_SETTING', 'WILESS_COM_INIT',
    'CUSTOM_SET_SAVE', 'CUSTOM_SET_SAVE_MOVIE', 'MULTI_EXPO', 'TIMEZONE_HOME']


@pytest.mark.parametrize('body, firmware', [('xs10-311', 'xs10-311'), ('xt4-212', 'xt4-212')])
def test_the_rows_handed_to_stock_are_the_bodys_own_settings(body, firmware):
    """Setting ids differ per body: another body's id is some other setting (the X-T3's Bluetooth DEVICE
    LIST, 309, is the X-T4's RESET)."""
    facts = json.loads(stock_facts.firmware_file(firmware_registry.load(firmware), 'facts.json').read_text(encoding='utf-8'))
    names = facts['facts']['menu_setting_names']['value']
    defines = json.loads((MODS / f'targets/{body}.json').read_text(encoding='utf-8'))['defines']
    assert {name: int(defines[name], 0) for name in STOCK_ROWS} == \
        {name: names[f'UI_SETP_{setting}'] for name, setting in STOCK_ROWS.items()}


def test_the_x_e4_rows_handed_to_stock_are_its_own_settings():
    """The X-E4's names hold no BT_DEVICE_LIST: its number follows PAIRING_NUM's, as on the X-S10 and the X-T4.
    WHITE BALANCE is not handed over."""
    names = json.loads(stock_facts.firmware_file(firmware_registry.load('xe4-201'), 'facts.json').read_text(encoding='utf-8'))
    names = names['facts']['menu_setting_names']['value']
    defines = json.loads((MODS / 'targets/xe4-201.json').read_text(encoding='utf-8'))['defines']
    expected = {name: names[f'UI_SETP_{setting}'] for name, setting in STOCK_ROWS.items()
                if setting not in ('BT_DEVICE_LIST', 'WB', 'WB_MOVIE')}
    expected['FOCAL_XT3_LIST_BT_DEVICES'] = names['UI_SETP_PAIRING_NUM'] + 1
    expected['FOCAL_XT3_FOCAL_LENGTH_PROPERTY'] = names['UI_SETP_FOCAL_LENGTH_100_PLACE']
    assert {name: int(defines[name], 0) for name in expected} == expected


def test_the_x_t4_hands_these_lists_to_stock():
    facts = json.loads(stock_facts.firmware_file(firmware_registry.load('xt4-212'), 'facts.json').read_text(encoding='utf-8'))
    names = facts['facts']['menu_setting_names']['value']
    defines = json.loads((MODS / 'targets/xt4-212.json').read_text(encoding='utf-8'))['defines']
    assert [int(value, 0) for value in defines['FOCAL_XT3_MENU_STOCK_LISTS']] == \
        [names[f'UI_SETP_{setting}'] for setting in XT4_STOCK_LISTS]


@pytest.mark.parametrize('fact', ['ROW_CHOICE_LISTS', 'HELD_PAGE_VALUES', 'LIVE_BACK_RESTORES'])
def test_the_x_t4_and_the_x_s10_list_the_same_settings(fact):
    listed = {}
    for body, firmware in (('xs10-311', 'xs10-311'), ('xt4-212', 'xt4-212')):
        facts = json.loads(stock_facts.firmware_file(firmware_registry.load(firmware), 'facts.json').read_text(encoding='utf-8'))
        names = {number: name for name, number in facts['facts']['menu_setting_names']['value'].items()}
        defines = json.loads((MODS / f'targets/{body}.json').read_text(encoding='utf-8'))['defines']
        listed[body] = {names[int(value, 0)] for value in defines[f'FOCAL_XT3_MENU_{fact}']}
    assert listed['xt4-212'] == listed['xs10-311']


def test_shared_sources_name_no_body():
    """Body selection is the sources list and the facts, never a body flag."""
    mod = json.loads((MOD / 'mod.json').read_text())
    lib = json.loads((MENU_MODEL / 'lib.json').read_text())
    shared = [MOD / name for name in mod['xp4']['sources']] + [MENU_MODEL / name for name in lib['sources']]
    shared += [MENU_MODEL / 'xt3_menu_model.c', MENU_MODEL / 'xt3_quick_model.c']
    flags = re.compile(r'\bFOCAL_TARGET_(XT3_511|XT4_212|XE4_201)\b')
    assert [path.name for path in shared if flags.search(path.read_text(encoding='utf-8'))] == []
