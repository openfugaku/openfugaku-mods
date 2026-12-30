"""lib/shape-state and the framing over live view on the X-T20 2.11 (shape_test/; fixture `shape_camera`,
conftest.py), on the strict graph board.

The test mod's FM_BootSettings enrollment runs once from lib/xpp-settings' late start. An added
ratio (5:4) in shape_aspect_ratio passes shape_aspect_ratio_current()'s stock checks (the
INPUT block's eAspect byte through lib/xpp-stock-settings, the located
ui_setting_value_passes_primary_flags), so the rear-screen guide drawer draws the BLACK
surround of lib/framing's X-T20 object: two bands, left and right (5:4 is narrower than the
3:2 picture, so the bands above and below are empty and not submitted); at 3:2 it draws none. SURROUND
VIEW, a row of shape-state's SHAPE & ASPECT page, is an I.Q. row after the 18 stock rows
(the page is flat there); its popup opens on BLACK, a move applies SEMI-TRANSPARENT and
MENU/OK keeps it.
"""
import pytest

from decomp.mods.lib.menu.xpp.tests.xt20_camera import available
from decomp.mods.lib.menu.xpp.tests.xt20_menu import NODE, cursor, leave_menu, step, tap
from decomp.mods.lib.menu.xpp.tests.test_setup_list import TAB_BAR, go_to, setup_option_table

pytestmark = pytest.mark.skipif(available() is not None, reason='needs xt20-211 and Arm GNU 13.2.Rel1')

IMAGE_TAB, IMAGE_LIST, IMAGE_ROWS = 0, 0xea38e4, 18     # RECMENU_IMAGE_TBL and its stock rows
SURROUND_ENTRY = 0                                      # no XPP_MENU_ENTRY; the one item
BLACK, SEMI = 0, 1
RATIO_3_2, RATIO_5_4 = 3 | 2 << 16, 5 | 4 << 16         # image_aspect_ratio_t {width, height}


def word(camera, name):
    return camera.word(camera.symbols[name])


def draws(camera):
    """(seen count, objects the last drawer call submitted)."""
    count = word(camera, 'xt20_framing_seen_count')
    last = (count - 1) % 24
    return count, camera.word(camera.symbols['xt20_framing_seen'] + 32 * last + 28)


def test_x70_init_ran_once_at_late_start(shape_camera):
    assert word(shape_camera, 'shape_test_enrolled') == 1
    assert word(shape_camera, 'xpp_menu_status') == 0


def test_framing_for_an_added_ratio(shape_camera):
    camera = shape_camera
    ratio = camera.symbols['shape_aspect_ratio']
    assert word(camera, 'shape_surround_view') == BLACK
    camera.run(300_000_000)
    count, submitted = draws(camera)
    assert count and submitted == 0                         # 3:2 fills the picture
    try:
        camera.board.write_physical(ratio, RATIO_5_4.to_bytes(4, 'little'))
        camera.run(300_000_000)
        later, submitted = draws(camera)
        assert later > count and submitted == 2             # BLACK bands left and right of 5:4
        camera.save(camera.root / 'framing-5-4.png')
    finally:
        camera.board.write_physical(ratio, RATIO_3_2.to_bytes(4, 'little'))


def test_surround_view_row_on_the_image_quality_page(shape_camera):
    camera = shape_camera
    try:
        step(camera, 'EXE_M')
        step(camera, 'LEFT')
        go_to(camera, TAB_BAR, IMAGE_TAB)
        step(camera, 'RIGHT')
        assert camera.word(NODE) == IMAGE_LIST
        assert camera.word(NODE + 0x10) == IMAGE_ROWS + 1   # the flat page's one row, no page row
        go_to(camera, IMAGE_LIST, IMAGE_ROWS)
        camera.run(300_000_000)
        camera.save(camera.root / 'surround-row.png')
        step(camera, 'RIGHT')
        assert camera.word(NODE) == setup_option_table(camera, SURROUND_ENTRY)
        assert cursor(camera) == BLACK                      # opens on the current value
        tap(camera, 'DOWN')
        assert word(camera, 'shape_surround_view') == SEMI  # a move applies
        tap(camera, 'EXE_M')
        camera.run(100_000_000)
        assert word(camera, 'shape_surround_view') == SEMI  # MENU/OK keeps it
    finally:
        leave_menu(camera)
