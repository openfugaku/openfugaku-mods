"""X-S10 3.11: a hand-over to stock's menu that cannot reach its row ends by itself (xt3_stock_handoff.c).

The hand-over types its keys through lib/menu, which waits until the camera's own keys are up, and stock takes
them only when its UI is free. Before, a hand-over that got nowhere kept its loading ring up until the key limit:
each key typed again after 4 s, 48 keys, over 3 minutes. Now the whole hand-over has 20 s
(XT3_HANDOFF_WHOLE_MS); then it gives up, forgets the keys still waiting and, with stock on its shooting screen,
opens the Focal page again on the row.

The guides make the case by hand: `held_key` keeps MENU/OK down, `ignored_keys` holds a UI request token stock
is waiting on (the word 0x011728e0 reads; MENU/OK is ignored while one is held), and `camera_key` presses a key of
the camera's, which stock ignores too, while the loading ring is up."""
import struct

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xs10_311 import focal_nav as nav

from . import _handoff as handoff
from . import stock_handoff as rows

LIMIT_SECONDS = 20.0                    # XT3_HANDOFF_WHOLE_MS
UI_REQUEST_TOKENS = 0x01c1afb0          # stock's UI request tokens, one bit a request
TOKEN = 1 << 30                         # a bit no request of stock's own held in these runs
BACK = 'display_back_button'


def _typed(camera):
    """Key events lib/menu typed into stock so far (a press and a release each)."""
    return camera.word(camera.mod_address('xpp_menu_injected_keys'))


def _page_back(camera):
    return nav.page_open(camera) and nav.state(camera).tabs > 0


def _hold_token(camera):
    """A request stock's UI never sees completed. Returns the function that keeps it so, run after every step."""
    def keep():
        word = camera.word(UI_REQUEST_TOKENS)
        if not word & TOKEN:
            camera.board.write_memory(UI_REQUEST_TOKENS, struct.pack('<I', word | TOKEN))

    assert not camera.word(UI_REQUEST_TOKENS) & TOKEN, hex(camera.word(UI_REQUEST_TOKENS))
    keep()
    return keep


def _complete_token(camera):
    camera.board.write_memory(UI_REQUEST_TOKENS, struct.pack('<I', camera.word(UI_REQUEST_TOKENS) & ~TOKEN))
    handoff.run(camera, 0.5)
    assert camera.focal_health().error == 0, camera.focal_health()


def _row_opens(camera, guide, text):
    handoff.press_ok(camera, lambda: rows.stock_shows(camera, rows.UI_SETP_PC_AUTO_SAVE_SETTING),
                     "stock's PC AUTO SAVE SETTING list")
    with guide.step(text):
        pass
    rows.leave_stock(camera)


@walkthrough('A hand-over whose first key is never typed ends back on the Focal row on the X-S10', role='test')
def held_key(camera, guide):
    camera.set_mode_dial('A')
    rows.to_pc_auto_save(camera)
    row, typed = nav.focused(camera), _typed(camera)
    # MENU/OK goes down and stays down: the hand-over's own MENU/OK waits for it in lib/menu's queue.
    camera.set_input('menu_ok_button', 'pressed', edge=True)
    handoff.until(camera, lambda: not nav.page_open(camera), 2, 'the page to close for the hand-over')
    start = camera.board.virtual_ticks
    handoff.run(camera, 1.0)
    assert not nav.page_open(camera) and not camera.menu_open() and _typed(camera) == typed, camera.state()
    assert handoff.cover_up(camera), 'no loading ring while the hand-over waits'
    handoff.until(camera, lambda: _page_back(camera), LIMIT_SECONDS, 'the Focal page to come back')
    took = handoff.seconds(camera, start)
    handoff.run(camera, 1.0)
    with guide.step(f"MENU/OK held down on PC AUTO SAVE's first row: the hand-over gave up after {took:.1f} s, "
                    'the page is back'):
        pass
    assert LIMIT_SECONDS - 1.5 < took < LIMIT_SECONDS + 0.5, took
    assert not handoff.cover_up(camera), 'the loading ring is still on the LCD'
    assert nav.focused(camera) == row, (row, nav.focused(camera))
    assert not camera.menu_open() and _typed(camera) == typed, (camera.state(), typed, _typed(camera))
    # The key comes up: the press that waited was forgotten, so nothing is typed into the page or into stock.
    handoff.let_go(camera)
    handoff.run(camera, 1.5)
    assert nav.page_open(camera) and not camera.menu_open() and _typed(camera) == typed, camera.state()
    assert nav.focused(camera) == row, (row, nav.focused(camera))
    assert camera.focal_health().error == 0, camera.focal_health()
    _row_opens(camera, guide, "MENU/OK on the row again: stock's list on the LCD")


@walkthrough('A hand-over whose MENU/OK stock ignores ends back on the Focal row on the X-S10', role='test')
def ignored_keys(camera, guide):
    camera.set_mode_dial('A')
    rows.to_pc_auto_save(camera)
    row, typed = nav.focused(camera), _typed(camera)
    keep = _hold_token(camera)
    camera.set_input('menu_ok_button', 'pressed', edge=True)
    handoff.until(camera, lambda: not nav.page_open(camera), 2, 'the page to close for the hand-over')
    handoff.let_go(camera)
    start = camera.board.virtual_ticks
    handoff.run(camera, 1.0, keep)
    assert not nav.page_open(camera) and not camera.menu_open(), camera.state()
    # The hand-over ends by itself: MENU/OK was typed six times at most, and the page is back on the row.
    handoff.until(camera, lambda: keep() or _page_back(camera), LIMIT_SECONDS, 'the Focal page to come back')
    took, keys = handoff.seconds(camera, start), (_typed(camera) - typed) // 2
    handoff.run(camera, 1.0, keep)
    with guide.step(f'Stock ignores the typed MENU/OK: the hand-over gave up after {took:.1f} s and {keys} keys, '
                    'the page is back'):
        pass
    assert LIMIT_SECONDS - 1.5 < took < LIMIT_SECONDS + 0.5, took
    assert (_typed(camera) - typed) // 2 == keys and 1 <= keys <= 6, (keys, _typed(camera) - typed)
    assert not handoff.cover_up(camera), 'the loading ring is still on the LCD'
    assert not camera.menu_open(), camera.state()
    assert nav.focused(camera) == row, (row, nav.focused(camera))
    # The request completes, and the row works.
    _complete_token(camera)
    _row_opens(camera, guide, "With the request completed, MENU/OK on the row: stock's list on the LCD")


@walkthrough("A key of the camera's that stock ignores during a hand-over brings the Focal row back on the X-S10",
             role='test')
def camera_key(camera, guide):
    """A key of the camera's ends the walk. Stock takes no notice of it here and draws nothing, so the ring would stay
    on the LCD: after 1 s (XT3_HANDOFF_CANCEL_READS) the hand-over gives up."""
    camera.set_mode_dial('A')
    rows.to_pc_auto_save(camera)
    row, typed = nav.focused(camera), _typed(camera)
    keep = _hold_token(camera)
    camera.set_input('menu_ok_button', 'pressed', edge=True)
    handoff.until(camera, lambda: not nav.page_open(camera), 2, 'the page to close for the hand-over')
    handoff.let_go(camera)
    handoff.run(camera, 1.0, keep)
    assert handoff.cover_up(camera) and not camera.menu_open(), camera.state()
    camera.set_input(BACK, 'pressed', edge=True)
    start = camera.board.virtual_ticks
    handoff.run(camera, 0.2, keep)
    handoff.let_go(camera, BACK)
    handoff.until(camera, lambda: keep() or _page_back(camera), 3, 'the Focal page to come back')
    took = handoff.seconds(camera, start)
    handoff.run(camera, 1.0, keep)
    with guide.step(f"DISP/BACK pressed under the loading ring, which stock ignores: the page is back after {took:.1f} s"):
        pass
    assert 0.8 < took < 2.5, took
    assert not handoff.cover_up(camera), 'the loading ring is still on the LCD'
    assert not camera.menu_open() and _typed(camera) == typed, (camera.state(), typed, _typed(camera))
    assert nav.focused(camera) == row, (row, nav.focused(camera))
    _complete_token(camera)
    _row_opens(camera, guide, "With the request completed, MENU/OK on the row: stock's list on the LCD")
