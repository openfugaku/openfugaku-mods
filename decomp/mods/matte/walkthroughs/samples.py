"""Review samples for the three MATTE combinations.

Each guide writes one saved X70 JPEG per scene. Combo A uses
IMAGE SIZE M: L at 1:1 and 5% is 5392x5392, which SHRINK TO FIT OFF refuses
above the 9600x2160 encoder envelope.
"""
from io import BytesIO

from PIL import Image

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.developed_effects import choose_aspect, settle_exposure
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.outcomes import apply_menu_choice, manual_focus
from tools.walkthroughs.framing.size import choose_size
from tools.walkthroughs.scene_files import scene_raf

from .basic import (BORDER, COLOR, ENABLED, MATTE_BORDER_10_PERCENT,
                    MATTE_BORDER_5_PERCENT, RATIO, SHRINK)

SCENES = {'gijon': 'default-scene', 'streetlamp': 'scenes/streetlamp'}
COMBOS = (
    ('A', dict(border=MATTE_BORDER_5_PERCENT, color=2, shrink=0, ratio=9,
               ratio_size=(1, 1), size=1, aspect='3:2')),
    ('B', dict(border=MATTE_BORDER_10_PERCENT, color=0, shrink=0, ratio=0,
               ratio_size=(0, 0), size=0, aspect='65:24')),
    ('C', dict(border=64, color=1, shrink=1, ratio=6,
               ratio_size=(4, 3), size=0, aspect='16:9')),
)


def _choose(camera, guide, item, index, label):
    apply_menu_choice(camera, guide, item, index, label,
                      row_step=False, choice_step=False, capture_commit=False)


def _load_scene(camera, guide, name):
    raw = scene_raf(SCENES[name])
    with guide.fixture(f'Load the {name} walkthrough photograph'):
        camera.board.set_scene_raf(raw)
    camera.return_to_shooting()
    settle_exposure(camera)


def _apply(camera, guide, combo):
    choose_size(camera, guide, combo['size'])
    choose_aspect(camera, guide, combo['aspect'])
    camera.return_to_shooting()
    _choose(camera, guide, ENABLED, 1, 'ON')
    _choose(camera, guide, SHRINK, combo['shrink'], 'ON' if combo['shrink'] else 'OFF')
    _choose(camera, guide, RATIO, combo['ratio'], 'MATTE ASPECT RATIO')
    _choose(camera, guide, BORDER, combo['border'], 'BORDER SIZE')
    _choose(camera, guide, COLOR, combo['color'], 'MATTE COLOR')
    assert camera.word('Matte_enabled') == 1
    assert camera.word('Matte_borderSetting') == combo['border']
    assert camera.word('Matte_colorSetting') == combo['color']
    assert camera.word('Matte_shrinkSetting') == combo['shrink']
    assert (camera.word('Matte_ratioWidth') & 0xffff,
            camera.word('Matte_ratioHeight') & 0xffff) == combo['ratio_size']


def _samples(camera, guide, name, combo):
    camera.prepare_still_capture()
    manual_focus(camera, guide)
    _apply(camera, guide, combo)
    samples = guide.report['samples'] = []
    for scene in SCENES:
        _load_scene(camera, guide, scene)
        camera.return_to_shooting()
        photo = camera.take_photo()
        jpeg = camera.card_file(photo['path'])
        with Image.open(BytesIO(jpeg)) as image:
            dimensions = list(image.size)
        filename = f'{name}-{scene}.jpg'
        (guide.output / filename).write_bytes(jpeg)
        with guide.step(f'View combo {name} on {scene}'):
            assert tuple(dimensions) == tuple(photo['dimensions'])
        samples.append(dict(combo=name, scene=scene, photo=photo['path'],
                            dimensions=dimensions, file=str(guide.output / filename)))


@still_capture_inputs
@walkthrough('Sample MATTE combo A on three walkthrough photographs', role='test', feature='matte')
def matte_samples_a(camera, guide):
    _samples(camera, guide, *COMBOS[0])


@still_capture_inputs
@walkthrough('Sample MATTE combo B on three walkthrough photographs', role='test', feature='matte')
def matte_samples_b(camera, guide):
    _samples(camera, guide, *COMBOS[1])


@still_capture_inputs
@walkthrough('Sample MATTE combo C on three walkthrough photographs', role='test', feature='matte')
def matte_samples_c(camera, guide):
    _samples(camera, guide, *COMBOS[2])
