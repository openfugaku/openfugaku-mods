"""COLOR CHROME on the JPEG of FINE+RAW, ULTRAFINE+RAW, 65:24 FINE+RAW and
IMAGE SIZE S, through native input: over a COLOR CHROME OFF shot, each patch
of the JPEG drops by law.py's prediction for the color the OFF shot saved (the
red and blue ones deepen, gray stays), the pass runs once per capture (RAW+JPEG's
JPEG encode passes through, status 6) and the RAF's sensor data is
byte-identical to the OFF shot's. On the X70 the pairs are shot at a fixed
manual exposure (1/250, F8, ISO 200), so program AE timing cannot move the
sensor data (framing.exposure.fixed_exposure)."""
from hashlib import sha256

import numpy as np

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.developed_effects import (
    ASPECT_INDEX, EXPOSURE_TOLERANCE, RAW_QUALITIES, SCENE_HEIGHT, SCENE_WIDTH, choose_aspect,
    choose_quality, shoot_pair,
)
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.exposure import fixed_exposure
from tools.walkthroughs.framing.outcomes import ASPECTS, apply_menu_choice, manual_focus
from tools.walkthroughs.framing.size import choose_size
from tools.walkthroughs.target import built

from ._law import predicted

# Patches in scene pixels, inside the band every crop keeps (65:24 keeps rows
# 728..2536 of 3264): x, y, width, height, sRGB.
PATCHES = {'red': (700, 1350, 600, 450, (200, 30, 30)), 'blue': (1500, 1350, 600, 450, (30, 50, 170)),
           'green': (2300, 1350, 600, 450, (40, 150, 50)), 'gray': (3100, 1350, 600, 450, (128, 128, 128))}
FIELD = 110
INSET = 0.2
STRONG = 2
APPLIED = (0, 3)
REPEAT = 6
# Observed drop against law.py's prediction for the patch's stored OFF pixels:
# JPEG rounding and shot-to-shot exposure.
TOLERANCE = 1.5


def _scene(camera, guide):
    rgb = np.full((SCENE_HEIGHT, SCENE_WIDTH, 3), FIELD, np.uint8)
    for x, y, w, h, color in PATCHES.values():
        rgb[y:y + h, x:x + w] = color
    data = rgb.tobytes()
    with guide.fixture('A color-patch scene: red, blue, green and gray on mid gray'):
        camera.set_scene_rgb(SCENE_WIDTH, SCENE_HEIGHT, data)
    guide.report['patch_scene'] = dict(patches={k: v[:4] for k, v in PATCHES.items()}, sha256=sha256(data).hexdigest())


def _blocks(values, aspect, size):
    """Stored Y, Cb, Cr inside each patch of a saved JPEG: the frame is the
    aspect's centered crop of the scene, scaled to the JPEG's size."""
    full = ASPECTS[ASPECT_INDEX[aspect]].dimensions[0]
    left, top = (SCENE_WIDTH - full[0]) / 2, (SCENE_HEIGHT - full[1]) / 2
    scale = size[0] / full[0]
    out = {}
    for name, (x, y, w, h, _) in PATCHES.items():
        x0, y0 = (x + INSET * w - left) * scale, (y + INSET * h - top) * scale
        x1, y1 = (x + (1 - INSET) * w - left) * scale, (y + (1 - INSET) * h - top) * scale
        out[name] = values[int(y0):int(y1), int(x0):int(x1)]
    return out


def _means(blocks):
    return {name: block.reshape(-1, 3).mean(axis=0) for name, block in blocks.items()}


def _capture(camera, guide, *, quality=None, aspect='3:2', size_index=0):
    fixed_exposure(camera, guide, 200)
    if aspect != '3:2':
        choose_aspect(camera, guide, aspect)
    if quality:
        choose_quality(camera, guide, *quality)
    if size_index:
        choose_size(camera, guide, size_index)
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    _scene(camera, guide)
    camera.return_to_shooting()
    size = ASPECTS[ASPECT_INDEX[aspect]].dimensions[size_index]
    shots = camera.word(camera.symbols['color_chrome_shots'])
    pair = shoot_pair(
        camera, guide, effect='COLOR CHROME EFFECT', raw=bool(quality), size=size,
        choose_off=lambda: apply_menu_choice(camera, guide, 'color_chrome_effect_item', 0, 'OFF'),
        choose_on=lambda: apply_menu_choice(camera, guide, 'color_chrome_effect_item', STRONG, 'STRONG'))
    passes = camera.word(camera.symbols['color_chrome_shots']) - shots
    blocks = _blocks(pair['OFF']['planes'], aspect, size)
    off, on = _means(blocks), _means(_blocks(pair['ON']['planes'], aspect, size))
    drop = {name: round(float(off[name][0] - on[name][0]), 3) for name in PATCHES}
    expected = predicted(blocks, STRONG, 0)
    guide.report['color_chrome'] = dict(size=size, passes=passes, luma_drop=drop, predicted=expected,
                                        last_width=camera.word(camera.symbols['color_chrome_last_width']))
    assert passes == 1, ('one Color Chrome pass, the ON capture', passes)
    # RAW+JPEG: the RAF preview's encode applies it; the JPEG's encode of that
    # plane passes through.
    status = camera.word(camera.symbols['color_chrome_last_status'])
    assert status == REPEAT if quality else status in APPLIED, status
    assert drop['red'] > 2 and drop['blue'] > 2, ('saturated patches deepen', drop)
    for name in PATCHES:
        assert abs(drop[name] - expected[name]) <= TOLERANCE, ('the law on the saved color', name, drop, expected)
    assert abs(drop['gray']) < EXPOSURE_TOLERANCE, ('gray is unchanged', drop)


def _quality_guide(quality):
    @still_capture_inputs
    @walkthrough(f'Shoot {quality[0]} with COLOR CHROME')
    def selected(camera, guide):
        _capture(camera, guide, quality=quality)
    selected.walkthrough_factory = True
    return selected


fine_raw = _quality_guide(RAW_QUALITIES[0])
# ULTRAFINE+RAW is a jpeg-max IMAGE QUALITY choice; 65:24 and choose_size's
# IMAGE SIZE keys are the aspect-ratio mod's.
if built('jpeg-max'):
    ultrafine_raw = _quality_guide(RAW_QUALITIES[2])

if built('aspect-ratio'):
    @still_capture_inputs
    @walkthrough('Shoot 65:24 FINE+RAW with COLOR CHROME')
    def xpan_fine_raw(camera, guide):
        _capture(camera, guide, quality=RAW_QUALITIES[0], aspect='65:24')

    @still_capture_inputs
    @walkthrough('Shoot IMAGE SIZE S with COLOR CHROME')
    def size_s(camera, guide):
        _capture(camera, guide, size_index=2)


# HALATION joins the chain where the build has it (not the X-E2S).
HALATION = built('halation')


@still_capture_inputs
@needs_built('film-grain')
@walkthrough('Shoot FINE+RAW with COLOR CHROME, GRAIN EFFECT and HALATION' if HALATION
             else 'Shoot FINE+RAW with COLOR CHROME and GRAIN EFFECT')
def chain_fine_raw(camera, guide):
    """The whole chain on one RAW+JPEG capture: each effect runs exactly once
    (on the RAF preview's encode), and the JPEG's encode of the same plane
    passes every one through (Color Chrome and halation status 6, grain
    skipped 3)."""
    choose_quality(camera, guide, *RAW_QUALITIES[0])
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    _scene(camera, guide)
    apply_menu_choice(camera, guide, 'color_chrome_effect_item', STRONG, 'STRONG')
    apply_menu_choice(camera, guide, 'film_grain_graininess_item', 2, 'STRONG')
    if HALATION:
        apply_menu_choice(camera, guide, 'halation_strength_item', 3, 'STRONG')
    camera.return_to_shooting()
    camera.take_photo()
    words = ('color_chrome_shots', 'film_grain_shots') + (('halation_shots',) if HALATION else ())
    before = [camera.word(camera.symbols[w]) for w in words]
    photo = camera.take_photo()
    with guide.step('View the photograph with every effect'):
        after = [camera.word(camera.symbols[w]) for w in words]
        statuses = (camera.word(camera.symbols['color_chrome_last_status']),
                    camera.word(camera.symbols['film_grain_last_skipped'])) + (
                    (camera.word(camera.symbols['halation_last_status']),) if HALATION else ())
        guide.report['chain'] = dict(passes=[a - b for a, b in zip(after, before)], statuses=statuses,
                                     photo=photo['path'])
        assert [a - b for a, b in zip(after, before)] == [1] * len(words), guide.report['chain']
        assert statuses == (REPEAT, 3, 6)[:len(words)], guide.report['chain']
