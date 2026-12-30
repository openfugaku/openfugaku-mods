"""Stock's screens and Q after Focal gives the display back (RB13 finding 1).

Focal keeps the display after Q closes to live view and gives it back when a
REC key opens a stock list. A stock frame drawn while Focal still held the
display was not presented again, so the list stayed off the panel and Focal,
still counting its closed Q as on the panel, took the list's BACK.

When Focal showed its display again, it measured the output period from the
last boundary before the hide, so the time hidden became the period and the
next frame was laid out seconds in the future: a short Q press then opened
the assignment page, which a 1.5 s hold opens."""
from io import BytesIO

import numpy as np
from PIL import Image
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.menu_style import choose, choices

from .key_fuzz import CLOSED, FUJIMOD, OPEN, Q_APP, _resting

Q_PAGE_TILES = 0  # FOCALIZED_Q_PAGE_ROOT

# The shortest walk that lost the list on X-E2S 1.11, and the long walk the
# RB13 screen crawl ended with.
ONE_MOVE = 'q right back'.split()
CRAWL_WALK = ('q right right right down left left left right right right down left left left '
              'right right right down back').split()


def _key(camera, key):
    camera.press(key, navigation=True, capture=False)
    camera.wait_until(lambda: _resting(camera), f'the session rests after {key}',
                      seconds=8, track_frames=False)
    if 'Focalized_handoverIllegalCount' in camera.symbols:
        assert not camera.word('Focalized_handoverIllegalCount'), (key, _state(camera))


def _settle(camera, seconds):
    from emulator.viewer.native_menu import TICKS_PER_SECOND
    board = camera.board
    target = board.virtual_ticks + int(seconds * TICKS_PER_SECOND)
    camera.wait_until(lambda: board.virtual_ticks >= target, 'the screen to settle',
                      until_tick=target, track_frames=False)


def _pixels(camera, allow_selection_change=False):
    frame = (camera._capture(allow_selection_change=True) if allow_selection_change
             else camera.capture())
    return np.asarray(Image.open(BytesIO(frame.png())).convert('RGB'), dtype=int)


def _state(camera):
    names = ('Focalized_sessionPhase', 'Focalized_sessionAppChoice', 'session_error',
             'Focalized_handoverIllegalCount', 'Focalized_handoverStatus')
    state = {name: camera.word(name) for name in names if name in camera.symbols}
    state['stock_menu'] = camera.menu_active()
    return state


def _focal_style(camera, guide):
    if FUJIMOD in choices(camera) and len(choices(camera)) > 1:
        choose(camera, guide, FUJIMOD)
    camera.return_to_shooting()


def _rec_list_after(camera, guide, walk):
    _focal_style(camera, guide)
    for key in walk:
        _key(camera, key)
    with guide.step('Q closed to live view'):
        assert camera.word('Focalized_sessionPhase') == CLOSED, _state(camera)
        assert not camera.menu_active(), _state(camera)
    live_view = _pixels(camera)
    _key(camera, 'up')
    camera.wait_until(camera.menu_active, 'the UP list opens', seconds=8, track_frames=False)
    with guide.step('UP shows its list'):
        # Stock's cursor can still settle in the list's first frames (X-E2S
        # 1.11); the step checks only that the list reaches the panel.
        listed = _pixels(camera, allow_selection_change=True)
        changed = (np.abs(listed - live_view).max(axis=2) > 32).mean()
        assert changed > 0.02, ('the list is not on the panel', changed, _state(camera))
    camera.press('back', navigation=True, capture=False)
    camera.wait_until(lambda: not camera.menu_active(), 'BACK closes the UP list',
                      seconds=8, track_frames=False)
    with guide.step('BACK closes the UP list'):
        assert not camera.menu_active(), _state(camera)


@walkthrough('A REC list opened after one move in Focal Q shows and closes on BACK', role='test')
def rec_list_after_q_move(camera, guide):
    _rec_list_after(camera, guide, ONE_MOVE)


@walkthrough('A REC list opened after a long Focal Q walk shows and closes on BACK', role='test')
def rec_list_after_q_walk(camera, guide):
    _rec_list_after(camera, guide, CRAWL_WALK)


@walkthrough('A short Q press after a stock REC list opens Q on its tiles', role='test')
def q_after_rec_list(camera, guide):
    if 'Focalized_observedQPage' not in camera.symbols:
        raise AssertionError('the build publishes no Focal Q page')
    _focal_style(camera, guide)
    # On X-E2S 1.11 Q's first frame after RIGHT's list met the first output
    # boundary after the show; after UP's or DRIVE's, a later one.
    _key(camera, 'right')
    camera.wait_until(camera.menu_active, 'the RIGHT list opens', seconds=8, track_frames=False)
    # Focal's display stays hidden under the list for longer than Q's hold.
    _settle(camera, 2.0)
    _key(camera, 'back')
    camera.wait_until(lambda: not camera.menu_active(), 'BACK closes the RIGHT list',
                      seconds=8, track_frames=False)
    # Q at once, so the display shows again for Q's first frames, and held
    # 0.3 s as a finger presses it: far shorter than the 1.5 s hold.
    with camera.guide.action(navigation=True, capture=False):
        control = camera._key_control('q')
        camera.set_input(control, 'pressed', edge=True)
        _settle(camera, 0.3)
        camera.set_input(control, 'released', edge=False)
        camera.input_index = None
    camera.wait_until(lambda: camera.word('Focalized_sessionPhase') == OPEN and
                      camera.word('Focalized_sessionAppChoice') == Q_APP, 'Q opens',
                      seconds=8, track_frames=False)
    _settle(camera, 0.5)
    with guide.step('Q opens on its tiles'):
        assert camera.word('Focalized_observedQPage') == Q_PAGE_TILES, _state(camera)
    _key(camera, 'back')
