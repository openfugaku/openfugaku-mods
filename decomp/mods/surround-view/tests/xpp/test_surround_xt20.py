"""The shared surround-view mod on the X-T20 2.11, on the strict graph board (fixture
`surround_camera`, conftest.py).

Its FM_BootSettings functions (shape-state registration, Q/Fn enrollment through actions.def) run from
lib/xpp-settings' late start; resources/qfn-native's X-T20 object accepts the enrollment.
OUTSIDE FRAME DISPLAY appears in SCREEN SET-UP and at the end of an Fn
button's value list. At 5:4, framing draws two objects for DIM (the side
bands) and four for LINE ONLY (the frame lines).
"""
import pytest

from decomp.mods.lib.menu.xpp.tests.xt20_camera import AE_L, available, chooser_table, MOD_FUNCTION_KEY
from decomp.mods.lib.menu.xpp.tests.xt20_menu import (AE_L_PROPERTY, NODE, SETUP_LIST, SETUP_TAB, cursor, leave_menu, open_func_list, step,
                                                                   stored_func, tap)
from decomp.mods.lib.menu.xpp.tests.test_setup_list import TAB_BAR, go_to, setup_option_table

pytestmark = pytest.mark.skipif(available() is not None, reason='needs xt20-211 and Arm GNU 13.2.Rel1')

FN_STOCK_ROWS = 35
SURROUND = 0                                            # the card's one item with values
SURROUND_FUNCTION = MOD_FUNCTION_KEY - SURROUND                     # its Fn/Q row key
BLACK, SEMI, LINE = 0, 1, 2
RATIO_3_2, RATIO_5_4 = 3 | 2 << 16, 5 | 4 << 16         # image_aspect_ratio_t {width, height}


def word(camera, name):
    return camera.word(camera.symbols[name])


def surround(camera):
    return word(camera, 'shape_surround_view')


def draws(camera):
    """(seen count, objects the last drawer call submitted)."""
    count = word(camera, 'xt20_framing_seen_count')
    return count, camera.word(camera.symbols['xt20_framing_seen'] + 32 * ((count - 1) % 24) + 28)


def set_ratio(camera, ratio):
    camera.board.write_physical(camera.symbols['shape_aspect_ratio'], ratio.to_bytes(4, 'little'))
    camera.run(300_000_000)


def test_enrollment_at_late_start(surround_camera):
    camera = surround_camera
    assert word(camera, 'shape_surround_qfn_status') == 0
    assert word(camera, 'x70_qfn_native_status') == 0
    assert word(camera, 'x70_qfn_native_rows') == 1
    assert word(camera, 'xpp_menu_status') == 0
    assert surround(camera) == BLACK


def menu_label(camera, address):
    tag = camera.word(address)
    if tag >> 24 != 0xfe:
        return ''
    label = camera.symbols['xpp_menu_labels'] + (tag & 0xffffff) * 32
    return bytes(camera.board.read_physical(label, 32)).split(b'\0', 1)[0].decode()


def test_outside_frame_display_in_screen_set_up(surround_camera):
    camera = surround_camera
    try:
        step(camera, 'EXE_M')
        step(camera, 'LEFT')
        go_to(camera, TAB_BAR, SETUP_TAB)
        step(camera, 'RIGHT')
        assert camera.word(NODE) == SETUP_LIST
        go_to(camera, SETUP_LIST, 2)  # stock SCREEN SET-UP row
        step(camera, 'RIGHT')
        screen = camera.word(NODE)
        resources = camera.word(screen + 0x14)
        row = next(index for index in range(camera.word(NODE + 0x10))
                   if menu_label(camera, resources + index * 48 + 8) == 'OUTSIDE FRAME DISPLAY')
        go_to(camera, screen, row)
        camera.run(300_000_000)
        camera.save(camera.root / 'surround-row.png')
        step(camera, 'RIGHT')
        popup = setup_option_table(camera, SURROUND)
        assert camera.word(NODE) == popup
        values = camera.word(popup + 0x14)
        assert [menu_label(camera, values + 48 * index + 4) for index in range(3)] == ['DARK', 'DIM', 'LINE ONLY']
        assert cursor(camera) == BLACK                      # opens on the current value
        tap(camera, 'DOWN')
        assert surround(camera) == SEMI                     # a move applies
        tap(camera, 'EXE_M')
        camera.run(100_000_000)
        assert surround(camera) == SEMI                     # MENU/OK keeps it
    finally:
        leave_menu(camera)


def test_framing_draws_the_semi_transparent_bands(surround_camera):
    camera = surround_camera
    assert surround(camera) == SEMI
    try:
        set_ratio(camera, RATIO_3_2)
        count, submitted = draws(camera)
        assert count and submitted == 0                     # 3:2 fills the picture
        set_ratio(camera, RATIO_5_4)
        later, submitted = draws(camera)
        assert later > count and submitted == 2
        camera.save(camera.root / 'framing-5-4-semi.png')
    finally:
        set_ratio(camera, RATIO_3_2)


def test_fn_assignment_and_chooser(surround_camera):
    """SURROUND VIEW for AE-L; the button then opens its chooser, where DOWN applies LINE."""
    camera = surround_camera
    owned = camera.symbols['xpp_menu_fn_owned']
    camera.board.write_physical(owned, bytes(8))
    stock = stored_func(camera, AE_L)
    try:
        open_func_list(camera)
        rows = camera.word(NODE + 0x10)
        assert rows == FN_STOCK_ROWS + 1
        for _ in range(rows - 1 - cursor(camera)):
            tap(camera, 'DOWN')
        camera.run(300_000_000)
        camera.save(camera.root / 'fn-value-list.png')
        tap(camera, 'EXE_M')
        assert word(camera, 'xpp_menu_assign_last') == AE_L_PROPERTY << 16 | SURROUND_FUNCTION
        leave_menu(camera)
        camera.run(300_000_000)
        assert stored_func(camera, AE_L) == stock           # the stored FUNC6 stays stock
        assert camera.word(owned + 4 * SURROUND) == 1 << (AE_L_PROPERTY - 0x1cc)
        camera.press('AE_L')
        assert camera.word(NODE) == chooser_table(camera, SURROUND)
        assert cursor(camera) == SEMI
        tap(camera, 'DOWN')
        assert surround(camera) == LINE
        tap(camera, 'EXE_M')
        camera.run(300_000_000)
        assert surround(camera) == LINE
        set_ratio(camera, RATIO_5_4)
        _, submitted = draws(camera)
        assert submitted == 4                               # the LINE frame
        camera.save(camera.root / 'framing-5-4-line.png')
    finally:
        set_ratio(camera, RATIO_3_2)
        leave_menu(camera)
        camera.board.write_physical(owned, bytes(8))
