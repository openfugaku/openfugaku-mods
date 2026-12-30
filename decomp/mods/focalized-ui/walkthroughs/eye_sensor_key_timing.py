"""MENU and Q pressed just after the eye sensor switches between the LCD and
the viewfinder open in MENU STYLE FUJIMOD wherever they open in MENU STYLE
STOCK (release finding P0-5b).

The switch is stock's own, driven as in eye_sensor_switch.py: the USB debug
key callback with "EYE_SEN ON" or "OFF". Each case presses the key, held
100 ms, at each offset after the switch, first in MENU STYLE STOCK and then in
FUJIMOD, both chosen through MENU STYLE. Stock itself takes no MENU or Q for a
while after a switch, so the check is parity with stock, not an open at every
offset.

The key closes at its offset, as a finger does, without waiting for stock's
input readiness. That wait held each press back to the end of the switch,
about 400 ms, so the old cases passed while the X-E2S camera
lost 8 of 8 MENU and Q presses 100-300 ms after the switch to the viewfinder.

X-E2S camera runs (presses timed on the camera's clock from Focal's switch start)
found the same parity: both styles lost MENU and Q at +100 and +300 ms in both
directions (STOCK Q at the LCD +300 ms: 3 of 3 lost) and opened them at
+600 ms; FujiMod never lost a key stock opened.

Q was once lost for about 400 ms after each switch, and
once Q had been open in the viewfinder the page artwork atlas's full entry table
failed the Focal runtime (FM_FOCAL_ERROR_VECTOR_PREPARE) at the next
switch, taking MENU with it."""
from emulator.viewer.shutter import TICKS_PER_SECOND
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs import spare_scratch
from tools.walkthroughs import menu_style
from tools.walkthroughs.applicability import needs, needs_capability, needs_linked, needs_stock

OFFSETS_MS = (50, 150, 250, 400, 600)
HOLD_MS = 100
SETTLED_MS = 1200
CLOSED, OPEN = 0, 2
SHOOTING = 2
STOCK_STYLE, FUJIMOD_STYLE = 0, 5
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


def _press_after_switch(camera, scratch, key_name, offset_ms, eye_value):
    contacts = camera._contacts()
    key = camera._key_control(key_name)
    with camera.guide.action(capture=False):
        with camera._input():
            _eye_sensor(camera, scratch, eye_value)
            _wait_ms(camera, offset_ms)
            camera.input_index = camera.guide.input(key, True, camera._seconds())
            contacts.press(key, deadline=camera.board.virtual_ticks + 36_000_000, wait_ready=False)
            _wait_ms(camera, HOLD_MS)
            contacts.release(key, deadline=camera.board.virtual_ticks + 36_000_000)
            camera.guide.input(key, False, camera._seconds())


def _close(camera, scratch, phase):
    for _ in range(4):
        if phase() == CLOSED and _screen(camera, scratch) == SHOOTING:
            return True
        camera.press('back', capture=False)
        _wait_ms(camera, 800)
    return phase() == CLOSED and _screen(camera, scratch) == SHOOTING


def _opened(camera, scratch, phase, style):
    """FUJIMOD: Focal's session opened. STOCK: stock left its shooting screen for its menu or Q."""
    if style == FUJIMOD_STYLE:
        return phase() == OPEN
    return phase() == CLOSED and _screen(camera, scratch) != SHOOTING


def _sweep(camera, scratch, phase, key_name, direction, style, after_viewfinder_q):
    """The offsets at which `key_name` opened after the switch in `style`."""
    start, switch = ('OFF', 'ON') if direction == 'lcd_to_evf' else ('ON', 'OFF')
    opened = []
    camera.return_to_shooting()
    for offset in OFFSETS_MS:
        if after_viewfinder_q:
            _eye_sensor(camera, scratch, 'ON')
            _wait_ms(camera, SETTLED_MS)
            assert _close(camera, scratch, phase), ('not on shooting', offset)
            camera.press('q', capture=False)
            _wait_ms(camera, SETTLED_MS)
            assert phase() == OPEN, ('Q did not open in the viewfinder', offset)
            assert _close(camera, scratch, phase), ('Q did not close', offset)
        _eye_sensor(camera, scratch, start)
        _wait_ms(camera, SETTLED_MS)
        assert _close(camera, scratch, phase), ('not on shooting', offset)
        _press_after_switch(camera, scratch, key_name, offset, switch)
        _wait_ms(camera, SETTLED_MS)
        if _opened(camera, scratch, phase, style):
            opened.append(offset)
        assert _close(camera, scratch, phase), ('did not close', offset)
    _eye_sensor(camera, scratch, 'OFF')
    _wait_ms(camera, SETTLED_MS)
    return opened


def _parity(camera, guide, key_name, direction, after_viewfinder_q):
    scratch = spare_scratch.reserve(camera, STATE_BYTES)
    assert scratch, 'no scratch memory for the debug words'
    phase = lambda: camera.word(camera.symbols['Focalized_sessionPhase'])
    # FM_FocalDisplayStatus.failure: the last error, signed.
    failure = lambda: (camera.word(camera.symbols['FM_FocalDisplayStatus'] + 20) ^ 1 << 31) - (1 << 31)
    try:
        menu_style.switch(camera, guide, STOCK_STYLE)
        stock = _sweep(camera, scratch, phase, key_name, direction, STOCK_STYLE, False)
        menu_style.switch(camera, guide, FUJIMOD_STYLE)
        failure_before = failure()
        fujimod = _sweep(camera, scratch, phase, key_name, direction, FUJIMOD_STYLE, after_viewfinder_q)
    finally:
        spare_scratch.release(camera, scratch)
    guide.report.update(stock_opened=stock, fujimod_opened=fujimod)
    with guide.step('Focal did not fail during the switches'):
        assert failure() == failure_before, ('FM_FocalDisplayStatus failure', failure())
    with guide.step(f'{key_name.upper()} opens in FUJIMOD wherever it opens in STOCK'):
        assert stock, ('STOCK opened at no offset: the sweep shows nothing', OFFSETS_MS)
        assert set(stock) <= set(fujimod), ('ms after the switch: STOCK, FUJIMOD', stock, fujimod)


def _case(key_name, direction, after_viewfinder_q=False):
    def run(camera, guide):
        _parity(camera, guide, key_name, direction, after_viewfinder_q)
    name = f'{key_name}_{direction}' + ('_after_viewfinder_q' if after_viewfinder_q else '')
    run.__name__ = run.__qualname__ = name
    words = direction.replace('_to_', ' to ').upper()
    title = f'{key_name.upper()} just after the {words} switch opens as in STOCK' + (
        ', after Q was used in the viewfinder' if after_viewfinder_q else '')
    run = walkthrough(title, role='test', feature='focalized_ui')(run)
    run = needs_linked('Focalized_stockClassify', 'Focalized_sessionPhase', 'FM_FocalDisplayStatus')(run)
    run = needs_stock('usb_debug_event_name_callback')(run)
    run = needs(menu_style.ITEM, 'STOCK')(run)
    return needs_capability('viewfinder')(run)


menu_lcd_to_evf = _case('menu', 'lcd_to_evf')
menu_evf_to_lcd = _case('menu', 'evf_to_lcd')
q_lcd_to_evf = _case('q', 'lcd_to_evf')
q_evf_to_lcd = _case('q', 'evf_to_lcd')
menu_lcd_to_evf_after_viewfinder_q = _case('menu', 'lcd_to_evf', True)
