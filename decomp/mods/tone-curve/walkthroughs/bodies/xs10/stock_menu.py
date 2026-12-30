"""X-S10 3.11: TONE CURVE on the stock menu, both axes through every half step with the keypad.

The X-S10 has one combined stock TONE CURVE row (I.Q. key 0x2f, RECMENU_TONE_TBL) whose two settings (HIGHLIGHT
0x471, SHADOW 0x473) keep half steps +4 .. -2 as keys 0..12 (tone_curve_xpp.h XPP_TONE_CURVE_HALF_KEYS). The board
boots with the mode dial at AUTO, where stock disables the I.Q. tone rows, so the guides turn it to M first. The mod
hides that row and puts its own TONE CURVE row (lib/menu/xpp, tone_curve_item) in its place; MENU/OK opens the
two-row popup (HIGHLIGHT, SHADOW): UP/DOWN pick the axis, LEFT/RIGHT (the focus lever, XPP_MENU_STICK_*) change it by 0.5, each change goes to stock
through setp_apply_row on the `ui` task, MENU/OK keeps and DISP/BACK restores.

The guides read the mod's state (`tone_curve`, tone_curve_xpp.h) only: after each press the changed value has been
applied (published) to stock. Whether stock holds a kept value is read back from stock when the popup opens again:
activate() reads each axis through setp_effective_get, so `initial` is stock's value.
"""
import struct

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xs10_311.stock_paths import open_table_holding
from emulator.viewer.xt4_212.stock_menu import StockMenu

ITEM = 'tone_curve_item'
STOCK_ROW = 0x2f            # the stock TONE CURVE row the mod hides (XPP_TONE_CURVE_ROW_HIGHLIGHT)
AXES = ('HIGHLIGHT', 'SHADOW')
LOWEST, HIGHEST = -4, 8     # half units: -2 .. +4
UI_IDLE_TIMER = 0x01c1b080  # target XPP_MENU_UI_IDLE_TIMER: the word stock keeps UI timer 3's handle in (0: not running)
# struct tone_curve_xpp: open, selected, labelled, started, value[2], initial[2], published[2], shown[2], locked[2].
STATE = struct.Struct('<14i')


def _state(camera):
    fields = STATE.unpack(camera.read(camera.mod_address('tone_curve'), STATE.size))
    return dict(open=fields[0], selected=fields[1], value=fields[4:6], initial=fields[6:8], published=fields[8:10],
                locked=fields[12:14])


def _text(half):
    return '0' if half == 0 else f'{"+" if half > 0 else "-"}{abs(half) // 2}{".5" if half % 2 else ""}'


def _open(camera, guide, menu):
    """Open the menu on the TONE CURVE row and its popup; returns (page, state at opening)."""
    if camera.control_position('mode_dial') != 'M':
        # The board boots at AUTO, where stock disables the I.Q. tone rows (and so TONE CURVE).
        with guide.step('Turn the mode dial to M'):
            camera.set_mode_dial('M')
    menu.open()
    with guide.step('Choose I.Q. > TONE CURVE'):
        page = open_table_holding(camera, menu, ITEM)
        assert STOCK_ROW not in menu.keys(), 'the stock TONE CURVE row is hidden'
        menu.highlight(ITEM)
        menu.enter(ITEM)
        camera.wait_until(lambda: _state(camera)['open'], 'the TONE CURVE popup to open', seconds=5)
    return page, _state(camera)


def _select(camera, menu, axis):
    menu.highlight_choice(axis)
    camera.wait_until(lambda: _state(camera)['selected'] == axis, f'{AXES[axis]} to be selected', seconds=5)


def _step(camera, guide, menu, axis, direction):
    """One LEFT or RIGHT on the selected axis; returns the value stock was given."""
    before = _state(camera)['value'][axis]
    expected = max(LOWEST, min(HIGHEST, before + (1 if direction == 'right' else -1)))
    with guide.step(f'{AXES[axis]} {_text(expected)}'):
        def applied():
            state = _state(camera)
            return state['value'][axis] == expected and state['published'][axis] == expected
        if expected == before:
            # At an end the press changes nothing: let it reach the mod, then check that it did not move.
            menu._press(direction, lambda: True, f'{direction.upper()} at the end of {AXES[axis]}')
            camera.settle(camera._execution['page_quiet_instructions'])
            assert applied(), _state(camera)
        else:
            menu._press(direction, applied, f'{AXES[axis]} to reach {_text(expected)}')
    return expected


def _visit(camera, guide, menu, axis, target, other, past_end):
    """Open the popup, step one axis to `target` (and one press more at an end, which must not move it), keep it with
    MENU/OK, then check, as that commit's postcondition, that stock holds it and the other axis when the popup opens
    again."""
    page, opened = _open(camera, guide, menu)
    _select(camera, menu, axis)
    value = opened['value'][axis]
    direction = 'right' if target > value else 'left'
    while value != target:
        value = _step(camera, guide, menu, axis, direction)
    if past_end:
        _step(camera, guide, menu, axis, direction)
    with guide.step(f'Keep {AXES[axis]} {_text(target)}'):
        menu.choose(page)
        camera.wait_until(lambda: not _state(camera)['open'], 'the popup to close', seconds=5)
    menu.close()

    def verify(camera, guide):
        page, reopened = _open(camera, guide, menu)
        with guide.step(f'Stock holds {AXES[axis]} {_text(target)}'):
            assert reopened['initial'][axis] == target, reopened
            assert reopened['initial'][1 - axis] == other, reopened
        menu.back(page)
        menu.close()
    # MENU/OK on the popup's HIGHLIGHT or SHADOW row is the item's native commit of that choice (option = axis).
    camera.verify_option(ITEM, axis, verify)


def _sweep_and_keep(camera, guide, axis, keep):
    """Every value of one axis: up to +4 and kept, down to -2 and kept, then `keep`, one short popup visit each."""
    menu = StockMenu(camera)
    page, opened = _open(camera, guide, menu)
    other = opened['initial'][1 - axis]
    menu.back(page)
    menu.close()
    _visit(camera, guide, menu, axis, HIGHEST, other, True)
    _visit(camera, guide, menu, axis, LOWEST, other, True)
    _visit(camera, guide, menu, axis, keep, other, False)


@walkthrough('Set TONE CURVE HIGHLIGHT through every half step on the X-S10', role='test')
def highlight_steps(camera, guide):
    _sweep_and_keep(camera, guide, 0, 3)


@walkthrough('Set TONE CURVE SHADOW through every half step on the X-S10', role='test')
def shadow_steps(camera, guide):
    _sweep_and_keep(camera, guide, 1, -3)


@walkthrough('DISP/BACK restores TONE CURVE on the X-S10', role='test')
def back_restores(camera, guide):
    menu = StockMenu(camera)
    page, opened = _open(camera, guide, menu)
    _select(camera, menu, 0)
    _step(camera, guide, menu, 0, 'right')
    _select(camera, menu, 1)
    _step(camera, guide, menu, 1, 'left')
    with guide.step('DISP/BACK restores both values'):
        menu.back(page)
        camera.wait_until(lambda: _state(camera)['published'] == opened['initial'], 'the opening values restored',
                          seconds=5)
    menu.close()
    _, reopened = _open(camera, guide, menu)
    with guide.step('Stock holds the opening values'):
        assert reopened['initial'] == opened['initial'], (opened, reopened)
    menu.back(page)
    menu.close()


def _word(camera, address):
    return struct.unpack('<I', camera.read(address, 4))[0]


@walkthrough('Keys the TONE CURVE popup keeps restart AUTO POWER OFF on the X-S10', role='test')
def popup_keeps_power(camera, guide):
    """lib/menu's key filter takes the popup's presses before stock's dispatch, which restarts stock's inactivity
    timer (UI timer 3, AUTO POWER OFF) at every key. Without lib/menu's restart (post.c, kept_activity) the camera
    powered off that long after the popup opened, however many keys it took. Each kept key must recreate the running
    timer: its handle changes and lib/menu counts the restart."""
    menu = StockMenu(camera)
    page, _ = _open(camera, guide, menu)
    _select(camera, menu, 0)
    restarts = camera.mod_address('xpp_menu_idle_restarts')
    with guide.step('AUTO POWER OFF runs while the popup is open'):
        assert _word(camera, UI_IDLE_TIMER), 'stock runs its inactivity timer'
    for direction in ('right', 'left'):
        handle, count = _word(camera, UI_IDLE_TIMER), _word(camera, restarts)
        _step(camera, guide, menu, 0, direction)
        with guide.step(f'{direction.upper()} restarted AUTO POWER OFF'):
            camera.wait_until(lambda: _word(camera, restarts) > count and _word(camera, UI_IDLE_TIMER) not in (0, handle),
                              'the kept key to restart the inactivity timer', seconds=5)
    menu.back(page)
    menu.close()
