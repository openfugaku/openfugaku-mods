"""X-S10 3.11: the Q button runs the function FUNCTION (Fn) SETTING gives it.

Focalized UI opens its own Q screen for a press of Q while the button's function is QUICK MENU, stock's default. With
any other function there the press, the hold and the release are stock's, and a button that was given a mod's row runs
that row (Focalized_xt3QKeyIsQuickMenu, xt3_q_button.h).

What stock does was read on stock's own code path, with the Focal page's keys switched off in the emulator
(2026-12-25): the function chosen in the list is the byte `Q_FUNCTION`, and each press of Q with LARGE INDICATORS MODE
there switched the byte `LARGE_LCD` and drew the shooting screen in the other size. So the guides check those two bytes
and the shooting screen's picture, not only the row of the Focal page.

- `stock_function`: QUICK MENU, then LARGE INDICATORS MODE, pressed and held, then NONE, then QUICK MENU again.
- `mod_action`: RAW VIEW ASSIST, on and off twice with the live colour registers, then QUICK MENU again."""
from importlib import import_module
from io import BytesIO

import numpy as np
from PIL import Image

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xs10_311 import focal_nav as nav
from emulator.viewer.xt3_511 import focal_fn_rows as fn

handoff = import_module('decomp.mods.focalized-ui.xs10.walkthroughs._handoff')
fn_list = import_module('decomp.mods.focalized-ui.xs10.walkthroughs.fn_rows')
raw_view = import_module('decomp.mods.raw-view.walkthroughs.bodies.xs10_raw_view')

PAGE_QUICK_OPEN = 2                       # xt3_root.c XT3_PAGE_Q
Q = 3                                     # the Q button's row key in FUNCTION (Fn) SETTING
Q_FUNCTION = fn_list.BANK + fn_list.FN_BUTTONS[Q][1]
# Stock's codes for the functions, which its dispatch 0x0207b6e8 switches on.
QUICK_MENU, LARGE_INDICATORS, NONE = ('QUICK MENU', 0x5e), ('LARGE INDICATORS MODE', 0x50), ('NONE', 0x42)
LARGE_LCD = fn_list.BANK + 0x385          # UI_SETP_INF_EXPANSION_LCD (0x371); case 0x0207cce0 writes its opposite
HOLD = 3.0                                # seconds: twice what opens EDIT/SAVE QUICK MENU from the Q screen
UP, DOWN = -1, 1


def _byte(camera, address):
    return camera.read(address, 1)[0]


def _screen(camera):
    return np.asarray(Image.open(BytesIO(camera.capture().png())).convert('RGB')).astype(int)


def _changed(before, after):
    return int((abs(before - after).max(axis=2) > 32).sum())


def _nothing_open(camera, what):
    assert not nav.state(camera).open_page, f'{what}: Focal page {nav.state(camera).open_page} is open'
    assert not camera.menu_open(), f"{what}: stock's menu is open"


def _give(camera, guide, label, step, code=None):
    """Give Q the function `label`, looking through the list from the one it has, upwards or downwards. `code` is what
    stock then stores for the button; None: stock's code stays, as for a mod's row."""
    before = _byte(camera, Q_FUNCTION)
    fn_list._open(camera, 'BUTTON/DIAL SETTING', 'FUNCTION (Fn) SETTING')
    nav.goto_index(camera, fn.row_keys(camera, fn_list._fn(camera)).index(Q))
    row, _ = nav.focused(camera)
    assert row == 'Q', row
    nav.open_picker(camera, row)
    index = nav.state(camera).choice
    while nav.choice_label(camera) != label:
        index += step
        assert 0 <= index < nav.state(camera).choices, f'{label} is not in the list from here'
        nav.move_choice(camera, index)
    with guide.step(f'Choose {row} > {label}'):
        nav.apply_choice(camera, index)
        nav.wait_row_shows(camera, row, label)
        stored = _byte(camera, Q_FUNCTION)
        assert stored == (before if code is None else code), (label, hex(stored))
    fn_list._close(camera)
    assert camera.focal_health().error == 0


def _q_screen(camera, guide):
    """Q opens the Focal Q screen and closes it; MENU/OK opens the Focal menu."""
    with guide.step("Press Q: the Q screen opens"):
        camera.press('quick', until=lambda: nav.state(camera).open_page == PAGE_QUICK_OPEN, description='Q to open')
        assert not camera.menu_open(), "stock's menu is open"
    with guide.step('Press Q again: the Q screen closes'):
        camera.press('quick', until=lambda: not nav.state(camera).open_page, description='Q to close')
    with guide.step('MENU/OK opens the menu'):
        nav.open_page(camera)
    nav.close_page(camera)


@walkthrough('Give the Q button another function on the X-S10', role='test')
def stock_function(camera, guide):
    camera.set_mode_dial('M')
    assert _byte(camera, Q_FUNCTION) == QUICK_MENU[1], hex(_byte(camera, Q_FUNCTION))
    _q_screen(camera, guide)
    _give(camera, guide, LARGE_INDICATORS[0], UP, LARGE_INDICATORS[1])
    start, shown = _byte(camera, LARGE_LCD), _screen(camera)
    other = start ^ 1
    for value in (other, start, other):
        with guide.step(f'Press Q: the indicators change size ({"other size" if value == other else "as before"})'):
            camera.press('quick', until=lambda: _byte(camera, LARGE_LCD) == value, description='Q to switch the size')
            _nothing_open(camera, 'Q')
            changed = _changed(shown, _screen(camera))
            assert changed > 10_000 if value == other else not changed, (value, changed)
    with guide.step('Hold Q: the indicators change size once, and no editor opens'):
        since = camera.board.virtual_ticks
        camera.hold_until('quick', lambda: handoff.seconds(camera, since) > HOLD, description='the hold')
        assert _byte(camera, LARGE_LCD) == start, _byte(camera, LARGE_LCD)
        _nothing_open(camera, 'Q held')
        assert not _changed(shown, _screen(camera))
    with guide.step('MENU/OK opens the menu'):
        nav.open_page(camera)
    nav.close_page(camera)

    _give(camera, guide, NONE[0], DOWN, NONE[1])
    bank = fn_list._bank(camera)
    with guide.step('Press Q with NONE: nothing happens'):
        camera.press('quick', until=False)
        assert not raw_view._until(camera, lambda: nav.state(camera).open_page or camera.menu_open(), 1)
        assert not fn_list._changed(bank, fn_list._bank(camera)), fn_list._changed(bank, fn_list._bank(camera))
        assert not _changed(shown, _screen(camera))

    _give(camera, guide, QUICK_MENU[0], UP, QUICK_MENU[1])
    _q_screen(camera, guide)
    assert camera.focal_health().error == 0


@walkthrough('Give the Q button RAW VIEW ASSIST on the X-S10', role='test')
def mod_action(camera, guide):
    camera.set_mode_dial(raw_view.STILL)
    _give(camera, guide, raw_view.ROW, UP)
    ON, OFF = raw_view.ON, raw_view.OFF
    raw_view._presses(camera, guide, lambda: camera.press('quick', until=False), 'the Q button', (ON, OFF, ON, OFF))
    _nothing_open(camera, 'Q')
    _give(camera, guide, QUICK_MENU[0], DOWN, QUICK_MENU[1])
    _q_screen(camera, guide)
    assert raw_view._enabled(camera) == OFF
    assert camera.focal_health().error == 0
