"""EYE SENSOR DELAY on the X30 eye sensor, with VIEW MODE at its stock EYE SENSOR.

The eye is the sensor's detect bit: byte 1 bit 0 of the two-byte status the
eye-sensor task reads from its I2C register/status target (control bus 0). The emulator models that bit as a host input;
the stock task polls it every
100 ms and posts KEY_EYE_SENSOR on its own. LCD or EVF is stock's display mode
word, the one its LCD/EVF setter stores: X30 0x00900dec ("$INPUT eLcdEvfMode"
trace), byte-checked against its pinned hash
and decoded from its instructions below.
"""
from tools.walkthroughs.card_json import card_json
from hashlib import sha256

from fujimod.walkthroughs import ref, walkthrough
from emulator.viewer.shutter import TICKS_PER_SECOND
from tools.emulator.prepare.card import CardFiles
from tools.walkthroughs.live_view_displays import eye_at_finder
from tools.walkthroughs.navigation import select_value

SETTING = ref(menu='eye_sensor_delay_item')
OFF, SHORT, LONG = 0, 1, 2
LCD, EVF = 0, 1
# X30 1.03 ui_input_set_lcd_evf_mode (0x00900dec-0x00900e77); the generator does not locate it.
LCD_EVF_SETTER = 0x00900dec
LCD_EVF_SETTER_BYTES = 0x8c
LCD_EVF_SETTER_SHA256 = '3bf879785f869fc5d83daa503922ad3ae4102f303adfbc05d38fd337748942a9'


def _bits(word, shift, width):
    return (word >> shift) & ((1 << width) - 1)


def display_mode_address(camera):
    """Address the stock LCD/EVF setter stores its argument to.

    Its body: movw r3,#lo; movt r3,#hi; ... str r4,[r3,#imm] (r4 holds the
    new mode), with the same field read earlier by ldr r0,[r3,#imm]."""
    assert camera.inventory.manifest['target'] == 'x30-103'
    words = [camera.word(LCD_EVF_SETTER + 4 * i) for i in range(LCD_EVF_SETTER_BYTES // 4)]
    body = b''.join(word.to_bytes(4, 'little') for word in words)
    assert sha256(body).hexdigest() == LCD_EVF_SETTER_SHA256, 'LCD/EVF setter bytes differ'
    base = None
    loads, stores = set(), []
    for word in words:
        if word & 0x0ff0f000 == 0x03003000:          # movw r3
            base = _bits(word, 16, 4) << 12 | _bits(word, 0, 12)
        elif word & 0x0ff0f000 == 0x03403000 and base is not None:   # movt r3
            base |= (_bits(word, 16, 4) << 12 | _bits(word, 0, 12)) << 16
        elif word & 0x0ffff000 == 0x05930000 and base is not None:    # ldr r0,[r3,#imm]
            loads.add(base + (word & 0xfff))
        elif word & 0x0ffff000 == 0x05834000 and base is not None:    # str r4,[r3,#imm]
            stores.append(base + (word & 0xfff))
    assert len(stores) == 1 and stores[0] in loads, ('LCD/EVF setter shape', loads, stores)
    return stores[0]


def display(camera):
    return camera.word(display_mode_address(camera))


def _run(camera, seconds, label, until=None):
    """Advance guest time; stop early once `until()` holds. Returns its value."""
    end = camera.board.virtual_ticks + round(seconds * TICKS_PER_SECOND)
    seen = {}

    def done():
        if until is not None and until():
            seen['hit'] = camera.board.virtual_ticks
            return True
        return camera.board.virtual_ticks >= end
    camera.wait_until(done, label, seconds=seconds + 1, until_tick=end)
    return seen.get('hit')


def _counters(camera):
    return {name: camera.word('FM_InputEye_' + name)
            for name in ('presses', 'held', 'sent', 'dropped', 'releases')}


def _delta(camera, before):
    after = _counters(camera)
    return {name: after[name] - before[name] for name in after}


def _choose(camera, guide, value, label):
    camera.return_to_shooting()
    camera.open_menu_item(SETTING)
    with guide.step(f'Choose {label}'):
        select_value(camera, value)
    camera.press('menu')
    assert camera.word('FM_EyeSensorDelay_choice') == value
    # MOVIE SET-UP lesson (X30BitrateMenu2): BACK from a mod row must leave
    # the menu like a stock row does, not stick one level up.
    for presses in range(1, 4):
        camera.press('back', navigation=True, capture=False)
        if camera._shooting_return_ready():
            break
    assert camera._shooting_return_ready(), 'BACK from EYE SENSOR DELAY did not return to shooting'
    guide.report['back_presses_to_shooting'] = presses
    assert presses <= 2, ('BACK from EYE SENSOR DELAY needed', presses)


def _settings_value(camera):
    media = CardFiles.for_board(camera.board)
    if media.state()['busy']:
        return None
    tree = media.tree()
    try:
        return card_json(media.read('FUJIMOD/SETTINGS.JSN', revision=tree['revision'])).get('eye_sensor_delay')
    except (KeyError, FileNotFoundError, ValueError):
        return None


@walkthrough('A 0.1 s glance at the eye sensor keeps the LCD', role='test', feature='eye_sensor_delay')
def glance(camera, guide):
    assert camera.word('FM_EyeSensorDelay_choice') == SHORT
    assert display(camera) == LCD
    before = _counters(camera)
    with guide.step('Hold the camera to your eye for 0.1 s'):
        eye_at_finder(camera, True)
        evf = _run(camera, 0.1, 'eye at the sensor', until=lambda: display(camera) == EVF)
        eye_at_finder(camera, False)
        evf = evf or _run(camera, 0.5, 'eye away', until=lambda: display(camera) == EVF)
    delta = _delta(camera, before)
    guide.report['eye_sensor_delay'] = delta
    assert evf is None, 'The EVF took over for a 0.1 s eye'
    assert display(camera) == LCD
    assert delta['presses'] == 1 and delta['held'] == 1 and delta['dropped'] == 1, delta
    assert delta['sent'] == 0, delta


@walkthrough('A steady eye switches to the EVF at 0.3 SEC; taking it away returns to the LCD at once',
             role='test', feature='eye_sensor_delay')
def steady_eye(camera, guide):
    assert camera.word('FM_EyeSensorDelay_choice') == SHORT
    before = _counters(camera)
    start = camera.board.virtual_ticks
    with guide.step('Hold the camera to your eye for 0.5 s'):
        eye_at_finder(camera, True)
        evf = _run(camera, 0.5, 'eye at the sensor', until=lambda: display(camera) == EVF)
    assert evf is not None, 'The EVF never took over for a 0.5 s eye'
    waited = (evf - start) / TICKS_PER_SECOND
    guide.report['evf_after_seconds'] = waited
    # Stock samples every 100 ms; the delay adds 0.3 s after that sample.
    assert 0.3 <= waited <= 0.5, waited
    away = camera.board.virtual_ticks
    with guide.step('Take the camera from your eye'):
        eye_at_finder(camera, False)
        lcd = _run(camera, 0.5, 'eye away', until=lambda: display(camera) == LCD)
    assert lcd is not None, 'The LCD did not come back'
    back = (lcd - away) / TICKS_PER_SECOND
    guide.report['lcd_after_seconds'] = back
    # One stock 100 ms sample and its UI dispatch: stock-fast.
    assert back <= 0.2, back
    delta = _delta(camera, before)
    guide.report['eye_sensor_delay'] = delta
    assert delta == dict(presses=1, held=1, sent=1, dropped=0, releases=1), delta


@walkthrough('EYE SENSOR DELAY OFF: a 0.1 s glance switches to the EVF like stock',
             role='test', feature='eye_sensor_delay')
def off_is_stock(camera, guide):
    _choose(camera, guide, OFF, 'OFF')
    assert display(camera) == LCD
    before = _counters(camera)
    start = camera.board.virtual_ticks
    with guide.step('Hold the camera to your eye for 0.1 s'):
        eye_at_finder(camera, True)
        evf = _run(camera, 0.1, 'eye at the sensor', until=lambda: display(camera) == EVF)
        eye_at_finder(camera, False)
        evf = evf or _run(camera, 0.2, 'eye away', until=lambda: display(camera) == EVF)
    assert evf is not None, 'OFF: stock did not switch to the EVF'
    guide.report['evf_after_seconds'] = (evf - start) / TICKS_PER_SECOND
    lcd = _run(camera, 0.5, 'eye away', until=lambda: display(camera) == LCD)
    assert lcd is not None, 'OFF: the LCD did not come back'
    delta = _delta(camera, before)
    guide.report['eye_sensor_delay'] = delta
    assert delta['held'] == 0 and delta['sent'] == 0 and delta['presses'] == 1, delta


@walkthrough('EYE SENSOR DELAY is kept when the camera is turned off and on',
             role='test', feature='eye_sensor_delay')
def persists(camera, guide):
    _choose(camera, guide, LONG, '0.6 SEC')
    camera.wait_until(lambda: _settings_value(camera) == {'delay': '0.6sec'},
                      'EYE SENSOR DELAY saved to the card', seconds=10)
    with guide.fixture('Turn POWER off and on'):
        camera.power_cycle()
    camera.return_to_shooting()
    camera.wait_until(lambda: camera.word('FM_EyeSensorDelay_choice') == LONG,
                      'EYE SENSOR DELAY read back from the card', seconds=10)
    camera.open_menu_item(SETTING)
    with guide.step('EYE SENSOR DELAY is still 0.6 SEC'):
        assert camera.menu()['selected_item']['value'] == LONG
    camera.return_to_shooting()
