"""The XPP menu guides compare the page with stock's captions and skip disabled rows."""
from types import SimpleNamespace

from tools.focalized_ui.model import AppSnapshot
from . import xpp_menu


def _page(label, focused, count):
    page = AppSnapshot(focused=focused, item_count=count)
    page.focused_label.utf8 = label.encode()
    return page


def test_caption_drops_stock_icon_glyphs():
    assert xpp_menu._caption('AF POINT DISPLAY \uf2db\uf2dc') == 'AF POINT DISPLAY'


def test_shows_the_tab_whose_caption_the_focused_row_has():
    captions = ['SCENE POSITION', 'DRIVE SETTING', None]
    assert xpp_menu._shows(_page('DRIVE SETTING', 1, 3), captions)
    assert not xpp_menu._shows(_page('DRIVE SETTING', 0, 3), captions)
    assert not xpp_menu._shows(_page('DRIVE SETTING', 1, 4), captions)
    # A row stock captions through a mod record matches any label.
    assert xpp_menu._shows(_page('FUJIMOD SET-UP', 2, 3), captions)


def test_first_focus_is_the_first_focusable_row():
    camera = SimpleNamespace(board=None, focalized_ui_menu=SimpleNamespace(observed=lambda board: SimpleNamespace(
        truncated=0, row_count=3, row_status=[0, xpp_menu.ROW_FOCUS, xpp_menu.ROW_FOCUS])))
    assert xpp_menu._first_focus(camera, _page('DRIVE SETTING', 1, 3)) == [False, True, True]
