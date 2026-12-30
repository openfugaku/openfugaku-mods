"""The DRIVE row icon guide opens the DRIVE screen its build has.

Focalized UI's DRIVE picker is no stock menu: its page has no stock node, so
reading stock's DRIVE table through it read address 0."""
from contextlib import nullcontext
from importlib import import_module
from types import SimpleNamespace

import pytest

from tools.walkthroughs import drive

row_icons = import_module('decomp.mods.focalized-ui.walkthroughs.row_icons')

KEYS = [0, 1, 32 << 16 | 3, 7, 8, 13, 15 << 16, 15 << 16 | 1, 15 << 16 | 2]


def test_the_picker_gives_one_key_per_mode_and_multiple_exposure():
    assert row_icons._picker_modes(KEYS) == {
        'DRIVE 0': 0, 'DRIVE 1': 1, 'DRIVE 32': 32 << 16 | 3, 'DRIVE 7': 7, 'DRIVE 8': 8,
        'DRIVE 13': 13, 'DRIVE 15': 15 << 16, 'DRIVE 15/1': 15 << 16 | 1}


def test_a_picker_without_multiple_exposure_is_refused():
    with pytest.raises(AssertionError, match='MULTIPLE EXPOSURE'):
        row_icons._picker_modes([0, 1, 7, 8])


@pytest.mark.parametrize('picker', (True, False))
def test_the_guide_selects_through_the_screen_the_build_opens(monkeypatch, picker):
    chosen = []
    used, other = ('focal', 'stock') if picker else ('stock', 'focal')
    monkeypatch.setattr(drive, 'focal_drive_picker', lambda camera: picker)
    monkeypatch.setattr(row_icons, f'_{used}_drive_modes', lambda camera: {'DRIVE 7': 7, 'DRIVE 8': 8})
    monkeypatch.setattr(row_icons, f'_select_{used}_drive',
                        lambda camera, guide, name, choice: chosen.append((name, choice)))
    for name in (f'_{other}_drive_modes', f'_select_{other}_drive'):
        monkeypatch.setattr(row_icons, name, lambda *args: pytest.fail('the wrong DRIVE screen'))

    def check(camera, guide, targets, state, shown):
        shown.update(('AE BKT SETTING', 'FILM SIMULATION BKT'))
        return {}
    monkeypatch.setattr(row_icons, '_check', check)
    guide = SimpleNamespace(step=lambda title: nullcontext(), report={})
    row_icons.drive_rows(SimpleNamespace(symbols={}), guide)
    assert chosen == [('DRIVE 7', 7), ('DRIVE 8', 8)]
