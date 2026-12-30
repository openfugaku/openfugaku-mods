"""Seeded random native key sequences over the FUJIMOD menu and Q.

Each guide replays a fixed list of seeds. A seed picks a bounded sequence of
keys from MENU/OK, BACK, the selector and Q, after the key that opens the
menu or Q; the keys go in one at a time, each through stock's key scanner,
and the camera settles after each one. After every key the session must
reach a resting phase (closed or open), never report an error, and never
leave stock's menu showing without Focal; after every sequence the screen on
top must pass menu_walk's page checks (_focal_page_problems).

Two keys are sent in place of the seed's, and recorded as sent: with the
session closed to live view, the opening key (stock's live-view shortcuts
are not Focal's); and BACK for OK on a row that would run a destructive or
long operation. Each seed is its own guide from the same start, so
`--only focalized-ui/key_fuzz/menu_seed_3` replays one; a failure lists the
keys sent and what each left behind; FUJIMOD_KEY_FUZZ_FRAMES=1 adds a frame
per key."""
from functools import cache

from fujimod.walkthroughs import walkthrough
from tools.focalized_ui.host_status import host_word
from tools.walkthroughs.applicability import needs
from tools.walkthroughs.menu_crawl import DESTRUCTIVE
from tools.walkthroughs.menu_style import ITEM, choose, choices

from ._key_fuzz import (ALPHABET, LENGTH, LONG_ACTIONS, _seed_ranges, replay as _replay, seeds,  # noqa: F401
                        sequence)
from .hero import _page_text
from .menu_walk import _focal_page_problems, _press_camera_contact

FUJIMOD = 5
CLOSED, OPENING, OPEN, HANDING_OFF, RETURNING, CLOSING = range(6)
MENU_APP, Q_APP = 1, 2
SEEDS = seeds({'menu': range(0, 12), 'q': range(100, 108)})


def _phase(camera):
    return {name: camera.word(name) for name in (
        'Focalized_sessionPhase', 'Focalized_sessionAppChoice', 'session_error',
        'FM_FocalHost_inputOverflowCount', 'FM_FocalHost_inputDeclinedCount')
        if name in camera.symbols}


@cache
def _remote_menu(firmware):
    from tools import firmware_registry
    from tools.bringup.reference_inputs import firmware_document
    return firmware_document(firmware_registry.load(firmware))['facts']['remote_menu']['value']


def _stock_menu_active(camera):
    remote = _remote_menu(camera.catalog.firmware_id)
    return bool(camera.word(remote['menu_active_address']))


def _handed_off(camera):
    """A row's stock screen (MOUNT ADAPTOR SETTING) owns the display: the
    session stays HANDING_OFF until stock returns."""
    return (camera.word('Focalized_sessionPhase') == HANDING_OFF and _stock_menu_active(camera)
            and not camera.focalized_ui_display.owns_display(camera.board))


def _resting(camera):
    phase = camera.word('Focalized_sessionPhase')
    if phase not in (CLOSED, OPEN) and not _handed_off(camera):
        return False
    ui = camera.focalized_ui_menu
    if phase == OPEN and not (ui.laid_out(camera.board) and
                              host_word(camera, 'presented') == host_word(camera, 'requested')):
        return False
    return camera.render_probe()['ui_idle']


def _focused_label(camera):
    page = camera.focalized_ui_menu.snapshot(camera.board)
    if page is None or page.popup_open or not 0 <= page.focused < page.item_count:
        return None
    return _page_text(page.focused_label.utf8)


def _send(camera, key, start):
    """One key as a finger sends it; returns the key sent. With the session
    closed to live view the start key opens it again, so the sequence stays
    in Focal rather than in stock's live-view shortcuts (FLASH MODE, FOCUS
    AREA, the DISP cycle)."""
    if (key != start and camera.word('Focalized_sessionPhase') == CLOSED
            and not _stock_menu_active(camera)):
        key = start
    if key == 'ok':
        label = _focused_label(camera)
        if label is not None and (DESTRUCTIVE.search(label) or LONG_ACTIONS.search(label)):
            key = 'back'
    if key == 'menu':
        _press_camera_contact(camera, 'menu')
    else:
        # Returns once stock's key scanner took the press and the release.
        with camera.guide.action(navigation=True, capture=False):
            try:
                camera._record_key_contact(key)
            finally:
                camera.input_index = None
    return key


def _check_key(camera, seed, sent):
    where = dict(seed=seed, keys=sent)
    try:
        camera.wait_until(lambda: _resting(camera), 'the session rests after a fuzz key',
                          seconds=8, track_frames=False)
    except TimeoutError as error:
        raise AssertionError(('Stuck session phase', where, _phase(camera))) from error
    state = _phase(camera)
    assert not state.get('session_error'), ('Session error', where, state)
    display = camera.focalized_ui_display.owns_display(camera.board)
    if state['Focalized_sessionPhase'] == OPEN:
        assert display, ('Focal open without the display', where, state)
    elif _stock_menu_active(camera) and not _handed_off(camera):
        raise AssertionError(('Stock menu shown without Focal', where, state))


def _check_screen(camera, seed, sent):
    if not camera.focalized_ui_menu.open(camera.board):
        return None
    problems = _focal_page_problems(camera)
    assert not problems, ('Screen check failed', dict(seed=seed, keys=sent), problems)
    return _page_text(camera.focalized_ui_menu.snapshot(camera.board).title.utf8)


def _leave(camera):
    for _ in range(12):
        if camera.word('Focalized_sessionPhase') == CLOSED and not _stock_menu_active(camera):
            break
        _send(camera, 'back', 'back')
        camera.wait_until(lambda: _resting(camera), 'the session rests after BACK',
                          seconds=8, track_frames=False)
    camera.return_to_shooting()


def _where(camera):
    """What one key left behind, for the seed's trace."""
    ui = camera.focalized_ui_menu
    page = ui.snapshot(camera.board) if ui.open(camera.board) else None
    seen = ui.observed(camera.board)
    return dict(phase=camera.word('Focalized_sessionPhase'),
                app=camera.word('Focalized_sessionAppChoice'),
                stock_menu=_stock_menu_active(camera),
                ui_mode=camera.ui_page_state()['ui_mode'],
                title=_page_text(page.title.utf8) if page is not None else None,
                depth=page.depth if page is not None else None,
                popup=(int(page.popup_count), int(page.popup_focused))
                if page is not None and page.popup_open else None,
                picker=hex(seen.picker_node) if seen is not None and seen.picker else None,
                focused=_focused_label(camera))


class Session:
    """The X70 runtime's session (key_fuzz's reader; see _key_fuzz.py)."""

    def __init__(self, camera):
        self.camera = camera

    def send(self, key, start):
        return _send(self.camera, key, start)

    def check(self, seed, sent):
        _check_key(self.camera, seed, sent)

    def screen(self, seed, sent):
        return _check_screen(self.camera, seed, sent)

    def leave(self):
        _leave(self.camera)

    def where(self):
        return _where(self.camera)


def replay(camera, guide, seed, start):
    _replay(Session(camera), guide, seed, start, sequence(seed, start=start))


def _seed(start, seed):
    @needs(ITEM)
    @walkthrough(f'Random keys from {"MENU" if start == "menu" else "Q"}, seed {seed}, stay in Focal',
                 role='test')
    def guide(camera, guide):
        if FUJIMOD in choices(camera):
            choose(camera, guide, FUJIMOD)
        camera.return_to_shooting()
        replay(camera, guide, seed, start)
    guide.walkthrough_factory = True
    return guide


for _start, _seeds in SEEDS.items():
    for _number in _seeds:
        globals()[f'{_start}_seed_{_number}'] = _seed(_start, _number)
