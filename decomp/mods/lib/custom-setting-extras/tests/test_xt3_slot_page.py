"""The X-T3 native slot page edits CLARITY, and its save and recall carry every mod value by bank.

COLOR CHROME FX BLUE has no row there: its custom setting is saved with the bank as the shooting menu left it."""
import os
from pathlib import Path

import pytest
from decomp.mods.lib.custom_setting_extras.tests.xt3_slots_harness import RECALL, SAVE, build_camera, fnv1a, put, run, slot_image, slot_records

MODS = Path(__file__).resolve().parents[3]
CLARITY_HASH, BLUE_HASH = fnv1a('clarity'), fnv1a('color_chrome_blue')
ENTRY_ITEM_BASE = 0x7f10
NOISE_REDUCTION = 0xd                     # stock key of the slot page
CLARITY_PLUS_3, FX_BLUE_STRONG = 2, 2     # popup row: +5 .. -5 top to bottom; OFF, WEAK, STRONG
C1, C2 = 0, 1
SHOTS = Path(os.environ['CSLOT_SHOTS']) if os.environ.get('CSLOT_SHOTS') else None

pytestmark = pytest.mark.timeout(5400)


@pytest.fixture(scope='module')
def camera():
    return build_camera([MODS / 'clarity', MODS / 'color-chrome'])


def shot(camera, name):
    if SHOTS:
        SHOTS.mkdir(parents=True, exist_ok=True)
        camera.capture().save(str(SHOTS / f'{name}.png'))


def tap(camera, control):
    """One press and its release, then the redraw."""
    camera.press(control, until=False)


def press_until(camera, control, predicate, description, limit=60):
    for _ in range(limit):
        if predicate():
            return
        tap(camera, control)
    assert predicate(), description


def signed(value):
    return value - (1 << 32) if value >> 31 else value


def values(camera):
    return signed(camera.mod_value('clarity_value')), camera.mod_value('color_chrome_blue')


def test_page_rows_edit_save_and_recall(camera):
    clarity_key = ENTRY_ITEM_BASE
    put(camera, 'color_chrome_blue', FX_BLUE_STRONG)

    press_until(camera, 'menu_ok', lambda: camera.menu_open() == 1, 'the menu', limit=4)
    image_rows = camera.menu_table(camera.stock_address('recmenu_image_table'))
    editsave = [i for i, row in enumerate(image_rows) if row['child'] == camera.stock_address('custom_set_save_table')]
    assert len(editsave) == 1
    press_until(camera, 'down', lambda: camera.cursor_row() == editsave[0], 'EDIT/SAVE CUSTOM SETTING row')
    tap(camera, 'menu_ok')
    assert camera.u32(camera.stock_address('menu_node')) == camera.stock_address('custom_set_save_table')
    tap(camera, 'down')                              # CUSTOM 2
    shot(camera, '01-custom-2-list')
    tap(camera, 'menu_ok')
    page = camera.stock_address('custom_save_param_table')
    assert camera.u32(camera.stock_address('menu_node')) == page

    keys = [row['key'] for row in camera.menu_table(page)]
    assert keys.index(clarity_key) == keys.index(NOISE_REDUCTION) + 1
    clarity_row = keys.index(clarity_key)
    shot(camera, '02-page-first-screen')

    # CLARITY: +3
    press_until(camera, 'down', lambda: camera.cursor_row() == clarity_row, 'CLARITY row')
    shot(camera, '03-clarity-row')
    tap(camera, 'menu_ok')
    press_until(camera, 'up', lambda: camera.cursor_row() == CLARITY_PLUS_3, '+3')
    shot(camera, '04-clarity-popup-plus-3')
    tap(camera, 'menu_ok')
    camera.wait_until(lambda: camera.cursor_row() == clarity_row, 'back on the CLARITY row')
    assert signed(camera.mod_value('clarity_value')) == 3
    shot(camera, '05-clarity-plus-3')

    # Leaving the page keeps the live values the rows edited.
    for _ in range(6):
        if camera.menu_open() == 0:
            break
        camera.press('back', until=False)
        camera._run(100_000_000)
    assert camera.menu_open() == 0
    assert values(camera) == (3, FX_BLUE_STRONG)

    # The stock save then writes the live values into C2, as the page's SAVE CURRENT SETTINGS does.
    run(camera, SAVE, C2)

    def stored():
        data = slot_image(camera)
        return data is not None and sorted(r for r in slot_records(data)[C2] if r[0] in (CLARITY_HASH, BLUE_HASH)) \
            == sorted([(CLARITY_HASH, 3), (BLUE_HASH, FX_BLUE_STRONG)])
    camera.wait_until(stored, 'settings with C2')
    records = slot_records(slot_image(camera))
    assert not [r for r in records[C1] if r[0] in (CLARITY_HASH, BLUE_HASH)]       # C1 was not touched
    put(camera, 'clarity_value', 0)
    put(camera, 'color_chrome_blue', 0)

    run(camera, RECALL, C2)
    assert values(camera) == (3, FX_BLUE_STRONG)
    put(camera, 'clarity_value', -2)
    put(camera, 'color_chrome_blue', 1)
    run(camera, SAVE, C1)
    run(camera, RECALL, C2)
    assert values(camera) == (3, FX_BLUE_STRONG)
    run(camera, RECALL, C1)
    assert values(camera) == (-2, 1)
