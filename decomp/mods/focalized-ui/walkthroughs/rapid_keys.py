"""Fast native key presses stay in the Focalized UI menu."""
from emulator.testbed.guest_calls import guest_call
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs, needs_stock
from tools.walkthroughs.menu_style import ITEM, choose, choices

from .menu_walk import _press_camera_contact

FUJIMOD = 5
BURSTS = 3
PRESSES = 12
# A thumb rocking on the selector, then long runs that scroll the list and wrap.
USB_BURSTS = (('UP', 'DOWN') * 8, ('DOWN',) * 16, ('UP', 'UP', 'DOWN', 'DOWN') * 4, ('DOWN',) * 30)


def _counters(camera):
    return {name: camera.word(name) for name in (
        'Focalized_sessionPhase', 'FM_FocalHost_inputOverflowCount',
        'FM_FocalHost_inputDeclinedCount', 'FM_FocalHost_inputDroppedCount')
        if name in camera.symbols}


def _burst(camera, keys):
    """Each press and release returns once stock's debounce accepted it; no
    frame, layout or screenshot is awaited between keys, as a finger does."""
    with camera.guide.action(navigation=True, capture=False):
        for key in keys:
            control = camera._key_control(key)
            camera.set_input(control, 'pressed', edge=True)
            camera.set_input(control, 'released', edge=False)
        camera.input_index = None


def _usb_burst(camera, keys):
    """Stock's USB debug key lines ("UP ON", "UP OFF"), as the camera job
    focal_fast_keys sends them: every press and release reaches stock's queue
    before the UI task runs again, with no debounce between keys. The words
    go just below the scanner-context stub, in the mod region's unused tail."""
    text = camera.board.scoped_scanner_context[0] - 0x40
    for key in keys:
        for value in ('ON', 'OFF'):
            camera.board.write_memory(text, key.encode() + b'\0' + value.encode() + b'\0')
            assert guest_call(camera.board, camera.symbols['usb_debug_event_name_callback'],
                              text, text + len(key) + 1, 0, timeout_instructions=400_000_000), key


def _settle(camera):
    ui = camera.focalized_ui_menu
    camera.wait_until(lambda: not ui.open(camera.board) or (
        ui.laid_out(camera.board) and ui.describe(camera.board) is not None
        and camera.render_probe()['ui_idle']), 'menu settles after fast keys', seconds=15)


def _open_fujimod_menu(camera, guide):
    if FUJIMOD in choices(camera):
        choose(camera, guide, FUJIMOD)
    camera.return_to_shooting()
    ui = camera.focalized_ui_menu
    _press_camera_contact(camera, 'menu')
    camera.wait_until(lambda: ui.open(camera.board) and ui.describe(camera.board) is not None,
                      'FUJIMOD menu opens', seconds=15)
    return ui


def _stays_open(camera, ui):
    counters = _counters(camera)
    assert ui.open(camera.board), counters
    assert camera.focalized_ui_display.owns_display(camera.board), counters
    assert counters.get('FM_FocalHost_inputDeclinedCount', 0) == 0, counters


def _reopens(camera, guide, ui):
    camera.return_to_shooting()
    _press_camera_contact(camera, 'menu')
    camera.wait_until(lambda: ui.open(camera.board) or camera.menu_is_open(), 'a menu opens',
                      seconds=15)
    with guide.step('MENU/OK opens the FUJIMOD menu again'):
        assert ui.open(camera.board), _counters(camera)
    camera.return_to_shooting()


@needs(ITEM)
@walkthrough('Fast UP and DOWN stay in the FUJIMOD menu', role='test')
def fast_up_down(camera, guide):
    ui = _open_fujimod_menu(camera, guide)
    pattern = ('up', 'down', 'down', 'up')
    for burst in range(BURSTS):
        _burst(camera, [pattern[i % len(pattern)] for i in range(PRESSES)] + ['down'] * (burst + 1))
        _settle(camera)
        with guide.step(f'Fast UP/DOWN burst {burst + 1} stays in the FUJIMOD menu'):
            _stays_open(camera, ui)
    _reopens(camera, guide, ui)


@needs_stock('usb_debug_event_name_callback')
@needs(ITEM)
@walkthrough('USB UP and DOWN bursts stay in the FUJIMOD menu', role='test')
def usb_burst(camera, guide):
    ui = _open_fujimod_menu(camera, guide)
    for index, keys in enumerate(USB_BURSTS):
        before = ui.snapshot(camera.board).focused
        _usb_burst(camera, keys)
        _settle(camera)
        with guide.step(f'USB UP/DOWN burst {index + 1} stays in the FUJIMOD menu'):
            _stays_open(camera, ui)
            if len(set(keys)) == 1:
                assert ui.snapshot(camera.board).focused != before, _counters(camera)
    _reopens(camera, guide, ui)
