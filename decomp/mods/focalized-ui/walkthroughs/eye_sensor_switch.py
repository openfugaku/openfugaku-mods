"""DISP/BACK while the eye sensor moves the open menu to the viewfinder.

Focal draws the open menu in the viewfinder too, so the switch keeps it
open. DISP/BACK at any moment of the switch, including while stock takes no
keys (about 350 ms after it), leaves the menu for stock's shooting display.

The switch is stock's own: a camera's USB debug key line "EYE_SEN ON" reaches
usb_debug_event_name_callback(key, value, 0), the callback a USB debug connect
installs as ui_debug_key_callback. The emulator has no USB connect, so the
guide calls that callback with the parsed words."""
from emulator.viewer.shutter import TICKS_PER_SECOND
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs import spare_scratch
from tools.walkthroughs.applicability import needs_capability, needs_linked, needs_stock

# Stock takes keys again about 350 ms after the switch.
DELAYS_MS = (0, 150, 300, 350, 400, 450, 500, 800, 1200, 1600)
# (ms from the menu opening to the switch, ms from the switch to DISP/BACK).
# The first switch, as the menu opens, shows Focal while stock fills the
# viewfinder with one color.
CASES = ((0, DELAYS_MS[-1]),) + tuple((500, delay) for delay in DELAYS_MS)
SETTLED_MS = 1500
CLOSED, OPEN = 0, 2
SHOOTING = 2
STATE_BYTES = 24


def _guest(camera, name, *arguments):
    from emulator.testbed.guest_calls import guest_call
    return guest_call(camera.board, camera.symbols[name], *arguments) & 0xffffffff


def _wait_ms(camera, ms):
    camera.advance_ticks(ms * TICKS_PER_SECOND // 1000)


def _eye_sensor(camera, scratch, value):
    words = b'EYE_SEN\0' + value.encode() + b'\0'
    camera.board.write_memory(scratch, words, 0)
    _guest(camera, 'usb_debug_event_name_callback', scratch, scratch + len('EYE_SEN') + 1, 0)


def _screen(camera, scratch):
    _guest(camera, 'Focalized_stockClassify', scratch)
    return camera.word(scratch)


def _back(camera):
    contacts = camera._contacts()
    key = camera._key_control('back')
    with camera.guide.action(capture=False):
        with camera._input():
            camera.input_index = camera.guide.input(key, True, camera._seconds())
            contacts.press(key, deadline=camera.board.virtual_ticks + 36_000_000)
            _wait_ms(camera, 100)
            contacts.release(key, deadline=camera.board.virtual_ticks + 36_000_000)
            camera.guide.input(key, False, camera._seconds())


@needs_capability('viewfinder')
@needs_stock('usb_debug_event_name_callback')
@needs_linked('Focalized_stockClassify', 'Focalized_sessionPhase', 'FM_FocalDisplayStatus')
@walkthrough('DISP/BACK during the switch to the viewfinder leaves the menu', role='test',
             feature='focalized_ui')
def back_during_viewfinder_switch(camera, guide):
    scratch = spare_scratch.reserve(camera, STATE_BYTES)
    assert scratch, 'no scratch memory for the debug words'
    phase = lambda: camera.word(camera.symbols['Focalized_sessionPhase'])
    # FM_FocalDisplayStatus.failure: the last error, signed.
    failure = lambda: (camera.word(camera.symbols['FM_FocalDisplayStatus'] + 20) ^ 1 << 31) - (1 << 31)
    failure_before = failure()
    stuck, failed, viewfinder_phase = [], [], []
    try:
        for opened_ms, delay in CASES:
            camera.press_and_wait('menu', lambda: phase() == OPEN, 'Focalized UI menu', seconds=5)
            _wait_ms(camera, opened_ms)
            _eye_sensor(camera, scratch, 'ON')
            _wait_ms(camera, delay)
            # No capture while the viewfinder shows: captures read the LCD.
            if delay == DELAYS_MS[-1]:
                viewfinder_phase.append(phase())
            if failure() != failure_before and not failed:
                failed.append((opened_ms, delay, failure()))
            _back(camera)
            _wait_ms(camera, SETTLED_MS)
            screen = _screen(camera, scratch)
            if (phase(), screen) != (CLOSED, SHOOTING):
                stuck.append((delay, phase(), screen))
                # A second BACK closes a menu left open.
                _back(camera)
                _wait_ms(camera, SETTLED_MS)
            _eye_sensor(camera, scratch, 'OFF')
            _wait_ms(camera, 1000)
            if _screen(camera, scratch) != SHOOTING:
                stuck.append((delay, 'the LCD stays off shooting'))
                break
        guide.report['stuck'] = stuck
        with guide.step('Nothing failed while the switch ran'):
            assert not failed, ('(opened ms, delay ms, FM_FocalDisplayStatus failure)', failed)
        with guide.step('The viewfinder kept the Focalized UI menu open'):
            assert viewfinder_phase == [OPEN, OPEN], viewfinder_phase
        with guide.step('DISP/BACK at every moment of the switch returns to shooting'):
            assert not stuck, ('(delay ms, session phase, stock screen) after DISP/BACK', stuck)
    finally:
        spare_scratch.release(camera, scratch)
