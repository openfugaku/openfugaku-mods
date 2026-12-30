"""X-S10 3.11: MENU/OK leaves stock's FOCUS AREA screen, and rows open at once afterwards.

FOCUS AREA is stock's, and no screen of stock's menu: stock shuts its menu for it and shows the focus frame over the live
image. The directions move the frame, DISP/BACK brings it back to the centre, and MENU/OK keeps it and goes to the
shooting screen. The screen is up as long as stock's key machine is in state 0x1a (`FOCUS_AREA`; `ui_machine_states` in the
target).

The Focal menu used to take that MENU/OK and open over the screen. Stock's screen stayed up under it, and the next row
handed over to stock lost its first key there and opened 4 s later, when the key was typed again.

Reference: stock 3.11 without mods, same keys from stock's own FOCUS AREA row (dial M, 2026-12-27): RIGHT, RIGHT and DOWN
store (4, -2), DISP/BACK stores (0, 0), LEFT and UP store (-2, 2), and MENU/OK goes to the shooting screen and keeps that."""
import struct

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xs10_311 import focal_nav as nav

from . import _handoff as handoff
from . import stock_handoff

FRAME = 0x01b60504 + 0x40b              # the focus frame's place in the settings bank: x, and y two bytes on (signed)
KEYS = 2 * 0x46                         # stock's key machine in ui_machine_states
SHOOTING, FOCUS_AREA, IN_MENU = 0x06, 0x1a, 0x2a
TAB, ROW = 'AF/MF SETTING', 'FOCUS AREA'
OPENS_WITHIN = 1.5                      # camera seconds from the release of MENU/OK: about 1 here; a lost key costs 4 s


def keys_state(camera):
    return struct.unpack('<H', camera.read(camera.stock_address('ui_machine_states') + KEYS, 2))[0]


def stored_frame(camera):
    return struct.unpack('<bxb', camera.read(FRAME, 3))


def to_row(camera, tab, row):
    handoff.run(camera, 1)
    if not nav.page_open(camera):
        nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, tab))
    nav.goto_row(camera, row)


def open_focus_area(camera):
    """MENU/OK on the row; the camera seconds until stock's screen is up. It counts only once stock's menu was open on
    the way: on a card with the fault the screen of the last time is still up when MENU/OK is pressed."""
    seen = []

    def opened():
        state = keys_state(camera)
        if state == IN_MENU:
            seen.append(state)
        return bool(seen) and state == FOCUS_AREA and not camera.menu_open()

    to_row(camera, TAB, ROW)
    return handoff.press_ok(camera, opened, "stock's FOCUS AREA screen")


@walkthrough("MENU/OK leaves stock's FOCUS AREA screen and keeps the focus frame, and rows open at once after it, on the "
             'X-S10', role='test')
def menu_ok(camera, guide):
    camera.set_mode_dial('M')
    assert stored_frame(camera) == (0, 0), stored_frame(camera)
    took, left = [open_focus_area(camera)], []

    def move(key, frame):
        camera.press(key, until=lambda: stored_frame(camera) == frame, description=f'{key} to store {frame}')
        assert keys_state(camera) == FOCUS_AREA, hex(keys_state(camera))

    for key, frame in (('right', (2, 0)), ('right', (4, 0)), ('down', (4, -2))):
        move(key, frame)
    with guide.step(f"MENU/OK on FOCUS AREA ({took[0]:.2f} s to stock's screen), then RIGHT, RIGHT and DOWN move the frame"):
        pass
    with guide.step('DISP/BACK brings the frame back to the centre'):
        move('back', (0, 0))
    move('left', (-2, 0))
    move('up', (-2, 2))

    def leave():
        camera.press('menu_ok', until=False, description='MENU/OK, which keeps the frame')
        handoff.run(camera, 1)
        left.append(keys_state(camera))
        assert stored_frame(camera) == (-2, 2), stored_frame(camera)

    leave()
    took.append(open_focus_area(camera))
    leave()
    to_row(camera, 'IMAGE QUALITY SETTING', 'WHITE BALANCE')
    took.append(handoff.press_ok(camera, lambda: stock_handoff.stock_shows(camera, stock_handoff.UI_SETP_WB),
                                 "stock's WHITE BALANCE list"))
    times = ', '.join(f'{seconds:.2f}' for seconds in took)
    assert max(took) < OPENS_WITHIN, f'FOCUS AREA, FOCUS AREA again and WHITE BALANCE opened after {times} s; {left}'
    assert left == [SHOOTING] * 2, f"stock's key machine after MENU/OK in FOCUS AREA: {[hex(state) for state in left]}"
    with guide.step(f'MENU/OK keeps the frame at (-2, 2); FOCUS AREA again and WHITE BALANCE open at once ({times} s)'):
        pass
    assert camera.focal_health().error == 0, camera.focal_health()
