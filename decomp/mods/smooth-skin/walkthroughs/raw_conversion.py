"""RAW CONVERSION > SMOOTH SKIN EFFECT: it opens with the level the RAF was
shot with, and every level, chosen through native input, develops the
converted JPEG with it and is recorded in its MakerNote."""
from io import BytesIO
import struct

from PIL import Image

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.developed_effects import RAW_QUALITIES, choose_quality
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.outcomes import apply_menu_choice, manual_focus, select_choice
from tools.walkthroughs.photos import saved_photos
from tools.walkthroughs.text_entry import drawn_texts

from . import _scene as scene

LEVELS = ('OFF', 'WEAK', 'STRONG')
SHOT = 2
MAKER_SMOOTH_SKIN = 0x1f05


def _raw_key(camera):
    return camera.inventory.items[camera.symbols['smooth_skin_raw_item']]['key']


def _open_row(camera, guide):
    """From playback, or from the RAW CONVERSION list a previous choice returned to."""
    if camera.menu()['pointer'] != camera.symbols['ui_raw_conversion_node']:
        camera.press('menu', navigation=True)
        with guide.step('Choose PLAYBACK MENU > RAW CONVERSION'):
            camera.until('down', lambda menu: menu['selected_item']['child_pointer'] == camera.symbols['ui_raw_conversion_node'], 20)
        camera.press('right', navigation=True)
    key = _raw_key(camera)
    with guide.step('Choose SMOOTH SKIN EFFECT'):
        camera.until('down', lambda menu: menu['selected_item']['value'] == key, 24)


def _raw_choice(camera, guide, index):
    _open_row(camera, guide)
    camera.press('right')
    with guide.step(f'Choose {LEVELS[index]}'):
        select_choice(camera, index)
    camera.press('menu', navigation=True)  # MENU/OK commits and returns to the RAW CONVERSION list
    menu = camera.menu()
    assert menu['pointer'] == camera.symbols['ui_raw_conversion_node'] and menu['selected_item']['value'] == _raw_key(camera), menu


def _maker_level(payload):
    with Image.open(BytesIO(payload)) as image:
        maker = image.getexif().get_ifd(0x8769).get(0x927c, b'')
    assert maker[:8] == b'FUJIFILM', 'no Fuji MakerNote'
    offset = struct.unpack_from('<I', maker, 8)[0]
    for i in range(struct.unpack_from('<H', maker, offset)[0]):
        tag, kind, _, value = struct.unpack_from('<HHII', maker, offset + 2 + i * 12)
        if tag == MAKER_SMOOTH_SKIN and kind == 3:
            return value & 0xffff
    return None


@still_capture_inputs
@walkthrough('Shoot a RAW photograph with SMOOTH SKIN EFFECT STRONG')
def raw_smooth_skin_ready(camera, guide):
    apply_menu_choice(camera, guide, 'smooth_skin_item', SHOT, LEVELS[SHOT])
    choose_quality(camera, guide, *RAW_QUALITIES[0])
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    scene.draw(camera, guide)
    camera.return_to_shooting()
    photo = camera.take_photo()
    shown = camera.enter_playback(photo)
    with guide.step('View the RAW photograph in playback'):
        assert shown['path'] == photo['path']
        assert _maker_level(camera.card_file(photo['path'])) == SHOT


@still_capture_inputs
@walkthrough('Open RAW CONVERSION with the Smooth Skin level the photograph was shot with',
             start_from=raw_smooth_skin_ready)
def raw_smooth_skin_as_shot(camera, guide):
    _open_row(camera, guide)
    with guide.step(f'View SMOOTH SKIN EFFECT as shot: {LEVELS[SHOT]}'):
        assert camera.word(camera.symbols['smooth_skin_raw']) == SHOT


def _choice_guide(index):
    @still_capture_inputs
    @walkthrough(f'Convert a RAW photograph with SMOOTH SKIN EFFECT {LEVELS[index]}', start_from=raw_smooth_skin_ready)
    def converted(camera, guide):
        if index == SHOT:   # a choice commits only when it changes the value
            _raw_choice(camera, guide, 0)
        _raw_choice(camera, guide, index)
        before = set(saved_photos(camera.board, strict=True))
        shots = camera.word(camera.symbols['smooth_skin_shots'])
        camera.press('q')
        with guide.step('Press Q to create the JPEG'):
            camera.wait_until(lambda: any('STORE' in text for text in drawn_texts(camera)),
                              'RAW CONVERSION preview', seconds=30)
        camera.press('menu')
        camera.wait_until(lambda: len(set(saved_photos(camera.board)) - before) == 1,
                          'converted JPEG on drained SD media', seconds=30)
        path, = set(saved_photos(camera.board, strict=True)) - before
        with guide.step(f'View the conversion with SMOOTH SKIN EFFECT {LEVELS[index]}'):
            assert _maker_level(camera.card_file(path)) == index
            assert camera.word(camera.symbols['smooth_skin_shots']) - shots == (1 if index else 0)
            if index:
                assert camera.word(camera.symbols['smooth_skin_last_status']) == 0
                assert camera.word(camera.symbols['smooth_skin_last_level']) == index
    converted.__name__ = f'raw_{LEVELS[index].lower()}'
    converted.walkthrough_factory = True
    return converted


for _index in range(len(LEVELS)):
    globals()[_choice_guide(_index).__name__] = _choice_guide(_index)
del _index
