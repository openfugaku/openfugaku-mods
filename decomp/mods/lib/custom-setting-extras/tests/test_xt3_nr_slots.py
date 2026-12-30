"""The X-T3 native picker saves and recalls noise-reduction extras by bank."""
import os
from pathlib import Path

import pytest
from decomp.mods.lib.custom_setting_extras.tests.xt3_slots_harness import RECALL, build_camera, fnv1a, run, slot_image, slot_records

MODS = Path(__file__).resolve().parents[3]
NR_HASH = fnv1a('noise_reduction_extra')
LUMA_OFF, COLOR_LOW = 10, 11    # noise-reduction xp4 extra keys
STOCK_PLUS_4 = 8                # stock key of +4 (keys 8..0, +4 at the top)
C1, C3 = 0, 2
SHOTS = Path(os.environ['CSLOT_SHOTS']) if os.environ.get('CSLOT_SHOTS') else None

pytestmark = pytest.mark.timeout(5400)


@pytest.fixture(scope='module')
def camera():
    return build_camera([MODS / 'noise-reduction'])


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


def nr_key(camera):
    """The live extra key, 0 for none."""
    return camera.mod_value('nr_xp4_value') if camera.mod_value('nr_xp4_enabled') else 0


def nr_records(camera):
    data = slot_image(camera)
    return None if data is None else slot_records(data)


# The stock CUSTOM n SET OK? dialog draws its selected button's row light gray and the other one black,
# OK above CANCEL; x 300 is the rows' background, clear of their labels (720 x 480 LCD frame).
DIALOG_OK, DIALOG_CANCEL = (300, 340), (300, 381)


def dialog_ok_selected(camera):
    frame = camera.capture()
    pixels = frame.pixels()     # RGB rows

    def rgb(x, y):
        at = 3 * (y * frame.width + x)
        return pixels[at:at + 3]
    return min(rgb(*DIALOG_OK)) >= 128 and max(rgb(*DIALOG_CANCEL)) < 64


def select_dialog_ok(camera, stable=600_000_000):
    """Move the SET OK? dialog's cursor from CANCEL to OK. A press can move it again after its first
    redraw, so OK counts once it is still selected `stable` instructions later."""
    for _ in range(8):
        if dialog_ok_selected(camera):
            camera._run(stable)
            if dialog_ok_selected(camera):
                return
        tap(camera, 'up')
    raise AssertionError('OK never stayed selected in the SET OK? dialog')


def leave_menu(camera):
    for _ in range(20):
        if camera.menu_open() == 0:
            break
        camera.press('back', until=False)
        camera._run(300_000_000)
    assert camera.menu_open() == 0, hex(camera.u32(camera.stock_address('menu_node')))


def pick_nr(camera, custom, key, shots=''):
    """MENU, EDIT/SAVE CUSTOM SETTING, CUSTOM n (0..6), NOISE REDUCTION, the row of `key`, back to shooting."""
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

    picker_table = camera.stock_address('csave_nr_table')
    nr_row = [i for i, row in enumerate(camera.menu_table(page)) if row['child'] == picker_table]
    assert len(nr_row) == 1
    press_until(camera, 'down', lambda: camera.cursor_row() == nr_row[0], 'NOISE REDUCTION row')
    tap(camera, 'menu_ok')
    assert camera.u32(camera.stock_address('menu_node')) == picker_table
    keys = [row['key'] for row in camera.menu_table(picker_table)]
    assert keys == [8, 7, 6, 5, 4, 3, 2, 1, 0, LUMA_OFF, COLOR_LOW]
    if shots:
        shot(camera, f'{shots}-nr-picker')
    target = keys.index(key)
    press_until(camera, 'down', lambda: camera.cursor_row() == target, f'row of key {key:#x}')
    if shots:
        shot(camera, f'{shots}-nr-picker-selected')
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
    # An OK pressed while the dialog shows CANCEL selected answers CANCEL, and stock never saves.
    select_dialog_ok(camera)
    tap(camera, 'menu_ok')
    camera._run(300_000_000)
    leave_menu(camera)


def test_extra_noise_reduction_rows_in_the_custom_setting_picker_save_and_recall(camera):
    pick_nr(camera, 2, COLOR_LOW, '01-c3')
    assert nr_key(camera) == COLOR_LOW

    def c3_saved():
        records = nr_records(camera)
        return records is not None and (NR_HASH, COLOR_LOW) in records[C3]
    camera.wait_until(c3_saved, 'settings with C3')

    # C1 is saved with LUMA NR OFF; C3 keeps its own.
    pick_nr(camera, 0, LUMA_OFF)
    assert nr_key(camera) == LUMA_OFF
    camera.wait_until(lambda: (nr_records(camera) or {}).get(C1) and (NR_HASH, LUMA_OFF) in nr_records(camera)[C1], 'settings with C1')
    assert (NR_HASH, COLOR_LOW) in nr_records(camera)[C3]

    run(camera, RECALL, C3)
    assert nr_key(camera) == COLOR_LOW
    run(camera, RECALL, C1)
    assert nr_key(camera) == LUMA_OFF

    # A stock level over the extra clears it for that slot.
    pick_nr(camera, 0, STOCK_PLUS_4)
    assert nr_key(camera) == 0
    run(camera, RECALL, C3)
    assert nr_key(camera) == COLOR_LOW
    run(camera, RECALL, C1)
    assert nr_key(camera) == 0
