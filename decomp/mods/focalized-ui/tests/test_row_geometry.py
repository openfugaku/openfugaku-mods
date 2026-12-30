"""Row density and font size vary independently of each other and fixed chrome."""
import importlib
from pathlib import Path

MOD = Path(__file__).resolve().parents[1]


def test_published_coordinates_keep_fractional_row_and_scroll_geometry():
    from tools.focalized_ui.model import AppSnapshot

    page = AppSnapshot(rows_left=90, rows_top=48, rows_width=630, rows_height=432,
                       row_height=57.6, rows_scroll_offset=86.4, focused=4,
                       popup_left=100, popup_width=620, popup_options_top=49,
                       popup_option_pitch=57.6, popup_scroll_offset=115.2)
    assert page.row_center() == (405, 221)
    assert page.row_center(7) == (405, 394)
    assert page.option_center(5) == (565, 251)


def test_menu_state_ignores_scroll_motion_but_reports_keep_it():
    from tools.focalized_ui.model import AppSnapshot
    _snapshot_record = importlib.import_module('decomp.mods.focalized-ui.walkthroughs.hero')._snapshot_record
    _snapshot_state = importlib.import_module('decomp.mods.focalized-ui.walkthroughs.hero')._snapshot_state

    before = AppSnapshot(focused=4, row_height=57.6)
    after = AppSnapshot(focused=4, row_height=57.6, rows_scroll_offset=28.8,
                        rows_indicator_top=79, popup_scroll_offset=57.6)
    assert _snapshot_state(before) == _snapshot_state(after)
    assert _snapshot_record(after)['rows_scroll_offset'] > 28
    after.focused = 5
    assert _snapshot_state(before) != _snapshot_state(after)
