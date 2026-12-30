"""The shutter, PLAY and the focus switch just after MENU or Q opens a Focal app.

Each case presses MENU or Q, held 80 ms, then the second control at each
offset from the release, through the body's own contacts and without waiting
for stock's input readiness, as a finger does. A full press takes one photo, a
half-press returns to shooting and PLAY opens playback, at every offset; stock
gets the focus switch turned under the open menu.

A full press after MENU or Q once took no photo at any of 16
offsets from 0 to 1500 ms (X-E2S): stock got the half-press and the open app
dropped the full press. MENU STYLE STOCK took one at each offset from 60 ms.
A half-press held 10 ms or more before the full press closed the app first, and
main took that photo. The focus switch was dropped in the same way. The guides
start BOOTED_MS after shooting is ready: until the SD card's film roll is read
after power-on, the disposable mod keeps PLAY from everyone (lock.c)."""
import json

from emulator.viewer.shutter import TICKS_PER_SECOND
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_capability, needs_linked
from tools.walkthroughs.photos import PhotoInventory

CLOSED, OPEN = 0, 2
TAP_MS, HOLD_MS, SETTLED_MS, BOOTED_MS = 80, 400, 5000, 3000
# The bodies whose stock reads both shutter stages from the key queue Focal
# filters: the EXR II input provider replaces this stock function.
OWN_SHUTTER_KEYS = ('Focalized_sessionPhase', 'ui_setting_mode_flag_is_set')
STAGES = {'half_press': 1, 'full_press': 2}


def _wait_ms(camera, ms):
    if ms:
        target = camera.board.virtual_ticks + ms * TICKS_PER_SECOND // 1000
        camera.wait_until(lambda: camera.board.virtual_ticks >= target, 'declared input time',
                          seconds=ms / 1000 + 1, until_tick=target)


def _stage(camera, name):
    """The body's own name of a shutter stage, from its contact driver."""
    actuators = json.loads(camera.board.native.contact_driver_spec())['actuators']
    shutter = next(item for item in actuators if item['id'] == 'shutter_button')
    return shutter['states'][STAGES[name]]['position']


def _tap(camera, control, *, stage=None, ms=TAP_MS):
    contact = camera.board.native.contact_input
    index = camera.guide.input(control, True, camera._seconds())
    contact(control, stage, False)
    _wait_ms(camera, ms)
    contact(control, None, True)
    camera.guide.input(control, False, camera._seconds())
    return index


def _phase(camera):
    return camera.word(camera.symbols['Focalized_sessionPhase'])


def _case(opener, second, offsets, name, title):
    def run(camera, guide):
        camera.return_to_shooting()
        _wait_ms(camera, BOOTED_MS)
        camera.set_focus_mode('mf')
        inventory = PhotoInventory(camera.board, camera.photo_store)
        opening = camera._key_control(opener)
        stage = _stage(camera, second) if second in STAGES else None
        control = 'shutter_button' if stage else camera._key_control(second)
        failures = []
        for offset in offsets:
            with guide.action(capture=False), camera._input():
                _wait_ms(camera, 1000)
                before = set(inventory.poll())
                _tap(camera, opening)
                _wait_ms(camera, offset)
                camera.input_index = _tap(camera, control, stage=stage, ms=HOLD_MS if stage else TAP_MS)
                _wait_ms(camera, SETTLED_MS)
            photos = len(set(inventory.poll()) - before)
            mode = camera.render_probe()['ui_mode']
            result = dict(offset_ms=offset, photos=photos, phase=_phase(camera), ui_mode=mode)
            guide.report.setdefault('presses', []).append(result)
            wanted = camera.catalog.modes['play' if second == 'play' else 'record']
            if (photos != (second == 'full_press') or result['phase'] != CLOSED or mode != wanted
                    or (second != 'play' and camera.menu_is_open())):
                failures.append(result)
            if second == 'play':
                with guide.action(capture=False), camera._input():
                    camera.input_index = _tap(camera, 'shutter_button', stage=_stage(camera, 'half_press'), ms=HOLD_MS)
                    camera.wait_until(lambda: camera.render_probe()['ui_mode'] == camera.catalog.modes['record'],
                                      'the half-press that leaves playback')
                    _wait_ms(camera, 1000)
            camera.return_to_shooting()
        with guide.step(title):
            assert not failures, failures
    run.__name__ = run.__qualname__ = name
    return needs_linked(*OWN_SHUTTER_KEYS)(walkthrough(title, role='test')(run))


SHOTS = (60, 150, 300, 700, 1500)
menu_full = _case('menu', 'full_press', SHOTS, 'menu_full', 'A full press after MENU takes a photo')
q_full = _case('q', 'full_press', SHOTS, 'q_full', 'A full press after Q takes a photo')
menu_half = _case('menu', 'half_press', (0, 60, 150, 300), 'menu_half', 'A half-press after MENU returns to shooting')
menu_play = _case('menu', 'play', (0, 60, 150, 300), 'menu_play', 'PLAY after MENU opens playback')


@needs_linked(*OWN_SHUTTER_KEYS)
@needs_capability('control:focus_mode_selector')
@walkthrough('The focus switch turned under the open menu reaches stock', role='test')
def focus_switch(camera, guide):
    camera.return_to_shooting()
    camera.set_focus_mode('afs')
    camera.press('menu', capture=False)
    _wait_ms(camera, 1500)
    assert _phase(camera) == OPEN
    with guide.step('The focus switch moves to M under the open menu'):
        camera.set_focus_mode('mf')
        assert _phase(camera) == OPEN
    camera.return_to_shooting()
