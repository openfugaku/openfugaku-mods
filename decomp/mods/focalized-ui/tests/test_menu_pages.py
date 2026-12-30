"""Lists of the X-S10 3.11 and X-T4 2.12 whose row says what the next page is for, and pages that hold a value of their own.

Stock stores the row its cursor stands on, before the row's page opens. Two shapes of list depend on it:
- several rows open one page (LENS 1 to LENS 6 of MOUNT ADAPTOR SETTING, IP ADDRESS, NETMASK and GATEWAY of a manual
  address): the page shows and sets what the row stored names;
- the rows are the values of the list's own setting, and one of them opens a second list (FACE DETECTION ON with the
  eye setting, OFF).
The Focal menu follows a list of either shape only when the target names it: stock runs it (FOCAL_XT3_MENU_STOCK_LISTS,
EDIT/SAVE CUSTOM SETTING, the lists stock fills, WHITE BALANCE), or the page keeps the row
(FOCAL_XT3_MENU_ROW_CHOICE_LISTS). This walks stock's still and movie menus in the image and says no such list is
missed. The movie menu is walked too: it has lists of its own."""
import json
from pathlib import Path
import struct

import pytest

from decomp.mods.lib.films.xt3 import curve_registry
from tools import firmware_registry, stock_facts

MODS = Path(__file__).resolve().parents[2]
BODIES = ('xs10-311', 'xt4-212')
FIRST_TABS = ('FOCAL_XP4_TAB_IMAGE_QUALITY', 'FOCALIZED_XT3_MOVIE_FIRST_TAB_KEY')
END, GROUP, ICONS, RECORD_BYTES, ROW_WORD = 0x7ffffffe, 9, 0xff000000, 48, 1
# The still tab table's last header where it holds dial and touch pop-ups, no tab.
POPUPS = {'xs10-311': 0x14fe270}
# Lists of these shapes the Focal menu follows by a rule of its own.
FOLLOWED = {
    'FUNCBUTTON': 'FUNCTION (Fn) SETTING: the row names the button for each read and store (fn_button)',
    'INF_CUSTOM': 'LARGE INDICATORS SETTING, L1 to R4: likewise',
    'MYMENU_SELECT1': 'MY MENU SETTING > ADD ITEMS, still: stock runs it, its rows have no caption',
    'MYMENU_MOVIE_SELECT1': 'the same for the movie MY MENU',
    'ISO': 'ISO: the picker stores the AUTO profile, then opens its page (page_picker_property)',
    '8FOCUS_ACTION': 'FOCUS LEVER SETTING: PUSH and TILT are settings of their own; the row stored is only the cursor',
}


def number(value):
    return int(str(value), 0)


class Body:
    """A body's declared facts, setting ids by name, and image."""
    def __init__(self, firmware):
        target = json.loads((MODS / f'targets/{firmware}.json').read_text())
        facts = json.loads(stock_facts.firmware_file(firmware_registry.load(firmware), 'facts.json').read_text())
        self.defines, self.key_list = target['defines'], target['menu_layout']['key_list']
        self.names = facts['facts']['menu_setting_names']['value']
        self.firmware = firmware
        self.read = curve_registry.firmware_reader(firmware)

    def settings(self, names):
        """The ids of the named settings this body has."""
        return {self.names[f'UI_SETP_{name}'] for name in names if f'UI_SETP_{name}' in self.names}


@pytest.fixture(scope='module', params=sorted(BODIES))
def body(request):
    try:
        return Body(request.param)
    except Exception as error:      # firmware not materialized
        pytest.skip(str(error))


def stock_runs(facts):
    """The settings of the lists stock runs itself."""
    listed = {number(value) for value in facts['FOCAL_XT3_MENU_STOCK_LISTS']}
    listed |= {number(value) for name, value in facts.items() if name.startswith('FOCAL_XT3_LIST_')}
    return listed | {number(facts[name]) for name in ('FOCAL_XT3_STOCK_CUSTOM_MENU_PROPERTY', 'FOCAL_XT3_MENU_WB_PROPERTY',
                                                      'FOCAL_XT3_MENU_WB_MOVIE_PROPERTY') if name in facts}


class Menu:
    def __init__(self, body):
        self.read, self.key_list = body.read, body.key_list
        self.followed = body.settings(FOLLOWED)

    def words(self, at, count):
        return struct.unpack(f'<{count}I', self.read(at, 4 * count))

    def table(self, at):
        """(setting, parent, rows as (key, child), each row's record word 1) of a table header."""
        _, setting, _, _, parent, rows, records, _ = self.words(at, 8)
        listed = []
        while rows and (row := self.words(rows + 8 * len(listed), 2))[0] != END:
            listed.append(row)
        shown = [self.words(records + RECORD_BYTES * index, 2)[ROW_WORD] if records else 0
                 for index in range(len(listed))]
        return setting & 0xffff, parent, listed, shown

    def tabs(self, first_key):
        """The tab headers beside the tab with key `first_key`."""
        at, stride = number(self.key_list['address']), self.key_list['stride']
        while (entry := self.words(at, 2))[0] != first_key:
            at += stride
        return [child for _, child in self.table(self.table(entry[1])[1])[2] if child]

    def missed(self, at, handled, way=()):
        """{setting: way} of the lists below `at` that have one of the shapes and are not handled."""
        found = {}
        setting, _, listed, shown = self.table(at)
        opened = [child for _, child in listed if child and self.table(child)[2]]
        holds = opened and any(0 < word < ICONS for word in shown)
        if len(way) > 0 and setting != GROUP and setting not in handled and (holds or len(set(opened)) < len(opened)):
            found[setting] = way
        for key, child in listed:
            if child and self.table(child)[0] not in handled - self.followed:
                found.update(self.missed(child, handled, (*way, key)))
        return found


def test_every_list_whose_row_names_its_page_is_followed(body):
    menu, facts = Menu(body), body.defines
    handled = stock_runs(facts) | {number(value) for value in facts['FOCAL_XT3_MENU_ROW_CHOICE_LISTS']} | menu.followed
    popups = POPUPS.get(body.firmware)
    missed = {}
    for name in FIRST_TABS:
        for tab in menu.tabs(number(facts[name])):
            if tab != popups:
                missed.update(menu.missed(tab, handled))
    names = {setting: name for name, setting in body.names.items()}
    assert not missed, {names.get(setting, hex(setting)): [hex(key) for key in way] for setting, way in missed.items()}


def test_the_walk_finds_the_lists_it_is_for(body):
    """With nothing handled the walk names the lists of both shapes, still and movie."""
    menu = Menu(body)
    found = {}
    for name in FIRST_TABS:
        for tab in menu.tabs(number(body.defines[name])):
            found.update(menu.missed(tab, set()))
    several = {'CUSTOM_EDIT_NAME_EDIT', 'MNT_ADPT', 'AFC_SET_CALL', 'ADDRESS_SETTING_MANUAL_ITEM', 'FUNCBUTTON'}
    value = {'FACEDETECT', 'FACEDETECT_MOVIE', 'MF_ASSIST', 'MF_ASSIST_MOVIE',
             'FOCUS_LIMIT', 'EVF_CONTROL', 'MIC_LEVEL_SETTING', 'EXT_MIC_LEVEL_SETTING'}
    names = {setting: name for name, setting in body.names.items()}
    assert body.settings(several | value) <= set(found), sorted(names.get(setting, hex(setting)) for setting in found)


def custom_setting_rows(menu, defines, at, parent_key=None):
    """(setting, row) of the lists below `at` whose row the custom setting code of xt3_menu_model.c acts on: SAVE
    CURRENT SETTINGS (custom_current_row_slot), RESET (Focalized_xt3MenuCustomResetRow) and a slot's page
    (Focalized_xt3MenuCustomEditSlot)."""
    save, edit = (number(defines[f'FOCAL_XP4_PROPERTY_CUSTOM_{name}']) for name in ('SAVE', 'EDIT'))
    setting, _, listed, _ = menu.table(at)
    found = set()
    for key, child in listed:
        if (setting == save and not child and key in (0, 15) and parent_key is not None
                or setting == edit and child and key < 7):
            found.add((setting, key))
        if child:
            found |= custom_setting_rows(menu, defines, child, key)
    return found


def test_the_x_s10_custom_setting_page_is_never_taken_for_the_x_t3s():
    """The X-S10 lists the functions first (EDIT/CHECK SETTING, then CUSTOM 1-4), the X-T3 the slots. Its two facts name
    its own settings, and none of its rows is one the X-T3's code would save or reset a slot from. With EDIT/CHECK's
    setting as the CUSTOM n page, its CUSTOM 1 row would be SAVE CURRENT SETTINGS and store over a slot."""
    try:
        body = Body('xs10-311')
    except Exception as error:      # firmware not materialized
        pytest.skip(str(error))
    names = {'EDIT': 'CUSTOM_SET_SAVE', 'SAVE': 'CUSTOM_MENU'}
    assert {name: number(body.defines[f'FOCAL_XP4_PROPERTY_CUSTOM_{name}']) for name in names} == \
        {name: body.names[f'UI_SETP_{setting}'] for name, setting in names.items()}
    menu = Menu(body)

    def rows(defines):
        return {row for name in FIRST_TABS for tab in menu.tabs(number(defines[name]))
                for row in custom_setting_rows(menu, defines, tab)}

    check = body.names['UI_SETP_CUSTOM_EDIT_PARAM']
    assert rows(body.defines) == set()
    assert (check, 0) in rows({**body.defines, 'FOCAL_XP4_PROPERTY_CUSTOM_SAVE': check})
