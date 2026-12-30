"""The shooting display Focal draws is the one stock draws.

Focal replays the items stock laid out (lib/osd-capture) while it covers the
display, and stock draws them itself through a half-press, a shot and any
frame Focal cannot draw. A switch between the two must not show, so each guide
holds one shooting state, has stock and then Focal draw it, and compares the
pixels of what reached the panel.

HUD LAYOUT's PHONE places are not a difference: they move stock's own packets,
so both draw them. An intended difference of Focal's goes in INTENDED with its
reason."""
import struct

import numpy as np
from PIL import Image

from decomp.mods.focalized_ui.walkthroughs._osd_frame import INFO, INFORMATION_OFF, STANDARD, copied_lists, published
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_capability, needs_linked, needs_stock
from tools.walkthroughs.live_view_displays import eye_sensor
from tools.walkthroughs.progress import TICKS_PER_SECOND
from tools.walkthroughs.target import stock_setting_ids

# A pixel differs when a channel is this many levels off. Artwork's antialiased
# edges may be up to half a coverage step apart: stock fills the path at its
# place, Focal in an atlas cell.
LEVELS = 64
# Of an item's pixels, how many may differ; a one-pixel shift, another size or
# a stretched cell changes several times more (tests/test_rec_matches_stock.py).
SHARE, FLOOR = .04, 12
# Tries at a state in which nothing blinks or times out.
ATTEMPTS = 4
# Item identifier or 'text' -> why Focal draws it otherwise. None today.
INTENDED = {}

BATTERY_ARTWORK = range(0xff000075, 0xff00007b)
COLUMN_STATE = 'setting_override_flags:ov48u_override_column_state'
BATTERY_LEVEL = 0x1c0  # ov48u_override_column_state.column
# Focal replays stock's shooting display in this build.
LINKED = ('Focalized_stockDisplayShown', 'FM_osdCaptureClient', 'FM_FocalHost_changed')


def held_still(stock, again):
    """Stock drew the same frame before and after Focal's: nothing blinked or timed out between."""
    return int((np.abs(stock.astype(int) - again).max(axis=2) > LEVELS).sum()) <= FLOOR


def differences(stock, focal, items):
    """[(item, differing pixels, allowed)] past the limit.

    Differing pixels no item covers are reported as item 'elsewhere'."""
    wrong = np.abs(stock.astype(int) - focal).max(axis=2) > LEVELS
    covered, found = np.zeros(wrong.shape, bool), []
    for item in items:
        left, top = max(item['x'], 0), max(item['y'], 0)
        part = slice(top, item['y'] + item['height']), slice(left, item['x'] + item['width'])
        covered[part] = True
        name = 'text' if 'text' in item else item['identifier']
        count, allowed = int(wrong[part].sum()), max(FLOOR, int(SHARE * item['width'] * item['height']))
        if count > allowed and name not in INTENDED:
            found.append((name, count, allowed))
    outside = int((wrong & ~covered).sum())
    return found + ([('elsewhere', outside, 0)] if outside else [])


def _wait(camera, ms):
    camera.advance_ticks(ms * TICKS_PER_SECOND // 1000)


def _guest(camera, name, *args):
    from emulator.testbed.guest_calls import guest_call
    return guest_call(camera.board, camera.symbols[name], *args) & 0xffffffff


def _store(camera, address, value):
    """Set a word as the camera's own code does: a write into RAM from outside would leave
    the processor's cached copy stale."""
    now, new = camera.word(address), value & 0xffffffff
    for index, (before, after) in enumerate(zip(struct.pack('<I', now), struct.pack('<I', new))):
        if before != after:
            _guest(camera, 'memset', address + index, after, 1)


def _held_by(camera, stock):
    return camera.focalized_ui_display.owns_display(camera.board) != stock


def _give(camera, generation):
    """Leave this frame of stock's to stock, or none: Focal draws what it can."""
    _store(camera, camera.symbols['incomplete_generation'], generation)
    _guest(camera, 'FM_FocalHost_changed')
    _guest(camera, 'playback_post_event_41e9', 2)


def _hand_to(camera, stock):
    """Have stock draw the display, as when Focal finds no paint set for a frame, or Focal again.

    A blinking item publishes a new frame, so stock's turn names each new one."""
    for _ in range(20):
        _give(camera, published(camera)[0] if stock else 0)
        # The INFO histogram publishes about every 200 ms, so look more often and name its new frame
        # for stock's turn. Focal's layout takes longer than that: asking again would restart it.
        for _ in range(5 if stock else 50):
            _wait(camera, 20)
            if _held_by(camera, stock):
                _wait(camera, 60)  # its frame reaches the panel
                if _held_by(camera, stock):
                    return
    raise AssertionError(f'{"Stock" if stock else "Focal"} never drew the display')


def _frame(camera, display, stock, path):
    _hand_to(camera, stock)
    listed = copied_lists(camera)
    pixels = camera.board.scanout(display).rgb.copy()
    assert _held_by(camera, stock), 'the display changed hands'
    Image.fromarray(pixels).save(path)
    return pixels, listed


def _compare(camera, guide, state, *, viewfinder=False, message=False):
    """Fail unless Focal's frame of the state on screen is stock's.

    Only a state stock itself did not hold still (a blink, a clock's minute)
    is tried again, and `message` says stock must be showing one each time: a
    warning that timed out is not a match."""
    display = 0 if viewfinder else camera.osd_memory.lcd_instance()
    name = 'rec-' + ''.join(c if c.isalnum() else '-' for c in state)
    path = lambda kind: camera.output / f'{name}-{kind}.png'
    found = None
    try:
        for _ in range(ATTEMPTS):
            stock, before = _frame(camera, display, True, path('stock'))
            focal, listed = _frame(camera, display, False, path('focal'))
            texts = before['texts'], listed['texts']
            assert not message or all(texts), (state, 'stock\'s message left before it was compared', texts, found)
            found = differences(stock, focal, listed['objects'])
            if not found:
                break
            again, _ = _frame(camera, display, True, path('again'))
            if held_still(stock, again):
                break
    finally:
        _hand_to(camera, False)
    guide.report.setdefault('rec_matches_stock', []).append(
        dict(state=state, items=len(listed['objects']), texts=texts[0], differences=found))
    assert not found, (state, found)
    return listed['objects']


def _start(camera):
    camera.return_to_shooting()
    _wait(camera, 6000)  # the date and any start-up message leave


def _display_mode(camera, wanted):
    mode = lambda: camera.word(camera.symbols['ui_input_settings'] + 0xf0)
    for _ in range(6):
        if mode() == wanted:
            _wait(camera, 500)
            return
        before = mode()
        camera.press('back')
        camera.wait_until(lambda: mode() != before, 'the next DISP mode')
        _wait(camera, 300)
    raise AssertionError(('no display mode', wanted))


@needs_linked(*LINKED)
@walkthrough('Shooting display: Focal matches stock in each DISP mode and exposure mode', role='test',
             feature='focalized_ui')
def exposure_and_display_modes(camera, guide):
    _start(camera)

    def dial(control, position):
        camera.set_input(control, 'position', position=position, edge=True)
        _wait(camera, 1200)

    for name, shutter, aperture in (('P', 'A', 'A'), ('S', '250', 'A'), ('A', 'A', '5.6'), ('M', '250', '5.6')):
        with guide.step(f'Exposure mode {name}'):
            dial('shutter_speed_dial', shutter)
            dial('aperture_ring', aperture)
            for mode, label in ((STANDARD, 'standard'), (INFO, 'INFO')):
                _display_mode(camera, mode)
                _compare(camera, guide, f'{name} {label}')
    dial('shutter_speed_dial', 'A')
    dial('aperture_ring', 'A')
    with guide.step('Information off'):
        _display_mode(camera, INFORMATION_OFF)
        # Stock lists no items, so Focal need not take the display: whoever has it shows bare live view.
        display = camera.osd_memory.lcd_instance()
        stock, listed = _frame(camera, display, True, camera.output / 'rec-information-off-stock.png')
        assert not listed['objects'], listed
        _give(camera, 0)
        _wait(camera, 1000)
        found = differences(stock, camera.board.scanout(display).rgb, [])
        assert not found, found
    _display_mode(camera, STANDARD)
    for position in ('+2', '−2', '1/3', '0'):
        with guide.step(f'Exposure compensation {position}'):
            dial('exposure_compensation_dial', position)
            _compare(camera, guide, f'exposure compensation {position}')


SETTINGS = (('SELFTIMER', (1, 2)), ('QUALITY', (0, 1, 2, 3, 4)), ('PIXEL', (0, 3, 6)), ('WB', (1, 4)),
            ('PHOTOMETRYMODE', (1, 2)), ('DRANGE', (2, 3)), ('FLASH', (1, 3)), ('FACEDETECT', (1,)))


@needs_linked(*LINKED)
@walkthrough('Shooting display: Focal matches stock for each shooting setting', role='test', feature='focalized_ui')
def shooting_settings(camera, guide):
    ids = stock_setting_ids(camera.catalog.firmware_id)
    _start(camera)
    _display_mode(camera, STANDARD)
    changed = {}
    for name, values in SETTINGS:
        setting = ids[f'UI_SETP_{name}']
        original = _guest(camera, 'ui_setting_current_value', setting)
        with guide.step(name):
            drawn = set()
            for value in values:
                _guest(camera, 'ui_apply_setting', setting, value)
                _wait(camera, 300)
                items = _compare(camera, guide, f'{name} {value}')
                drawn.add(tuple(sorted((i['identifier'], i['x'], i['y']) for i in items)))
            _guest(camera, 'ui_apply_setting', setting, original)
            changed[name] = len(drawn)
    guide.report['rec_settings_drawn'] = changed


@needs_linked(*LINKED)
@walkthrough('Shooting display: Focal matches stock for every film simulation', role='test', feature='focalized_ui')
def film_simulations(camera, guide):
    setting = stock_setting_ids(camera.catalog.firmware_id)['UI_SETP_FILM_SIM']
    _start(camera)
    _display_mode(camera, STANDARD)
    for film in range(0, 24):
        with guide.step(f'Film simulation value {film}'):
            _guest(camera, 'ui_apply_setting', setting, film)
            _wait(camera, 300)
            _compare(camera, guide, f'film {film}')


@needs_linked(*LINKED)
@walkthrough('Shooting display: Focal matches stock at each battery level', role='test', feature='focalized_ui')
def battery_levels(camera, guide):
    _start(camera)
    _display_mode(camera, STANDARD)
    # The view is one of stock's overlay states.
    state = camera.word(camera.symbols[COLUMN_STATE])
    drawn = []
    for level in range(4):
        with guide.step(f'Battery level {level}'):
            _store(camera, state + BATTERY_LEVEL, level)
            items = _compare(camera, guide, f'battery {level}')
            drawn.append([i['identifier'] for i in items if int(i['identifier'], 16) in BATTERY_ARTWORK])
    assert all(len(row) == 1 for row in drawn) and len({row[0] for row in drawn}) == 3, drawn


@needs_linked(*LINKED)
@needs_capability('control:focus_mode_selector')
@walkthrough('Shooting display: Focal matches stock in each focus mode, with its MF guide', role='test',
             feature='focalized_ui')
def focus_modes(camera, guide):
    _start(camera)
    _display_mode(camera, STANDARD)
    for mode in ('afc', 'afs', 'mf'):
        with guide.step(f'Focus mode {mode}'):
            camera.set_focus_mode(mode)
            _wait(camera, 500)
            _compare(camera, guide, f'focus {mode}')


@needs_linked(*LINKED)
@walkthrough('Shooting display: Focal matches stock\'s missing SD card warning', role='test', feature='focalized_ui')
def missing_sd_card(camera, guide):
    with guide.fixture('Turn POWER off, take the SD card out and turn it on'):
        camera.power_cycle(card_present=False)
    camera.return_to_shooting()
    camera.wait_until(lambda: copied_lists(camera)['texts'], 'stock\'s warning', seconds=20)
    with guide.step('The warning'):
        _compare(camera, guide, 'missing SD card', message=True)


@needs_capability('viewfinder')
@needs_stock('usb_debug_event_name_callback')
@needs_linked(*LINKED)
@walkthrough('Shooting display: Focal matches stock in the viewfinder', role='test', feature='focalized_ui')
def viewfinder(camera, guide):
    _start(camera)
    eye_sensor(camera, True)
    try:
        _wait(camera, 2500)
        width, height = camera.osd_memory.canvas_size(0)
        assert (width, height) != (720, 480), 'The viewfinder is not a display of its own'
        with guide.step('Autofocus'):
            items = _compare(camera, guide, 'viewfinder', viewfinder=True)
        # A place on the LCD is not one here: HUD LAYOUT moved the film icon off the screen.
        off = [i for i in items if i['x'] >= width or i['y'] >= height]
        assert not off, off
        camera.set_focus_mode('mf')
        _wait(camera, 500)
        with guide.step('Manual focus'):
            _compare(camera, guide, 'viewfinder focus mf', viewfinder=True)
    finally:
        eye_sensor(camera, False)
