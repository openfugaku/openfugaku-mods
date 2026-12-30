"""Stock X-T20 Q keys, assignment artwork, and native two-dial tone editing."""

from PIL import Image
import pytest

from decomp.mods.lib.menu.xpp.tests.xt20_menu import BUTTON_LIST, NODE, cursor
from decomp.mods.lib.menu.xpp.tests.test_iq_pages import iq_camera, label_text, open_setup, press_once, rows
from decomp.mods.lib.menu.xpp.tests.test_nested_pages import select_row
from decomp.mods.lib.menu.xpp.tests.xt20_menu import QUICK_GRID, QUICK_LIST
from decomp.mods.lib.menu.xpp.tests.xt20_menu import turn

TONE_SLOT = 8
EMPTY_SLOT = 9
CHOICE_TONE = 8
CHOICE_SHADOW = 9
CHOICE_NONE = 35
SELECTABLE_TONE = 0x1D
SELECTABLE_SHADOW = 0x1E
SELECTABLE_NONE = 0x66
TONE_RECT = (23, 252, 159, 324)
EMPTY_RECT = (202, 252, 339, 324)


def quick_frame(camera, name):
    path = camera.root / f'{name}.png'
    camera.save(path)
    with Image.open(path) as picture:
        return picture.copy()


def quick_editor(camera, slot):
    open_setup(camera)
    select_row(camera, camera.word(NODE), 3)
    press_once(camera, 'RIGHT')
    assert camera.word(NODE) == BUTTON_LIST
    select_row(camera, BUTTON_LIST, 0)
    press_once(camera, 'RIGHT')
    assert camera.word(NODE) == QUICK_GRID
    camera.run(300_000_000)
    empty = quick_frame(camera, 'quick-editor-start').crop(EMPTY_RECT)
    # Slot 10's native tile has a vertical gradient. Every row through the
    # icon viewport must match the background at its left edge.
    for y in range(12, 60):
        assert set(empty.crop((22, y, 114, y + 1)).get_flattened_data()) == {empty.getpixel((12, y))}
    for _ in range(8):
        current = cursor(camera)
        if current == slot:
            break
        row, col = divmod(current, 4)
        to_row, to_col = divmod(slot, 4)
        key = 'UP' if row > to_row else 'DOWN' if row < to_row else 'LEFT' if col > to_col else 'RIGHT'
        camera.press(key, hold=9_000_000)
    assert cursor(camera) == slot
    press_once(camera, 'EXE_M')
    assert camera.word(NODE) == QUICK_LIST


def assignment_labels(camera):
    resources = camera.word(QUICK_LIST + 20)
    catalog = camera.word(0x2924FB8)
    result = []
    for i, (key, _) in enumerate(rows(camera, QUICK_LIST)):
        word = camera.word(resources + i * 48 + 8)
        value = label_text(camera, word)
        if not value and 0 < word < 0xBE7:
            pointer = camera.word(catalog + 8 * word + 4)
            if pointer and camera.word(pointer):
                address = camera.word(pointer)
                value = bytes(camera.board.read_physical(address, 128)).decode(
                    'utf-16-le', errors='replace').split('\0')[0]
        if not value and 0 < word < 0x4000000 and camera.word(word) == 0x54787058:
            value = bytes(camera.board.read_physical(camera.word(word + 4), 64)).split(b'\0')[0].decode()
        while value and '\ue000' <= value[0] <= '\uf8ff':
            value = value[1:]
        result.append((key, value, camera.word(resources + i * 48 + 16)))
    return result


@pytest.mark.timeout(900)
@pytest.mark.parametrize('iq_camera', ['release'], indirect=True)
def test_native_quick_layout_and_assignments(iq_camera):
    camera = iq_camera
    stock_and_mod_tiles = dict(rows(camera, camera.symbols['quick_selectable_table']))
    assert stock_and_mod_tiles[SELECTABLE_SHADOW] == stock_and_mod_tiles[SELECTABLE_NONE]
    assert stock_and_mod_tiles[SELECTABLE_TONE] != stock_and_mod_tiles[SELECTABLE_NONE]

    camera.press('K_Q', hold=9_000_000)
    assert camera.word(NODE + 4) == 2
    unselected = quick_frame(camera, 'quick-menu').crop(TONE_RECT)
    for _ in range(2):
        camera.press('DOWN', hold=9_000_000)
    assert cursor(camera) == TONE_SLOT
    selected = quick_frame(camera, 'tone-curve').crop(TONE_RECT)
    visible_ink = (15, 6, 120, 66)
    assert max(pixel[0] for pixel in unselected.crop(visible_ink).get_flattened_data()) >= 190
    assert min(pixel[0] for pixel in selected.crop(visible_ink).get_flattened_data()) <= 50
    original = selected.tobytes()
    tone = camera.symbols['tone_steps']
    assert [camera.word(tone + off) for off in (0, 4)] == [0, 0]
    for dial, index in [('front', 0), ('rear', 1)]:
        for delta, direction in [(1, 'plus'), (-1, 'minus')]:
            if dial == 'front':
                turn(camera, delta)
            else:
                camera.board.native.encoder_cycles('controls-encoder-rear', delta)
                camera.run(200_000_000)
            expected = [0, 0]
            if delta > 0:
                expected[index] = 0x501  # +0.5, stock key 4 retained
            assert [camera.word(tone + off) for off in (0, 4)] == expected
            pixels = quick_frame(camera, f'tone-{dial}-{direction}').crop(TONE_RECT).tobytes()
            assert (pixels != original) == (delta > 0)
    camera.press('RIGHT', hold=9_000_000)
    assert cursor(camera) == EMPTY_SLOT
    empty = quick_frame(camera, 'none-selected').crop(EMPTY_RECT)
    assert len(set(empty.crop((15, 36, 120, 37)).get_flattened_data())) == 1
    press_once(camera, 'EXE_M')

    quick_editor(camera, EMPTY_SLOT)
    choices = assignment_labels(camera)
    assert choices[cursor(camera)][:2] == (CHOICE_NONE, 'NONE')
    assert CHOICE_SHADOW not in {key for key, _, _ in choices}
    assert next(label for key, label, _ in choices if key == CHOICE_TONE) == 'TONE CURVE'
    mod_icons = {label: icon for _, label, icon in choices}
    wanted = {
        'ASPECT RATIO', 'COLOR CHROME EFFECT', 'COLOR CHROME FX BLUE', 'CLARITY',
        'TONE CURVE', 'D RANGE PRIORITY', 'FILM EFFECT', 'HALATION', 'MIST FILTER',
        'LIGHT LEAK', 'FILM FRAME', 'DATE STAMP', 'ROLL', 'MF SNAP FOCUS',
        'DESQUEEZE', 'LOAD RECIPE', 'OUTSIDE FRAME DISPLAY', 'FRAMING GUIDELINE',
    }
    assert wanted <= mod_icons.keys(), wanted - mod_icons.keys()
    assert all(mod_icons[label] >> 24 == 0xFF for label in wanted)
    quick_frame(camera, 'none-assignment')
    film_effect_row = next(i for i, (_, label, _) in enumerate(choices) if label == 'FILM EFFECT')
    select_row(camera, QUICK_LIST, film_effect_row)
    camera.run(300_000_000)
    quick_frame(camera, 'film-effect-assignment')
    press_once(camera, 'EXE_M')
    assert camera.word(NODE) == QUICK_GRID
    assert camera.word(camera.symbols['xpp_menu_assign_last']) == (0x161 + EMPTY_SLOT) << 16 | choices[film_effect_row][0]
    camera.run(300_000_000)
    assigned = quick_frame(camera, 'quick-editor-assigned').crop(EMPTY_RECT)
    assert len(set(assigned.crop((15, 36, 120, 37)).get_flattened_data())) > 1
