"""TONE CURVE hero on a 24 MP X-Processor Pro body (X-T20, X-T2): every value of both axes on the
screen, the last kept with MENU/OK, then a photograph whose Fujifilm maker note records the kept
HIGHLIGHT TONE and SHADOW TONE, reviewed in playback."""
import struct
from io import BytesIO

from PIL import Image

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import still_capture_inputs

from . import screen

# Every value once, both axes per value, ending on the one the photograph keeps.
VALUES = (4, 3, 2, 1, 0, -1, -2)
# Fujifilm maker note tags (signed 32-bit): ShadowTone 0x1040, HighlightTone 0x1041, in sixteenths
# of a step with the sign reversed (+2 is -32, -2 is 32).
SHADOW_TAG, HIGHLIGHT_TAG = 0x1040, 0x1041


def maker_note_tones(jpeg):
    """(HIGHLIGHT, SHADOW) in steps from the photograph's Fujifilm maker note."""
    with Image.open(BytesIO(jpeg)) as image:
        note = image.getexif().get_ifd(0x8769).get(0x927c)
    assert isinstance(note, bytes) and note.startswith(b'FUJIFILM'), 'no Fujifilm maker note'
    offset, = struct.unpack_from('<I', note, 8)
    count, = struct.unpack_from('<H', note, offset)
    tags = {}
    for i in range(count):
        tag, kind, n, value = struct.unpack_from('<HHIi', note, offset + 2 + 12 * i)
        tags[tag] = value
    return tuple(-tags[tag] / 16 for tag in (HIGHLIGHT_TAG, SHADOW_TAG))


@still_capture_inputs
@walkthrough('Choose every HIGHLIGHTS and SHADOWS value', role='hero', hero=screen.tone_curve)
def tone_curve(camera, guide):
    with guide.step('Set the focus switch to MF'):
        camera.set_focus_mode('mf')
    camera.prepare_still_capture()
    screen.open_screen(camera, guide)
    stored = ({}, {})
    for value in VALUES:
        for item in (0, 1):
            screen.choose(camera, item)
            while state_value(camera, item) != value:
                key = 'up' if state_value(camera, item) < value else 'down'
                reached = screen.press_value(camera, key, item)
                stored[item].setdefault(reached, screen.stock_bytes(camera)[item])
        with guide.step(f'HIGHLIGHTS {screen.text(value)}, SHADOWS {screen.text(value)}'):
            assert screen.state(camera)['published'] == (value, value), screen.state(camera)
            assert screen.stock_bytes(camera) == (stored[0][value], stored[1][value])
    for record in stored:
        assert sorted(record) == sorted(VALUES) and len(set(record.values())) == len(VALUES), stored
    kept = (VALUES[-1], VALUES[-1])
    oks = screen.state(camera)['oks']
    camera.press_and_wait('menu', lambda: not screen.state(camera)['open']
                          and screen.state(camera)['oks'] == oks + 1, 'TONE CURVE kept with MENU/OK')
    with guide.step(f'Press MENU/OK to keep {screen.text(kept[0])} and {screen.text(kept[1])}'):
        assert screen.state(camera)['published'] == kept
    camera.return_to_shooting()
    with guide.step('Take a photograph'):
        photo = camera.take_photo()
        tones = maker_note_tones(camera.card_file(photo['path']))
        guide.report['tone_curve_photo'] = dict(path=photo['path'], maker_note=tones)
        assert tones == kept, (tones, kept)
    with guide.step('Review the photograph'):
        camera.enter_playback(photo)
    camera.half_press_shutter()


def state_value(camera, item):
    return screen.state(camera)['value'][item]
