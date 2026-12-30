"""Native assignment lists draw the setting glyph before its own caption."""

import pytest

from decomp.mods.lib.menu.xpp.tests.xt20_menu import AE_L_PROPERTY, BUTTON_LIST, FN_LIST, FUNC_SET_TABLE, NODE, cursor
from decomp.mods.lib.menu.xpp.tests.test_iq_pages import iq_camera, open_setup, press_once, rows
from decomp.mods.lib.menu.xpp.tests.test_menu_rendering import capture
from decomp.mods.lib.menu.xpp.tests.test_nested_pages import close_menu, select_row
from decomp.mods.lib.menu.xpp.tests.xt20_menu import QUICK_GRID, QUICK_LIST, QUICK_SCREEN_ID
from decomp.mods.lib.menu.xpp.tests.xt20_menu import turn
from decomp.mods.lib.menu.xpp.tests.test_stock_feel_quick import assignment_labels
from decomp.mods.lib.menu.xpp.tests.xt20_camera import AE_L, MOD_FUNCTION_KEY, chooser_table


def button_settings(camera):
    open_setup(camera)
    select_row(camera, camera.word(NODE), 3)
    press_once(camera, 'RIGHT')
    assert camera.word(NODE) == BUTTON_LIST


def fn_rows(camera):
    base = camera.word(FUNC_SET_TABLE + 20)
    labels = {}
    for index, (key, _) in enumerate(rows(camera, FUNC_SET_TABLE)):
        resource = camera.word(base + 48 * index + 8)
        if resource >> 24 == 0xFE:
            address = camera.symbols['xpp_menu_labels'] + (resource & 0xFFF) * 32
        elif 0x10000 <= resource < 0x4000000 and camera.word(resource) in (0x54787058, 0x49787058):
            address = camera.word(resource + 4)
        else:
            continue
        caption = bytes(camera.board.read_physical(address, 32)).split(b'\0', 1)[0].decode()
        labels[caption] = index, key, camera.word(base + 48 * index + 4)
    return labels


def select_assignment(camera, table, row):
    count = len(rows(camera, table))
    for _ in range(count):
        assert camera.word(NODE) == table
        forward = (row - cursor(camera)) % count
        if not forward:
            return
        press_once(camera, 'DOWN' if forward <= count - forward else 'UP')
    assert cursor(camera) == row


def selected_glyph(camera, table, name):
    capture(camera, name)
    y = 60 + 48 * (cursor(camera) % camera.word(table + 4))
    background = camera.pixel(675, y + 24)[0]
    assert background > 120, (name, cursor(camera), y, background)
    glyph = tuple(abs(camera.pixel(x, py)[0] - background) > 45
                  for py in range(y + 8, y + 39) for x in range(119, 162))
    assert sum(glyph) > 75, name
    # The label follows a separately positioned pictogram.
    assert any(abs(camera.pixel(x, y + 23)[0] - background) > 45 for x in range(166, 234))
    return glyph


def check_last_page(camera, name):
    """The title row reads 10/10: 1, 0, the slash, 1, 0."""
    capture(camera, name)
    assert camera.word(camera.symbols['assignment_osd_page']) == 10
    assert sum(camera.pixel(x, y)[0] > 105 for x in range(606, 617) for y in range(15, 45)) > 30, name
    assert sum(camera.pixel(x, y)[0] > 105 for x in range(626, 644) for y in range(15, 45)) > 45, name
    assert sum(camera.pixel(x, y)[0] > 105 for x in range(650, 664) for y in range(20, 50)) > 30, name
    tens = [x for x in range(666, 683) if any(camera.pixel(x, y)[0] > 105 for y in range(20, 50))]
    assert 3 <= len(tens) <= 7, name
    assert sum(camera.pixel(x, y)[0] > 105 for x in range(683, 700) for y in range(20, 50)) > 45, name


@pytest.mark.timeout(900)
@pytest.mark.parametrize('iq_camera', ['native-release'], indirect=True)
def test_fn_assignment_labels_and_glyphs(iq_camera):
    camera = iq_camera
    button_settings(camera)
    select_row(camera, BUTTON_LIST, 1)
    press_once(camera, 'RIGHT')
    assert camera.word(NODE) == FN_LIST
    select_row(camera, FN_LIST, AE_L)
    press_once(camera, 'RIGHT')
    assert camera.word(NODE) == FUNC_SET_TABLE
    choices = fn_rows(camera)
    assert {'HALATION COLOR', 'LIGHT LEAK COLOR',
            'DATE STAMP COLOR', 'DATE STAMP POSITION', 'FILM FRAME STYLE', 'MIST TYPE'} <= choices.keys()
    stock_icon = 0xFF000637  # Native IMAGE SIZE assigned-value record
    assert not {name for name, (_, _, icon) in choices.items() if icon == stock_icon}
    last = len(rows(camera, FUNC_SET_TABLE)) - 1
    select_assignment(camera, FUNC_SET_TABLE, last)
    check_last_page(camera, 'fn-page-10')
    # Stock draws every other button's title from its own object and call site;
    # test_assignment_page.py covers them all, this one natively.
    press_once(camera, 'DISP_B')
    select_row(camera, FN_LIST, 1)
    press_once(camera, 'RIGHT')
    select_assignment(camera, FUNC_SET_TABLE, last)
    check_last_page(camera, 'fn-page-10-second-button')
    press_once(camera, 'DISP_B')
    select_row(camera, FN_LIST, 0)
    press_once(camera, 'RIGHT')
    assert camera.word(NODE) == FUNC_SET_TABLE
    masks = []
    for caption in ('D RANGE', 'COLOR', 'RAW VIEW ASSIST', 'FRAMING GUIDELINE'):
        select_assignment(camera, FUNC_SET_TABLE, choices[caption][0])
        masks.append(selected_glyph(camera, FUNC_SET_TABLE, f'fn-{caption.lower().replace(" ", "-")}'))
    assert len(set(masks)) == len(masks)
    press_once(camera, 'EXE_M')
    assert camera.word(NODE) == FN_LIST
    key = choices['FRAMING GUIDELINE'][1]
    assert camera.word(camera.symbols['xpp_menu_assign_last']) == AE_L_PROPERTY << 16 | key
    entry = MOD_FUNCTION_KEY - key
    assert camera.word(camera.symbols['xpp_menu_fn_owned'] + 4 * entry) & 1 << AE_L
    close_menu(camera)
    press_once(camera, 'AE_L')                  # the choosers' records hold the open one's values
    chooser = chooser_table(camera, entry)
    assert camera.word(NODE) == chooser
    assert len(rows(camera, chooser)) == 7
    resources = camera.word(chooser + 20)
    glyphs = set()
    for index in range(7):
        caption = camera.word(resources + 48 * index + 8)
        assert camera.word(caption) == 0x49787058  # XPP_MENU_ICON_TEXT
        glyph = camera.word(caption + 8)
        assert glyph >> 24 == 0xff
        glyphs.add(glyph)
    assert len(glyphs) == 7
    assert camera.word(camera.symbols['shape_guide']) == 0xFFFFFFFF


@pytest.mark.timeout(900)
@pytest.mark.parametrize('iq_camera', ['native-release'], indirect=True)
def test_quick_assignment_and_framing_value_glyphs(iq_camera):
    camera = iq_camera
    button_settings(camera)
    select_row(camera, BUTTON_LIST, 0)
    press_once(camera, 'RIGHT')
    assert camera.word(NODE) == QUICK_GRID and cursor(camera) == 0
    press_once(camera, 'EXE_M')
    assert camera.word(NODE) == QUICK_LIST
    choices = {caption: (row, key, icon)
               for row, (key, caption, icon) in enumerate(assignment_labels(camera))}
    assert {'HALATION COLOR', 'LIGHT LEAK COLOR',
            'DATE STAMP COLOR', 'DATE STAMP POSITION', 'MIST TYPE'} <= choices.keys()
    assert 'FILM FRAME STYLE' not in choices  # Q exposes the grouped FILM FRAME control.
    fallback = 0xFF00061B  # Native IMAGE SIZE Q resource
    assert {name for name, (_, _, icon) in choices.items() if icon == fallback} == {
        'IMAGE SIZE',
    }
    masks = []
    for caption in ('TONE CURVE', 'DESQUEEZE', 'FRAMING GUIDELINE'):
        select_assignment(camera, QUICK_LIST, choices[caption][0])
        masks.append(selected_glyph(camera, QUICK_LIST, f'q-{caption.lower().replace(" ", "-")}'))
    assert len(set(masks)) == len(masks)
    press_once(camera, 'EXE_M')
    assert camera.word(NODE) == QUICK_GRID
    assert camera.word(camera.symbols['xpp_menu_assign_last']) == 0x161 << 16 | choices['FRAMING GUIDELINE'][1]
    close_menu(camera)
    camera.press('K_Q', hold=9_000_000)
    assert camera.word(NODE + 4) == QUICK_SCREEN_ID and cursor(camera) == 0
    guide = camera.symbols['shape_guide']
    values = []
    for index, expected in enumerate((0xFFFFFFFF, 4, 5, 6, 7, 8, 9)):
        if index:
            turn(camera, 1)
        assert camera.word(guide) == expected
        capture(camera, f'q-framing-option-{index}')
        values.append(tuple(camera.pixel(x, y) for y in range(60, 120) for x in range(35, 133)))
    assert len(set(values)) == len(values)
