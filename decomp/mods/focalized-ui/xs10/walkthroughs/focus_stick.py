"""X-S10 3.11: the focus stick pushed diagonally on a Focal page does nothing.

The stick has a key number of its own for each diagonal (8DIR_R_U, 8DIR_R_D, 8DIR_L_D, 8DIR_L_U in
fujimod/catalog/firmware/xs10/3.11/control-ids.generated.json). No Focal page has a use for them, and the page used to
leave keys it does not know to stock. Stock is on its shooting screen under the page: there a push of the stick opens
FOCUS AREA and moves the focus frame. So a diagonal moved the stored frame unseen, and the next row that opens a screen of
the camera's took 4 to 5 s, because its first typed MENU/OK only left FOCUS AREA.

Reference: stock's own menu ignores the four diagonals; its cursor stays (emulator, 2026-12-27).

What is read is stock's own state: the state of its key machine (`focus_area.py`), the stored frame in its settings bank,
its open requests (`ui_outstanding_requests`) and its flags of the keys that are down (`ui_keys_down`).

- `menu_and_q`: each diagonal in the menu and on the Q screen, then FOCUS AREA from its row.
- `pages`: all four on every other kind of page that takes keys.
- `held`: a diagonal held while a page closes, or opens.
- `before_the_menu`: the stick used on the shooting screen, then the menu."""
import struct

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.named_checks import Checks

from emulator.viewer.xs10_311 import focal_nav as nav

from . import _handoff as handoff
from . import focus_area, quick
from . import text_keyboard as keyboard
from .focus_area import FOCUS_AREA, SHOOTING, keys_state, stored_frame

DIAGONALS = {'8DIR_R_U': 'right and up', '8DIR_R_D': 'right and down', '8DIR_L_D': 'left and down', '8DIR_L_U': 'left and up'}
HOLD = 0.8                              # camera seconds a diagonal is held: stock repeats a held key after 0.5 s
OPENS_WITHIN = 2                        # camera seconds from MENU/OK to stock's FOCUS AREA; about 1 here
KEY_WORDS = 3                           # ui_keys_down: one bit a key number, up to 95
# What of a page's published state a key can move.
MENU_STATE = 'tab row top rail depth picker choice apply_count apply_refused'.split()


def _row(camera, name):
    return next(row for row in camera._ids().rows if row.get('debug_key') == name)


def _drive(camera, name, pressed):
    """Push the stick, or let go of it, and wait until the camera's scanner shows it."""
    ids = camera._ids()
    camera._drive(_row(camera, name), pressed)
    camera._wait_scanner(_row(camera, name), ids.pressed if pressed else ids.released, f'{name} {pressed}')


def _keys_down(camera):
    return camera.read(camera.stock_address('ui_keys_down'), 4 * KEY_WORDS)


def _open_requests(camera):
    return struct.unpack('<2I', camera.read(camera.stock_address('ui_outstanding_requests'), 8))


def _push(camera, name, hold=HOLD, after=0.5):
    """One push of `hold` seconds. What stock had of it: its key machine's state, the steps the stored frame moved, and
    the requests it opened, and whether its flags of the keys that are down are the ones of before."""
    before, down, opened = stored_frame(camera), _keys_down(camera), [0, 0]

    def look():
        for index, word in enumerate(_open_requests(camera)):
            opened[index] |= word

    _drive(camera, name, True)
    handoff.run(camera, hold, look)
    _drive(camera, name, False)
    handoff.run(camera, after, look)
    x, y = (now - was for now, was in zip(stored_frame(camera), before))
    return dict(keys=hex(keys_state(camera)), frame_moved=(x, y), requests=[hex(word) for word in opened],
                key_left_down=_keys_down(camera) != down)


UNTOUCHED = dict(keys=hex(SHOOTING), frame_moved=(0, 0), requests=['0x0', '0x0'], key_left_down=False)


def _to_shooting(camera):
    """The shooting screen, with stock's key machine there too: after a failed check FOCUS AREA is up under the page, and
    a half-press leaves both."""
    if nav.page_open(camera):
        nav.close_page(camera)
    if keys_state(camera) != SHOOTING:
        camera._half_press(True)
        handoff.run(camera, 0.5)
        camera._half_press(False)
        handoff.run(camera, 1)
    assert keys_state(camera) == SHOOTING and not nav.page_open(camera), (hex(keys_state(camera)), camera.state())


def _centre(camera):
    """The stored frame back to the centre, from the shooting screen. A frame at its edge does not move further out, and
    stock then opens no FOCUS AREA for the push either."""
    x, y = stored_frame(camera)
    if (x, y) == (0, 0):
        return
    got = _push(camera, f"8DIR_{'L' if x > 0 else 'R'}_{'D' if y > 0 else 'U'}", hold=0.12)
    assert got['keys'] == hex(FOCUS_AREA), got
    camera.press('back', until=lambda: stored_frame(camera) == (0, 0), description='DISP/BACK, the frame to the centre')
    handoff.run(camera, 0.5)
    _to_shooting(camera)


def _focus_area_opens(camera):
    """MENU/OK on the FOCUS AREA row of the open menu; the camera seconds until stock's screen is up."""
    nav.rail_to(camera, nav.tab_index(camera, focus_area.TAB))
    nav.goto_row(camera, focus_area.ROW)
    walked = []

    def opened():
        walked.append(camera.menu_open())
        return any(walked) and keys_state(camera) == FOCUS_AREA and not camera.menu_open()

    return handoff.press_ok(camera, opened, "stock's FOCUS AREA screen")


def _open_q(camera):
    camera.press('quick', until=lambda: quick._open(camera), description='Q to open')


def _close_q(camera):
    camera.press('quick', until=lambda: not quick._open(camera), description='Q to close')


@walkthrough("A diagonal of the focus stick in the menu or on the Q screen moves nothing, and FOCUS AREA opens at once, "
             'on the X-S10', role='test')
def menu_and_q(camera, guide):
    checks = Checks(guide)
    camera.set_mode_dial('M')
    for name, way in DIAGONALS.items():
        for where in ('menu', 'Q'):
            if where == 'menu':
                nav.open_page(camera)
                handoff.run(camera, 0.5)
                page = _menu_place(camera)
                got = _push(camera, name)
                still = _menu_place(camera) == page
                with guide.step(f'The stick pushed {way} in the menu'):
                    pass
            else:
                _open_q(camera)
                handoff.run(camera, 0.5)
                focus = camera.quick_state().focus
                got = _push(camera, name)
                still = quick._open(camera) and camera.quick_state().focus == focus
                with guide.step(f'The stick pushed {way} on the Q screen'):
                    pass
                _close_q(camera)
                handoff.run(camera, 0.5)
                if keys_state(camera) == SHOOTING:
                    nav.open_page(camera)
            checks.check(f'{where}, {way}: stock has nothing of it', got == UNTOUCHED, **got)
            checks.check(f'{where}, {way}: the cursor stays', still)
            if not nav.page_open(camera):           # stock has FOCUS AREA up, seen by the check above
                _to_shooting(camera)
                continue
            took = _focus_area_opens(camera)
            checks.check(f'{where}, {way}: FOCUS AREA opens within {OPENS_WITHIN} s after it', took < OPENS_WITHIN,
                         seconds=round(took, 2))
            # Stock's own screen has the stick: a diagonal moves its frame one step each way, from the centre.
            camera.press('back', until=lambda: stored_frame(camera) == (0, 0), description='DISP/BACK, the frame to the centre')
            handoff.run(camera, 0.5)
            moved = _push(camera, name, hold=0.12)['frame_moved']
            checks.check(f'{where}, {way}: in FOCUS AREA the frame goes {way}', 0 not in moved, moved=moved)
            _to_shooting(camera)
    assert camera.focal_health().error == 0, camera.focal_health()
    checks.require()


def _menu_place(camera):
    state = nav.state(camera)
    return tuple(getattr(state, name) for name in MENU_STATE)


def _curve(camera):
    return struct.unpack('<2I2i', camera.read(camera.mod_address('Focalized_xt3ToneCurveState'), 16))


def _keyboard(camera):
    state = keyboard._state(camera)
    return state['opened'], state['focus'], state['text']


def _page_kinds():
    """(name, the mode dial's position, open it from the shooting screen, what of it a key can move)."""
    def rail(camera):
        nav.open_page(camera)
        camera.press('left', until=lambda: nav.state(camera).rail == 1, description='the rail focus')

    def tab(camera, title):
        nav.open_page(camera)
        nav.rail_to(camera, nav.tab_index(camera, title))

    def group(camera):
        tab(camera, 'SET UP')
        nav.enter_group(camera, 'BUTTON/DIAL SETTING')

    def values(camera):
        tab(camera, 'IMAGE QUALITY SETTING')
        nav.open_picker(camera, 'IMAGE SIZE')

    def film(camera):
        tab(camera, 'IMAGE QUALITY SETTING')
        nav.open_picker(camera, 'FILM SIMULATION')

    def curve(camera):
        tab(camera, 'IMAGE QUALITY SETTING')
        nav.goto_row(camera, 'TONE CURVE')
        camera.press('menu_ok', until=lambda: _curve(camera)[0] == 1, description='the TONE CURVE editor')

    def text(camera):
        keyboard._save_data(camera)
        nav.enter_group(camera, 'EDIT FILE NAME')
        keyboard._open(camera, 'AdobeRGB')

    def q_values(camera):
        _open_q(camera)
        mask = camera.quick_state().enumerated_mask
        quick._move_to(camera, next(slot for slot in range(16) if mask >> slot & 1))
        camera.press('menu_ok', until=lambda: quick._assign(camera)['open'] == 1, description='the tile values')

    def q_edit(camera):
        _open_q(camera)
        quick._move_to(camera, 1)
        quick._hold_q(camera, 1)

    def q_functions(camera):
        q_edit(camera)
        camera.press('menu_ok', until=lambda: quick._edit(camera)['page'] == quick.EDIT_CHOICES,
                     description="the tile's functions")

    q_place = lambda camera: (quick._open(camera), camera.quick_state().focus, quick._assign(camera), quick._edit(camera))
    return (('the tabs of the menu', rail, _menu_place), ('a group of rows', group, _menu_place),
            ('the values of a row', values, _menu_place), ('the film simulations', film, _menu_place),
            ('the tone curve', curve, _curve), ('the text keyboard', text, _keyboard),
            ('the values of a Q tile', q_values, q_place), ('EDIT/SAVE QUICK MENU', q_edit, q_place),
            ('the functions of a Q tile', q_functions, q_place))


def _leave(camera):
    """A half-press leaves every Focal page for the shooting screen, and FOCUS AREA under it."""
    camera._half_press(True)
    handoff.run(camera, 0.5)
    camera._half_press(False)
    handoff.run(camera, 1.5)
    assert not nav.page_open(camera) and keys_state(camera) == SHOOTING, (hex(keys_state(camera)), camera.state())


@walkthrough('The diagonals of the focus stick do nothing on the other pages of the menu and of Q on the X-S10', role='test')
def pages(camera, guide):
    checks = Checks(guide)
    camera.set_mode_dial('M')
    for page, opens, place in _page_kinds():
        opens(camera)
        handoff.run(camera, 0.5)
        for name, way in DIAGONALS.items():
            before = place(camera)
            got = _push(camera, name)
            checks.check(f'{page}, {way}: stock has nothing of it', got == UNTOUCHED, **got)
            checks.check(f'{page}, {way}: the page stays as it was', place(camera) == before, before=before,
                         after=place(camera))
        with guide.step(f'All four diagonals on {page}'):
            pass
        _leave(camera)
    assert camera.focal_health().error == 0, camera.focal_health()
    checks.require()


@walkthrough('A diagonal held while a page closes or opens leaves no key down on the X-S10', role='test')
def held(camera, guide):
    checks = Checks(guide)
    camera.set_mode_dial('M')
    name, way = '8DIR_R_U', DIAGONALS['8DIR_R_U']
    rest = _keys_down(camera)                # the camera's own flags at rest: the power switch is one

    def stock_has_the_stick(when):
        """One push on the shooting screen: stock opens FOCUS AREA for it, as without mods."""
        _centre(camera)
        got = _push(camera, name, hold=0.12)
        checks.check(f'{when}: the next push on the shooting screen is stock\'s', got['keys'] == hex(FOCUS_AREA)
                     and _keys_down(camera) == rest, **got)
        _to_shooting(camera)

    for where in ('menu', 'Q'):
        frame = stored_frame(camera)
        nav.open_page(camera) if where == 'menu' else _open_q(camera)
        handoff.run(camera, 0.5)
        _drive(camera, name, True)
        handoff.run(camera, 0.2)
        nav.close_page(camera) if where == 'menu' else _close_q(camera)
        handoff.run(camera, HOLD)
        _drive(camera, name, False)
        handoff.run(camera, 0.5)
        with guide.step(f'The stick pushed {way} in the {where}, let go on the shooting screen'):
            pass
        checks.check(f'{where} closed under a held diagonal: nothing of it on the shooting screen',
                     keys_state(camera) == SHOOTING and stored_frame(camera) == frame and _keys_down(camera) == rest,
                     keys=hex(keys_state(camera)), frame=(frame, stored_frame(camera)), down=_keys_down(camera).hex())
        _to_shooting(camera)
        stock_has_the_stick(f'after the {where}')

    # Pushed on the shooting screen, let go in the menu. Stock enters FOCUS AREA for the push. One MENU/OK leaves it and
    # opens the menu (way_back.py), with the stick still held.
    _drive(camera, name, True)
    handoff.run(camera, 0.5)
    camera.press('menu_ok', until=False, description='MENU/OK, which leaves FOCUS AREA for the menu')
    handoff.run(camera, 1)
    left = keys_state(camera), nav.page_open(camera)
    handoff.run(camera, HOLD)
    frame, under = stored_frame(camera), keys_state(camera)
    _drive(camera, name, False)
    handoff.run(camera, 0.5)
    with guide.step(f'The stick pushed {way} on the shooting screen, let go in the menu'):
        pass
    checks.check('held into the menu: FOCUS AREA was left, and stock has the release', left == (SHOOTING, True)
                 and under == keys_state(camera) == SHOOTING and stored_frame(camera) == frame
                 and _keys_down(camera) == rest, left=left, under=hex(under), keys=hex(keys_state(camera)),
                 frame=(frame, stored_frame(camera)), down=_keys_down(camera).hex())
    _to_shooting(camera)
    stock_has_the_stick('after that')
    assert camera.focal_health().error == 0, camera.focal_health()
    checks.require()


@walkthrough('FOCUS AREA opens at once after the focus stick was used before the menu on the X-S10', role='test')
def before_the_menu(camera, guide):
    checks = Checks(guide)
    camera.set_mode_dial('M')
    for name in ('8DIR_U', '8DIR_R_U'):
        got = _push(camera, name, hold=0.12)
        checks.check(f'{name} on the shooting screen opens FOCUS AREA', got['keys'] == hex(FOCUS_AREA), **got)
        frame = stored_frame(camera)
        camera.press('menu_ok', until=False, description='MENU/OK, which leaves FOCUS AREA for the menu')
        handoff.run(camera, 1)
        with guide.step(f'{name} on the shooting screen, then MENU/OK: the menu'):
            pass
        checks.check(f'{name}: MENU/OK leaves FOCUS AREA for the menu and keeps the frame', keys_state(camera) == SHOOTING
                     and nav.page_open(camera) and stored_frame(camera) == frame, keys=hex(keys_state(camera)),
                     page=nav.page_open(camera), frame=(frame, stored_frame(camera)))
        took = _focus_area_opens(camera)
        checks.check(f'{name}: FOCUS AREA opens within {OPENS_WITHIN} s from the menu', took < OPENS_WITHIN,
                     seconds=round(took, 2))
        _to_shooting(camera)
    assert camera.focal_health().error == 0, camera.focal_health()
    checks.require()
