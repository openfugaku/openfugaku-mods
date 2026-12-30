"""RAW CONVERSION > HIGHLIGHT TONE, SHADOW TONE and COLOR: they open with the
extended values the RAF was shot with, and every value, chosen through native
input, develops the converted JPEG and is recorded in its MakerNote. Their
rows show no value left of the list, as stock draws them."""
from io import BytesIO
import struct

import numpy as np
from PIL import Image

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.developed_effects import RAW_QUALITIES, choose_quality
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.outcomes import manual_focus, select_choice
from tools.walkthroughs.photos import saved_photos
from tools.walkthroughs.raw_conversion_screen import check_list
from tools.walkthroughs.text_entry import drawn_texts

from ._values import NAMES, diagnostics, expected_latch, latched
from .persistence import WANTED, set_tones

VALUES = ((4, 3.5, 3, 2.5, 2, 1.5, 1, .5, 0, -.5, -1, -1.5, -2),) * 2 + ((4, 3, 2, 1, 0, -1, -2, -3, -4),)
# Stock RAW CONVERSION's HIGHLIGHT TONE, SHADOW TONE and COLOR rows.
ROW_KEYS = (8, 9, 5)
LABELS = ('HIGHLIGHT TONE', 'SHADOW TONE', 'COLOR')
MAKER_TONES = 0x1f04


def _text(value):
    return f'{value:+g}' if value else '0'


def _maker_tones(payload):
    """FujiMod's MakerNote tones (0x1f04): HIGHLIGHT and SHADOW half units and
    COLOR units, each plus 4 in a nibble."""
    with Image.open(BytesIO(payload)) as image:
        maker = image.getexif().get_ifd(0x8769).get(0x927c, b'')
    assert maker[:8] == b'FUJIFILM', 'File lacks native Fuji MakerNote'
    offset = struct.unpack_from('<I', maker, 8)[0]
    count = struct.unpack_from('<H', maker, offset)[0]
    for i in range(count):
        tag, kind, _, value = struct.unpack_from('<HHII', maker, offset + 2 + i * 12)
        if tag == MAKER_TONES and kind == 3:
            return tuple((value >> 4 * axis & 15) - 4 for axis in range(3))
    return None


def _in_raw_conversion(camera):
    """Whether the open menu is stock RAW CONVERSION: menu codes and row keys are per body."""
    return camera.menu()['pointer'] == camera.symbols['ui_raw_conversion_node']


def _open_raw_conversion(camera, guide):
    if not _in_raw_conversion(camera):
        camera.press('menu', navigation=True)
        with guide.step('Choose PLAYBACK MENU > RAW CONVERSION'):
            # PLAYBACK MENU's row whose child is RAW CONVERSION (X70 key 0xac, X100T 0xb0).
            node = camera.symbols['ui_raw_conversion_node']
            camera.until('down', lambda menu: menu['selected_item']['child_pointer'] == node, 20)
        camera.press('right', navigation=True)


def _open_row(camera, guide, axis):
    """The axis's choice list, its cursor on the current value."""
    _open_raw_conversion(camera, guide)
    with guide.step(f'Choose {LABELS[axis]}'):
        camera.until('down', lambda menu: menu['selected_item']['value'] == ROW_KEYS[axis], 20)
    check_list(camera, guide, selected=True)
    camera.press('right', navigation=True)


def _shown(camera, axis):
    """The value the open choice list has its cursor on."""
    menu = camera.menu()
    return VALUES[axis][menu['cursor']]


def _choose(camera, guide, axis, value):
    _open_row(camera, guide, axis)
    key = camera.menu()['raw_items'][VALUES[axis].index(value)]['value']
    with guide.step(f'{LABELS[axis]} {_text(value)}'):
        select_choice(camera, key)
    camera.press('menu', navigation=True)  # MENU/OK commits and returns to the RAW CONVERSION list
    menu = camera.menu()
    assert _in_raw_conversion(camera) and menu['selected_item']['value'] == ROW_KEYS[axis], menu


@still_capture_inputs
@walkthrough('Shoot a RAW photograph with HIGHLIGHT +1.5, SHADOW -0.5 and COLOR -3')
def raw_tones_ready(camera, guide):
    camera.set_focus_mode('mf')
    set_tones(camera, guide)
    choose_quality(camera, guide, *RAW_QUALITIES[0])
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    # No clipped end: playback's highlight alert would blink behind RAW CONVERSION.
    ramp = np.repeat(np.linspace(40, 136, 4896).astype(np.uint8)[None, :, None], 3, axis=2)
    with guide.fixture('A gray ramp from dark to light gray'):
        camera.set_scene_rgb(4896, 3264, np.ascontiguousarray(np.broadcast_to(ramp, (3264, 4896, 3))).tobytes())
    camera.return_to_shooting()
    photo = camera.take_photo()
    shown = camera.enter_playback(photo)
    with guide.step('View the RAW photograph in playback'):
        assert shown['path'] == photo['path']
        assert _maker_tones(camera.card_file(photo['path'])) == expected_latch(*WANTED)


@still_capture_inputs
@walkthrough('Open RAW CONVERSION with the tones the photograph was shot with', start_from=raw_tones_ready)
def raw_tones_as_shot(camera, guide):
    for axis in range(3):
        _open_row(camera, guide, axis)
        with guide.step(f'View {LABELS[axis]} as shot: {_text(WANTED[axis])}'):
            assert _shown(camera, axis) == WANTED[axis], (axis, camera.menu()['cursor'])
        camera.press('back', navigation=True)


def _convert(camera, guide, axis, value):
    before = set(saved_photos(camera.board, strict=True))
    camera.press('q')
    with guide.step('Press Q to create the JPEG'):
        camera.wait_until(lambda: any('STORE' in text for text in drawn_texts(camera)),
                          'RAW CONVERSION preview', seconds=30)
    camera.press('menu')
    camera.wait_until(lambda: len(set(saved_photos(camera.board)) - before) == 1,
                      'converted JPEG on drained SD media', seconds=30)
    path, = set(saved_photos(camera.board, strict=True)) - before
    tones = list(WANTED)
    tones[axis] = value
    expected = expected_latch(*tones)
    with guide.step(f'View the conversion with {LABELS[axis]} {_text(value)}'):
        assert latched(camera) == expected, (expected, diagnostics(camera))
        assert _maker_tones(camera.card_file(path)) == expected
    guide.report.setdefault('raw_tone_conversions', []).append(dict(axis=NAMES[axis], value=value, path=path))


def _value_guide(axis, value):
    @still_capture_inputs
    @walkthrough(f'Convert a RAW photograph with {LABELS[axis]} {_text(value)}', start_from=raw_tones_ready)
    def converted(camera, guide):
        # A choice commits only when it changes the value.
        if value == WANTED[axis]:
            _choose(camera, guide, axis, 0)
        _choose(camera, guide, axis, value)
        _convert(camera, guide, axis, value)
    converted.walkthrough_factory = True
    return converted


for _axis in range(3):
    for _index, _value in enumerate(VALUES[_axis]):
        globals()[f'raw_{NAMES[_axis]}_{_index}'] = _value_guide(_axis, _value)
del _axis, _index, _value
