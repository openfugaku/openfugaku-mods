"""The X-T3 native picker saves and recalls added films by bank."""
import os
from pathlib import Path

import pytest
from decomp.mods.lib.custom_setting_extras.tests.xt3_slots_harness import RECALL, build_camera, fnv1a, run, slot_image, slot_records

MODS = Path(__file__).resolve().parents[3]
FILM_HASH = fnv1a('film_simulation')
CLASSIC_NEG = 0x20          # lib/films/xt3-choice FILM_BODY_FIRST: the first added film
VELVIA = 1                  # stock key and stored value
C1, C3 = 0, 2
SHOTS = Path(os.environ['CSLOT_SHOTS']) if os.environ.get('CSLOT_SHOTS') else None

pytestmark = pytest.mark.timeout(5400)


@pytest.fixture(scope='module')
def camera():
    return build_camera([MODS / 'film-sims'])


def shot(camera, name):
    if SHOTS:
        SHOTS.mkdir(parents=True, exist_ok=True)
        camera.capture().save(str(SHOTS / f'{name}.png'))


def tap(camera, control):
    camera.press(control, until=False)


def press_until(camera, control, predicate, description, limit=60):
    for _ in range(limit):
        if predicate():
            return
        tap(camera, control)
    assert predicate(), description


def film_key(camera):
    return camera.mod_value('film_choice_key')


def film_records(camera):
    data = slot_image(camera)
    return None if data is None else slot_records(data)


def leave_menu(camera):
    for _ in range(20):
        if camera.menu_open() == 0:
            break
        camera.press('back', until=False)
        camera._run(300_000_000)
    assert camera.menu_open() == 0, hex(camera.u32(camera.stock_address('menu_node')))


def pick_film(camera, custom, key, shots=''):
    """MENU, EDIT/SAVE CUSTOM SETTING, CUSTOM n (0..6), FILM SIMULATION, the row of `key`, back to shooting."""
    press_until(camera, 'menu_ok', lambda: camera.menu_open() == 1, 'the menu', limit=4)
    image_rows = camera.menu_table(camera.stock_address('recmenu_image_table'))
    editsave = [i for i, row in enumerate(image_rows) if row['child'] == camera.stock_address('custom_set_save_table')]
    assert len(editsave) == 1
    press_until(camera, 'down', lambda: camera.cursor_row() == editsave[0], 'EDIT/SAVE CUSTOM SETTING row')
    tap(camera, 'menu_ok')
    for _ in range(custom):
        tap(camera, 'down')
    if shots:
        shot(camera, f'{shots}-custom-list')
    tap(camera, 'menu_ok')
    page = camera.stock_address('custom_save_param_table')
    assert camera.u32(camera.stock_address('menu_node')) == page

    picker_table = camera.stock_address('csave_fsim_table')
    film_row = [i for i, row in enumerate(camera.menu_table(page)) if row['child'] == picker_table]
    assert len(film_row) == 1
    press_until(camera, 'down', lambda: camera.cursor_row() == film_row[0], 'FILM SIMULATION row')
    tap(camera, 'menu_ok')
    assert camera.u32(camera.stock_address('menu_node')) == picker_table
    keys = [row['key'] for row in camera.menu_table(picker_table)]
    assert keys[:10] == [0, 3, 1, 0xe, 0xd, 0xc, 0xf, 0x10, 7, 5]
    assert len(keys) > 10 and keys[10:] == [CLASSIC_NEG + n for n in range(len(keys) - 10)]
    if shots:
        shot(camera, f'{shots}-film-picker')
    target = keys.index(key)
    press_until(camera, 'down', lambda: camera.cursor_row() == target, f'row of key {key:#x}')
    if shots:
        shot(camera, f'{shots}-film-picker-selected')
    tap(camera, 'menu_ok')
    camera.wait_until(lambda: camera.u32(camera.stock_address('menu_node')) == page, 'back on the slot page')
    camera._run(300_000_000)
    if shots:
        shot(camera, f'{shots}-slot-page')
    # BACK from a changed page asks "CUSTOM n SET OK?" with the cursor on CANCEL; OK is the stock save.
    tap(camera, 'back')
    camera._run(300_000_000)
    if shots:
        shot(camera, f'{shots}-set-ok-dialog')
    tap(camera, 'up')
    tap(camera, 'menu_ok')
    camera._run(300_000_000)
    leave_menu(camera)


def test_added_films_in_the_custom_setting_picker_save_and_recall(camera):
    pick_film(camera, 2, CLASSIC_NEG, '01-c3')
    assert film_key(camera) == CLASSIC_NEG

    def c3_saved():
        records = film_records(camera)
        return records is not None and (FILM_HASH, CLASSIC_NEG) in records[C3]
    camera.wait_until(c3_saved, 'settings with C3')

    # C1 is saved with a stock film: opening its page loads C1 (no added film), VELVIA is picked over it.
    pick_film(camera, 0, VELVIA)
    assert film_key(camera) == 0
    records = film_records(camera)
    assert (FILM_HASH, CLASSIC_NEG) in records[C3]
    camera.wait_until(lambda: (film_records(camera) or {}).get(C1) and
                      (FILM_HASH, 0) in film_records(camera)[C1], 'settings with C1')

    run(camera, RECALL, C3)
    assert film_key(camera) == CLASSIC_NEG
    run(camera, RECALL, C1)
    assert film_key(camera) == 0
