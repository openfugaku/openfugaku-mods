"""RAW CONVERSION > GRAIN EFFECT: it opens with the grain the RAF was shot
with, and every choice, made through native input, develops the converted
JPEG with that grain and is recorded in its MakerNote."""
from io import BytesIO
import struct

from PIL import Image

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.input_settings import input_setting
from tools.walkthroughs.developed_effects import RAW_QUALITIES, choose_quality
from tools.film_grain.statistics import jpeg_luma
from tools.walkthroughs.drive import CONTINUOUS, select_burst_drive
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.outcomes import apply_menu_choice, select_choice
from tools.walkthroughs.photos import saved_photos
from tools.walkthroughs.text_entry import drawn_texts

from .shooting_menu import SKY, _high_pass_sd

# grain.c raw_choices: OFF, then GRAININESS WEAK/STRONG/AUTO by SIZE SMALL/LARGE.
CHOICES = ('OFF', 'WEAK SMALL', 'WEAK LARGE', 'STRONG SMALL', 'STRONG LARGE', 'AUTO SMALL', 'AUTO LARGE')
STRONG, LARGE, STRONG_LARGE = 2, 1, 4
# The walkthrough references reach only shooting and setup roots, so these
# guides press the native keys themselves, as film-sims' raw_conversion does.


def _in_raw_conversion(camera):
    """Whether the open menu is stock RAW CONVERSION: menu codes and row keys are per body."""
    return camera.menu()['pointer'] == camera.symbols['ui_raw_conversion_node']


def _grain_key(camera):
    """film-grain's GRAIN EFFECT row in RAW CONVERSION, as the build's menu inventory keys it."""
    return camera.inventory.items[camera.symbols['film_grain_raw_item']]['key']


def _choose_raw_conversion(camera, guide):
    """PLAYBACK MENU's row whose child is RAW CONVERSION (X70 key 0xac, X100T 0xb0)."""
    node = camera.symbols['ui_raw_conversion_node']
    with guide.step('Choose PLAYBACK MENU > RAW CONVERSION'):
        camera.until('down', lambda menu: menu['selected_item']['child_pointer'] == node, 20)


def _open_grain_effect(camera, guide):
    """From playback, or from the RAW CONVERSION list a previous choice returned to."""
    if not _in_raw_conversion(camera):
        camera.press('menu', navigation=True)
        _choose_raw_conversion(camera, guide)
        camera.press('right', navigation=True)
    with guide.step('Choose GRAIN EFFECT'):
        camera.until('down', lambda menu: menu['selected_item']['value'] == _grain_key(camera), 20)


def _raw_choice(camera, guide, index):
    _open_grain_effect(camera, guide)
    camera.press('right')
    with guide.step(f'Choose {CHOICES[index]}'):
        select_choice(camera, index)
    camera.press('menu', navigation=True)  # MENU/OK commits and returns to the RAW CONVERSION list
    menu = camera.menu()
    assert _in_raw_conversion(camera) and menu['selected_item']['value'] == _grain_key(camera), menu


def _grain_tags(payload):
    """GrainEffectRoughness, GrainEffectSize and FujiMod's setting (0x1f01)."""
    with Image.open(BytesIO(payload)) as image:
        maker = image.getexif().get_ifd(0x8769).get(0x927c, b'')
    assert maker[:8] == b'FUJIFILM', 'Converted file lacks native Fuji MakerNote'
    offset = struct.unpack_from('<I', maker, 8)[0]
    count = struct.unpack_from('<H', maker, offset)[0]
    tags = {tag: value & (0xffff if kind == 3 else 0xffffffff)
            for tag, kind, _, value in (struct.unpack_from('<HHII', maker, offset + 2 + i * 12) for i in range(count))}
    return tags.get(0x1047), tags.get(0x104c), tags.get(0x1f01)


@still_capture_inputs
@walkthrough('Shoot a RAW photograph with GRAIN EFFECT STRONG LARGE')
def raw_grain_ready(camera, guide):
    apply_menu_choice(camera, guide, 'film_grain_graininess_item', STRONG, 'STRONG')
    apply_menu_choice(camera, guide, 'film_grain_size_item', LARGE, 'LARGE')
    choose_quality(camera, guide, *RAW_QUALITIES[0])
    camera.prepare_still_capture()
    camera.return_to_shooting()
    photo = camera.take_photo()
    shown = camera.enter_playback(photo)
    with guide.step('View the RAW photograph in playback'):
        assert shown['path'] == photo['path']
        assert _grain_tags(camera.card_file(photo['path']))[2] & 0xff == STRONG | LARGE << 4


def _convert(camera, guide, label):
    before = set(saved_photos(camera.board, strict=True))
    shots = camera.word(camera.symbols['film_grain_shots'])
    probe = lambda: {name: camera.word(camera.symbols[name]) for name in
                     ('x70_still_arms', 'film_grain_last_skipped', 'film_grain_shots')}
    guide.report.setdefault('raw_grain_probe', []).append(dict(label=label, before=probe()))
    camera.press('q')
    with guide.step('Press Q to create the JPEG'):
        camera.wait_until(lambda: any('STORE' in text for text in drawn_texts(camera)),
                          'RAW CONVERSION preview', seconds=30)
    camera.press('menu')
    camera.wait_until(lambda: len(set(saved_photos(camera.board)) - before) == 1,
                      'converted JPEG on drained SD media', seconds=30)
    path, = set(saved_photos(camera.board, strict=True)) - before
    guide.report['raw_grain_probe'][-1]['after'] = probe()
    with guide.step(f'View the conversion with GRAIN EFFECT {label}'):
        tags = _grain_tags(camera.card_file(path))
        graininess = camera.word(camera.symbols['film_grain_raw_graininess'])
        size = camera.word(camera.symbols['film_grain_raw_size'])
        assert tags[2] & 0xff == graininess | size << 4, tags
        # X100VI codes; AUTO below ISO 800 (the emulator's 200) adds no grain.
        assert tags[0] == (0, 32, 64, 0)[graininess], tags
        assert tags[1] == ((32 if size else 16) if tags[0] else 0), tags
        grained = camera.word(camera.symbols['film_grain_shots']) - shots
        assert grained == (1 if graininess in (1, 2) else 0), grained
    guide.report.setdefault('raw_grain_conversions', []).append(dict(label=label, path=path, tags=tags))
    return path


@still_capture_inputs
@walkthrough('Open RAW CONVERSION with the grain the photograph was shot with', start_from=raw_grain_ready)
def raw_grain_as_shot(camera, guide):
    _open_grain_effect(camera, guide)
    with guide.step('View GRAIN EFFECT as shot: STRONG LARGE'):
        assert camera.word(camera.symbols['film_grain_raw_choice']) == STRONG_LARGE
        assert camera.word(camera.symbols['film_grain_raw_graininess']) == STRONG
        assert camera.word(camera.symbols['film_grain_raw_size']) == LARGE


def _choice_guide(index):
    label = CHOICES[index]

    @still_capture_inputs
    @walkthrough(f'Convert a RAW photograph with GRAIN EFFECT {label}', start_from=raw_grain_ready)
    def converted(camera, guide):
        # A choice commits only when it changes the value: the RAF was shot STRONG LARGE.
        if index == STRONG_LARGE:
            _raw_choice(camera, guide, 0)
        _raw_choice(camera, guide, index)
        with guide.step(f'View GRAIN EFFECT {label}'):
            assert camera.word(camera.symbols['film_grain_raw_choice']) == index
        _convert(camera, guide, label)
    converted.__name__ = 'raw_' + label.lower().replace(' ', '_')
    converted.walkthrough_factory = True
    return converted


for _index, _label in enumerate(CHOICES):
    globals()['raw_' + _label.lower().replace(' ', '_')] = _choice_guide(_index)


@still_capture_inputs
@walkthrough('Convert a RAW photograph with the grain it was shot with', start_from=raw_grain_ready)
def raw_as_shot_converted(camera, guide):
    shot = max(saved_photos(camera.board, strict=True).values(), key=lambda photo: photo['path'])['path']
    _open_raw_conversion(camera, guide)
    converted = _convert(camera, guide, 'STRONG LARGE as shot')
    x, y, w, h = SKY
    sky = {name: _high_pass_sd(jpeg_luma(camera.card_file(path))[y:y + h, x:x + w].astype(float))
           for name, path in (('shot', shot), ('converted', converted))}
    guide.report['raw_grain_sky_sd'] = sky
    with guide.step('Compare the conversion\'s grain with the shot\'s'):
        # Both carry STRONG LARGE grain (grain_graininess checks a shot's grain
        # against OFF); the conversion's flat sky matches the shot's fine detail.
        assert 0.85 * sky['shot'] < sky['converted'] < 1.15 * sky['shot'], sky


@still_capture_inputs
@walkthrough('Convert a RAW photograph with DRIVE on CONTINUOUS')
def raw_converted_in_burst_drive(camera, guide):
    apply_menu_choice(camera, guide, 'film_grain_graininess_item', STRONG, 'STRONG')
    apply_menu_choice(camera, guide, 'film_grain_size_item', LARGE, 'LARGE')
    choose_quality(camera, guide, *RAW_QUALITIES[0])
    camera.prepare_still_capture()
    camera.return_to_shooting()
    photo = camera.take_photo()
    select_burst_drive(camera, guide)
    with guide.step('View DRIVE on CONTINUOUS'):
        assert input_setting(camera, 'cont_mode') == CONTINUOUS
    camera.enter_playback(photo)
    _open_raw_conversion(camera, guide)
    # DRIVE is a shooting setting: the conversion develops with the RAF's grain.
    _convert(camera, guide, 'STRONG LARGE as shot in burst drive')


def _open_raw_conversion(camera, guide):
    camera.press('menu', navigation=True)
    _choose_raw_conversion(camera, guide)
    camera.press('right', navigation=True)

