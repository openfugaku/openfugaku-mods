"""RAW CONVERSION > CLARITY: it opens with the CLARITY the RAF was shot with,
and every choice, made through native input, develops the converted JPEG with
that CLARITY and is recorded in its MakerNote. Its row shows no value left of
the list, as stock RAW CONVERSION rows show none."""
from hashlib import sha256
from io import BytesIO
import json
import struct

from PIL import Image

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.developed_effects import RAW_QUALITIES, choose_quality
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.outcomes import apply_menu_choice, manual_focus, select_choice
from tools.walkthroughs.photos import keep_photo, saved_photos
from tools.walkthroughs.raw_conversion_screen import check_list
from tools.walkthroughs.text_entry import drawn_texts

from . import _scene as scene

# clarity.c clarity_choices, top to bottom.
VALUES = tuple(range(5, -6, -1))
SHOT = 3
APPLIED = (0, 3)
MAKER_CLARITY = 0x1f03


def _label(value):
    return f'{value:+d}' if value else '0'


def _signed(camera, name):
    value = camera.word(camera.symbols[name])
    return value - (1 << 32) if value >> 31 else value


def _in_raw_conversion(camera):
    """Whether the open menu is stock RAW CONVERSION: menu codes and row keys are per body."""
    return camera.menu()['pointer'] == camera.symbols['ui_raw_conversion_node']


def _clarity_key(camera):
    """CLARITY's RAW CONVERSION row key, as this build's menu tree placed it."""
    return camera.inventory.items[camera.symbols['clarity_raw_item']]['key']


def _open_raw_conversion(camera, guide):
    camera.press('menu', navigation=True)
    with guide.step('Choose PLAYBACK MENU > RAW CONVERSION'):
        # PLAYBACK MENU's row whose child is RAW CONVERSION (X70 key 0xac, X100T 0xb0).
        node = camera.symbols['ui_raw_conversion_node']
        camera.until('down', lambda menu: menu['selected_item']['child_pointer'] == node, 20)
    camera.press('right', navigation=True)


def _open_clarity(camera, guide):
    """From playback, or from the RAW CONVERSION list a previous choice returned to."""
    if not _in_raw_conversion(camera):
        _open_raw_conversion(camera, guide)
    key = _clarity_key(camera)
    with guide.step('Choose CLARITY'):
        camera.until('down', lambda menu: menu['selected_item']['value'] == key, 20)
    check_list(camera, guide, selected=True)


def _raw_choice(camera, guide, value):
    _open_clarity(camera, guide)
    camera.press('right')
    with guide.step(f'Choose {_label(value)}'):
        select_choice(camera, VALUES.index(value))
    camera.press('menu', navigation=True)  # MENU/OK commits and returns to the RAW CONVERSION list
    # The X100T closes the value popup a few frames after the press.
    camera.wait_until(lambda: _in_raw_conversion(camera), 'RAW CONVERSION list after the choice', seconds=5)
    menu = camera.menu()
    assert _in_raw_conversion(camera) and menu['selected_item']['value'] == _clarity_key(camera), menu


def _maker_clarity(payload):
    """FujiMod's MakerNote CLARITY (0x1f03): the value plus 5."""
    with Image.open(BytesIO(payload)) as image:
        maker = image.getexif().get_ifd(0x8769).get(0x927c, b'')
    assert maker[:8] == b'FUJIFILM', 'Converted file lacks native Fuji MakerNote'
    offset = struct.unpack_from('<I', maker, 8)[0]
    count = struct.unpack_from('<H', maker, offset)[0]
    for i in range(count):
        tag, kind, _, value = struct.unpack_from('<HHII', maker, offset + 2 + i * 12)
        if tag == MAKER_CLARITY and kind == 3:
            return (value & 0xffff) - 5
    return None


@still_capture_inputs
@walkthrough('Shoot a RAW photograph with CLARITY +3')
def raw_clarity_ready(camera, guide):
    manual_focus(camera, guide)
    apply_menu_choice(camera, guide, 'clarity_item', VALUES.index(SHOT), _label(SHOT))
    choose_quality(camera, guide, *RAW_QUALITIES[0])
    camera.prepare_still_capture()
    scene.draw(camera, guide)
    camera.return_to_shooting()
    photo = camera.take_photo()
    shown = camera.enter_playback(photo)
    with guide.step('View the RAW photograph in playback'):
        assert shown['path'] == photo['path']
        assert _maker_clarity(camera.card_file(photo['path'])) == SHOT


def _convert(camera, guide, value):
    before = set(saved_photos(camera.board, strict=True))
    shot_count = camera.symbols['clarity_shots']
    shots = camera.word(shot_count)
    preview_start = camera.board.virtual_ticks
    camera.press('q')
    with guide.step('Press Q to create the JPEG'):
        camera.wait_until(lambda: any('STORE' in text for text in drawn_texts(camera)),
                          'RAW CONVERSION preview', seconds=30)
    preview_ticks = camera.board.virtual_ticks - preview_start
    preview_passes = camera.word(shot_count) - shots
    store_start = camera.board.virtual_ticks
    camera.press('menu')
    camera.wait_until(lambda: len(set(saved_photos(camera.board)) - before) == 1,
                      'converted JPEG on drained SD media', seconds=30)
    store_ticks = camera.board.virtual_ticks - store_start
    path, = set(saved_photos(camera.board, strict=True)) - before
    with guide.step(f'View the conversion with CLARITY {_label(value)}'):
        jpeg = camera.card_file(path)
        keep_photo(camera, {'path': path}, f'RAW CONVERSION {_label(value)}')
        assert _maker_clarity(jpeg) == value
        passes = camera.word(shot_count) - shots
        if value == 5:
            print('CLARITY RAW CONVERSION', json.dumps(dict(
                jpeg=sha256(jpeg).hexdigest(), preview_passes=preview_passes, total_passes=passes,
                preview_ticks=preview_ticks, store_ticks=store_ticks), sort_keys=True), flush=True)
        expected_passes = 1 if value else 0
        assert (preview_passes, passes) == (expected_passes, expected_passes), (preview_passes, passes)
        if value:
            assert camera.word(camera.symbols['clarity_last_status']) in APPLIED, \
                camera.word(camera.symbols['clarity_last_status'])
            assert _signed(camera, 'clarity_last_value') == value
    guide.report.setdefault('raw_clarity_conversions', []).append(dict(value=value, path=path))
    return path


@still_capture_inputs
@walkthrough('Open RAW CONVERSION with the CLARITY the photograph was shot with', start_from=raw_clarity_ready)
def raw_clarity_as_shot(camera, guide):
    _open_clarity(camera, guide)
    with guide.step(f'View CLARITY as shot: {_label(SHOT)}'):
        assert _signed(camera, 'clarity_raw') == SHOT


def _choice_guide(value):
    @still_capture_inputs
    @walkthrough(f'Convert a RAW photograph with CLARITY {_label(value)}', start_from=raw_clarity_ready)
    def converted(camera, guide):
        # A choice commits only when it changes the value: the RAF was shot at +3.
        if value == SHOT:
            _raw_choice(camera, guide, 0)
        _raw_choice(camera, guide, value)
        with guide.step(f'View CLARITY {_label(value)}'):
            assert _signed(camera, 'clarity_raw') == value
        _convert(camera, guide, value)
    converted.__name__ = 'raw_' + ('zero' if not value else f'{"plus" if value > 0 else "minus"}_{abs(value)}')
    converted.walkthrough_factory = True
    return converted


for _value in VALUES:
    globals()[_choice_guide(_value).__name__] = _choice_guide(_value)
del _value


@still_capture_inputs
@walkthrough('Compare a CLARITY 0 conversion with the +3 shot', start_from=raw_clarity_ready)
def raw_clarity_contrast(camera, guide):
    """The shot's own +3 JPEG has more square contrast than the RAF converted with CLARITY 0: lib/clarity's
    reference adds 2.0 codes at +3 to the squares' centers of the ideal checkerboard (they are wider than the
    base map, so their centers move less than their edges)."""
    size = (scene.WIDTH, scene.HEIGHT)
    shot = max(saved_photos(camera.board, strict=True).values(), key=lambda photo: photo['path'])['path']
    _raw_choice(camera, guide, 0)
    converted = _convert(camera, guide, 0)
    lumas = {name: scene.luma(camera, dict(path=path), size) for name, path in (('shot +3', shot), ('converted 0', converted))}
    contrast = {name: round(scene.contrast(y, size), 3) for name, y in lumas.items()}
    # The reference implementation's +3 gain on the 0 conversion; the shot must show at least half of it.
    contrast['predicted gain'] = round(scene.predicted(lumas['converted 0'], 3, size) - contrast['converted 0'], 3)
    guide.report['raw_clarity_contrast'] = contrast
    with guide.step('Compare the 0 conversion with the +3 shot'):
        assert contrast['predicted gain'] > 0, contrast
        assert contrast['shot +3'] - contrast['converted 0'] > contrast['predicted gain'] / 2, contrast
