"""menu_only rows stay off Fn/Q lists, and mod assignments persist in SETTINGS.JSN.

One graph-board boot of a card that links the engine (lib/menu), aspect-ratio (a normal
Q-assignable XPP entry) and menu-order (the XPP_MENU_ASSIGN_PERSIST owner), plus a test mod
declaring one menu_only item and one normal entry. The menu_only item keeps its I.Q. list row
but must not be offered in FUNCTION (Fn) SETTING or EDIT/SAVE QUICK MENU.

The second test drives the Q editor: assigning ASPECT RATIO to slot 2 writes
``xpp_assignments.q2`` through lib/settings without touching the settings bank, and clearing
the slot back to IMAGE SIZE removes the key again (so it cannot re-own after a reboot).
"""
import json
import sys
from pathlib import Path

import pytest

from tools import firmware_registry as registry

FIRMWARE = 'xt20-211'
TESTS = Path(__file__).resolve()
ASPECT_TESTS = TESTS.parents[4] / 'aspect-ratio' / 'xpp' / 'tests'

from decomp.mods.lib.menu.xpp.tests.xt20_camera import Camera, available, boot_seeded  # noqa: E402
from tools import stock_facts

NODE = 0x113a880
SETUP_LIST = 0xeb1858
BUTTON_LIST = 0xe8f910
FN_LIST = 0xe823a4
FUNC_SET_TABLE = 0xeafab0
QUICK_GRID = 0xe84484
QUICK_LIST = 0xebb660
SETUP_TAB = 5
FN_BUTTON_ROW = 1
AE_L = 5
BANK, BANK_SIZE = 0x114c36c, 0x1728
SETTINGS = 'FUJIMOD/SETTINGS.JSN'

TEST_MOD = r'''
#include "xpp_menu_entries.h"
#include "x70_menu.h"

extern struct xpp_menu_list ui_shooting_menu_node;

static unsigned int value;
static unsigned int get(void) { return value; }
static void set(unsigned int v) { value = v; }
static const char *const values[] = { "OFF", "ON" };
XPP_MENU_ENTRY(test_value_entry, .title = "TEST VALUE", .count = 2, .values = values,
               .get = get, .set = set);

static unsigned int menu_only_count(const struct x70_menu_item *item)
{ (void)item; return 2; }
static const char *menu_only_label(const struct x70_menu_item *item, unsigned int index)
{ (void)item; return index ? "B" : "A"; }
static int menu_only_current(const struct x70_menu_item *item) { (void)item; return 0; }
static void menu_only_apply(const struct x70_menu_item *item, unsigned int index)
{ (void)item; (void)index; }
static const struct x70_menu_choices menu_only_choices =
    { menu_only_count, menu_only_label, menu_only_current, menu_only_apply, 0 };
X70_MENU_ITEM(test_menu_only_item, VALUE) = {
    .parent = &ui_shooting_menu_node, .key = 0x9000, .label = "TEST MENU ONLY",
    .dynamic_choices = &menu_only_choices, .choice_capacity = 2, .menu_only = 1,
};
'''


def _mod(tmp_path):
    directory = tmp_path / 'menu_only_test'
    directory.mkdir()
    (directory / 'menu_only_test.c').write_text(TEST_MOD)
    (directory / 'mod.json').write_text(json.dumps(dict(
        name='menu_only_test', targets=[FIRMWARE], sources=['menu_only_test.c'],
        libs=['menu', 'menu-shooting', 'xpp-still'])))
    return directory


@pytest.fixture(scope='session')
def camera(tmp_path_factory):
    reason = available()
    if reason is not None:
        pytest.skip(reason)
    from decomp.tools import mod_ninja_xpp
    from tools.sd_boot import xpp_mods
    root = tmp_path_factory.mktemp('menu-only-assignments')
    build = mod_ninja_xpp.build(mod_ninja_xpp.Request(
        (_mod(root), 'aspect-ratio', 'menu-order'), target=FIRMWARE, region='located-0'))
    manifest = json.loads((build / 'manifest.json').read_text())
    xpp_mods.compose_card(FIRMWARE, build, root / 'card')
    board, options = boot_seeded((root / 'card/ffboot.bin').read_bytes(),
                                 {'FUJIMOD/SETTINGS.JSN': b'{}'})
    facts = json.loads(stock_facts.firmware_file(registry.load(FIRMWARE), 'facts.json').read_text())['facts']
    cam = Camera(board, facts, options['xpp_adc']['samples'])
    cam.root = root
    cam.symbols = {name: int(value, 0) for name, value in manifest['symbols'].items()}
    cam.focus_manual()
    cam.run(500_000_000)
    cam.run(400_000_000)
    yield cam
    board.close()


def menu_state(camera):
    return [camera.word(NODE + offset) for offset in (0, 4, 8, 0x10)] + \
        [camera.word(NODE + 0x850) & 0xff]


def step(camera, key, hold=15_000_000):
    before = menu_state(camera)
    camera.press(key, hold=hold, until=lambda: menu_state(camera) != before)


def tap(camera, key):
    step(camera, key, hold=9_000_000)


def cursor(camera):
    return camera.word(NODE + 8)


def move_to(camera, row):
    for _ in range((row - cursor(camera)) % camera.word(NODE + 0x10)):
        tap(camera, 'DOWN')
    assert cursor(camera) == row


def move_in(camera, count, row):
    for _ in range((row - cursor(camera)) % count):
        tap(camera, 'DOWN')
    assert cursor(camera) == row, (row, count, cursor(camera))


def leave_menu(camera):
    for _ in range(8):
        if not camera.word(NODE + 0x850) & 0xff:
            return
        tap(camera, 'DISP_B')
    assert not camera.word(NODE + 0x850) & 0xff, 'the menu stays open'


def labels(camera, table, word):
    resources = camera.word(table + 0x14)
    pointer = camera.word(table + 0x10)
    catalog = camera.word(0x2924FB8)
    result = []
    for index in range(256):
        if camera.word(pointer + 8 * index) == 0x7ffffffe:
            return result
        resource = camera.word(resources + index * 48 + 4 * word)
        text = ''
        if resource >> 24 == 0xfe:
            address = camera.symbols['xpp_menu_labels'] + (resource & 0xffffff) * 32
            text = bytes(camera.board.read_physical(address, 32)).split(b'\0')[0].decode()
        elif 0xffff < resource < 0xfe000000 and camera.word(resource) == 0x54787058:
            text = bytes(camera.board.read_physical(camera.word(resource + 4), 64)).split(b'\0')[0].decode()
        if not text and 0 < resource < 0xBE7:
            entry = camera.word(catalog + 8 * resource + 4)
            if entry and camera.word(entry):
                text = bytes(camera.board.read_physical(camera.word(entry), 128)).decode(
                    'utf-16-le', errors='replace').split('\0')[0]
        while text and '\ue000' <= text[0] <= '\uf8ff':
            text = text[1:]
        result.append(text)
    raise AssertionError('unterminated list')


def open_quick_editor(camera):
    """MENU/OK to EDIT/SAVE QUICK MENU's slot grid (slot 1 under the cursor)."""
    step(camera, 'EXE_M')
    step(camera, 'LEFT')
    for _ in range(SETUP_TAB):
        step(camera, 'DOWN')
    step(camera, 'RIGHT')
    assert camera.word(NODE) == SETUP_LIST
    move_to(camera, 3)                                   # BUTTON/DIAL SETTING
    step(camera, 'RIGHT')
    assert camera.word(NODE) == BUTTON_LIST
    move_to(camera, 0)                                   # EDIT/SAVE QUICK MENU
    step(camera, 'RIGHT')
    assert camera.word(NODE) == QUICK_GRID and cursor(camera) == 0


def open_fn_list(camera):
    step(camera, 'EXE_M')
    step(camera, 'LEFT')
    for _ in range(SETUP_TAB):
        step(camera, 'DOWN')
    step(camera, 'RIGHT')
    assert camera.word(NODE) == SETUP_LIST
    move_to(camera, 3)
    step(camera, 'RIGHT')
    assert camera.word(NODE) == BUTTON_LIST
    move_to(camera, FN_BUTTON_ROW)
    step(camera, 'RIGHT')
    assert camera.word(NODE) == FN_LIST
    move_to(camera, AE_L)
    step(camera, 'RIGHT')
    assert camera.word(NODE) == FUNC_SET_TABLE


def settings(camera):
    try:
        return json.loads(bytes(camera.board.native.card_read('sd', SETTINGS)))
    except Exception as error:  # noqa: BLE001 - no file or a partial write
        return dict(error=repr(error))


def wait_for(camera, predicate, message, attempts=60):
    for _ in range(attempts):
        value = predicate()
        if value:
            return value
        camera.run(100_000_000)
    raise AssertionError(message)


def test_a_mod_assignment_is_persisted_and_cleared(camera):
    bank = bytes(camera.board.read_physical(BANK, BANK_SIZE))
    open_quick_editor(camera)
    tap(camera, 'RIGHT')                                 # Q slot 2
    assert cursor(camera) == 1
    tap(camera, 'EXE_M')
    assert camera.word(NODE) == QUICK_LIST
    camera.run(300_000_000)
    rows = labels(camera, QUICK_LIST, 2)
    move_in(camera, len(rows), rows.index('ASPECT RATIO'))
    tap(camera, 'EXE_M')
    assert camera.word(NODE) == QUICK_GRID
    assert camera.word(camera.symbols['xpp_menu_assign_last']) >> 16 == 0x161 + 1
    leave_menu(camera)                                   # lib/settings only writes in REC, menu closed
    wait_for(camera, lambda: settings(camera).get('xpp_assignments', {}).get('q2') == 'ASPECT RATIO',
             'the assignment was not written to SETTINGS.JSN')
    assert bytes(camera.board.read_physical(BANK, BANK_SIZE)) == bank, 'the settings bank changed'

    open_quick_editor(camera)
    tap(camera, 'RIGHT')                                 # slot 2
    tap(camera, 'EXE_M')
    assert camera.word(NODE) == QUICK_LIST
    camera.run(300_000_000)
    rows = labels(camera, QUICK_LIST, 2)
    move_in(camera, len(rows), 0)                        # a stock row: IMAGE SIZE
    tap(camera, 'EXE_M')
    assert camera.word(NODE) == QUICK_GRID
    leave_menu(camera)
    wait_for(camera, lambda: 'q2' not in settings(camera).get('xpp_assignments', {}),
             'the cleared assignment stayed in SETTINGS.JSN')


def test_menu_only_rows_are_not_assignable(camera):
    open_quick_editor(camera)
    quick = labels(camera, QUICK_LIST, 2)
    assert 'TEST MENU ONLY' not in quick
    assert {'TEST VALUE', 'ASPECT RATIO', 'SELECT CUSTOM SETTING'} <= set(quick)
    leave_menu(camera)

    open_fn_list(camera)
    fn = labels(camera, FUNC_SET_TABLE, 2)
    assert 'TEST MENU ONLY' not in fn
    assert 'TEST VALUE' in fn
    leave_menu(camera)

    step(camera, 'EXE_M')                                # the I.Q. shooting list
    iq = labels(camera, camera.word(NODE), 1)
    assert 'TEST MENU ONLY' in iq, iq
    leave_menu(camera)
