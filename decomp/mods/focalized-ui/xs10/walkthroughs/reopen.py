"""X-S10 3.11: the Focal menu is on the LCD when it opens again, also after a close in the middle of a frame.

A key on the Focal page publishes a new frame, and stock's display pass copies it to the screen (lib/xpp-osd-publish/
xp4/publish.c). The next key can close the page while that pass runs. The close then left the frame published although
its source was gone, so no pass could copy it, and the next opening waited for that copy before it drew anything: the
page was open and took its keys, and the LCD kept the shooting screen (after a hand-over to stock) or the page as it
was before (after DISP/BACK) until the page was closed once more (this emulator, 2026-12-24).

The guides that only read the menu's state pass on such a card, so these compare the LCD picture. The pass takes about
130 ms in this emulator, longer than on a camera, and starts about 130 ms after
the frame is published. `_close_in_a_pass` presses the closing key so that the page closes inside it, with nothing
forced: it reads the publisher's lock, which the pass holds, and tries other times where the close missed it."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xs10_311 import focal_nav as nav

from . import _handoff as handoff
from .stock_handoff import UI_SETP_WB, _differing, _same_picture, leave_stock, stock_shows

WHITE_BALANCE = 'WHITE BALANCE'
DOWN, MENU_OK, BACK = 'focus_stick.down', 'menu_ok_button', 'display_back_button'
AFTER_PUBLISH = (0.11, 0.08, 0.14, 0.05, 0.17)      # seconds from the frame to the closing key, in the order tried
SETTLED = 1.5                                       # longer than the page takes to draw a move or an opening


def _pass_runs(camera):
    return camera.word(handoff._symbol(camera, 'xpp_osd_publish_lock')) != 0


def _press(camera, control):
    """Close the contact at once: the adapter's press returns later, when the page may have closed and the pass be
    over."""
    camera._drive(camera._ids().row_for(control), True)
    camera._note_input(control, True)


def _opens_drawn(camera, shown, after):
    """The page opens, the LCD shows it as it did when it was opened first, and it follows a key."""
    nav.open_page(camera)
    handoff.run(camera, SETTLED)
    picture = handoff.picture(camera)
    assert _same_picture(picture, shown), (f'the Focal page is open and not on the LCD {after}: '
                                          f'{_differing(picture, shown)} pixels differ from its first opening')
    nav.goto_index(camera, 1)
    handoff.run(camera, SETTLED)
    assert not _same_picture(handoff.picture(camera), shown), f'the LCD did not follow a key {after}'
    nav.close_page(camera)


def _close_in_a_pass(camera, shown, row, control, leave, after):
    """Open the page, DOWN onto `row`, and `control` so that it closes the page while stock's pass copies the frame of
    that move; `leave()` goes back to the shooting screen. Then the page must open drawn. The same is checked after a
    try that missed the pass. A closed page's publisher never takes the lock, so a pass that holds it right after the
    close held it at the close."""
    published = lambda: camera.word(camera.mod_address('xpp_osd_publish_published_record'))
    for wait in AFTER_PUBLISH:
        nav.open_page(camera)
        nav.goto_index(camera, row - 1)
        handoff.run(camera, SETTLED)
        frame = published()
        _press(camera, DOWN)
        handoff.until(camera, lambda: published() != frame, 2, 'the frame of the move')
        handoff.let_go(camera, DOWN)
        handoff.run(camera, wait)
        _press(camera, control)
        handoff.until(camera, lambda: not nav.page_open(camera), 2, 'the page to close')
        inside = _pass_runs(camera)
        handoff.let_go(camera, control)
        leave()
        _opens_drawn(camera, shown, after)
        if inside:
            return
    raise AssertionError(f'the page never closed inside a pass, tried {AFTER_PUBLISH} s after its frame')


def _shown(camera):
    """The LCD with the page just opened, at a still position where WHITE BALANCE can be set."""
    camera.set_mode_dial('P')
    nav.open_page(camera)
    handoff.run(camera, SETTLED)
    return handoff.picture(camera)


@walkthrough('The Focal menu is on the LCD when it opens again after DISP/BACK in the middle of a frame, on the X-S10',
             role='test')
def back_in_a_frame(camera, guide):
    shown = _shown(camera)
    nav.close_page(camera)
    _close_in_a_pass(camera, shown, 1, BACK, lambda: handoff.run(camera, SETTLED), 'after DISP/BACK')
    with guide.step('DISP/BACK while the page draws a move, then MENU/OK: the page was on the LCD'):
        pass
    assert camera.focal_health().error == 0, camera.focal_health()


@walkthrough("The Focal menu is on the LCD when it opens again after stock's list opened in the middle of a frame, on "
             'the X-S10', role='test')
def handoff_in_a_frame(camera, guide):
    shown = _shown(camera)
    nav.goto_row(camera, WHITE_BALANCE)
    row = nav.state(camera).row
    nav.close_page(camera)

    def leave():
        handoff.until(camera, lambda: stock_shows(camera, UI_SETP_WB), handoff.WALK_SECONDS, "stock's list")
        leave_stock(camera)
        handoff.run(camera, SETTLED)

    _close_in_a_pass(camera, shown, row, MENU_OK, leave, "after stock's WHITE BALANCE list")
    with guide.step("MENU/OK on WHITE BALANCE while the page draws a move, out of stock's list, MENU/OK: the page was "
                    'on the LCD'):
        pass
    assert camera.focal_health().error == 0, camera.focal_health()
