"""GRAIN EFFECT on the JPEG of every IMAGE QUALITY with RAW and every ASPECT
RATIO, through native input: a flat gray picture gains grain over a GRAIN
EFFECT OFF shot, and the RAF's sensor data is byte-identical to the OFF
shot's. The camera's own exposure: the shared lamp scene put the X-E2S's
cropped aspects' fields below luma 16 (no grain) and above 239, and a fixed
1/250 left the X-E2S's picture black, so grain shoots a flat field that auto
exposure brings to mid-gray in every aspect."""
import numpy as np

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.developed_effects import (
    ASPECT_INDEX, EXPOSURE_TOLERANCE, GRAY_PATCH, NATIVE_ASPECTS, PATCH, RAW_QUALITIES, SCENE_HEIGHT,
    SCENE_WIDTH, choose_aspect, choose_native_aspect, choose_quality, flat_patch, settle_exposure, shoot_pair,
)
from tools.walkthroughs.films.catalog import selected_photo_dimensions
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.outcomes import ASPECTS, apply_menu_choice, manual_focus
from tools.walkthroughs.target import built

# The aspect-ratio mod's ratios when the build has it, else stock IMAGE SIZE's.
MOD_ASPECTS = built('aspect-ratio')

# STRONG (16 eighths, the X100VI's level) measured 3.0-3.4 luma levels sd on
# the X70's dark patch and 2.2-2.4 on the X-E2S's gray one, 1.6 with its
# NORMAL JPEG; 24 eighths gave 4.3-4.6 and 2.9-3.4. An OFF shot minus another
# has sd 0.72 (shooting_menu.py, FLOOR_SD).
MIN_GRAIN_SD = 1.3
# A patch this close to black or white clips the grain.
CLIPPED = 16
GRAY = 118
# Bars across the middle, below both patches and inside every aspect's frame:
# the shooting display refuses a picture without detail as a missing scene.
BARS = (1400, 1900, 64, (70, 170))   # top, bottom, bar width, levels


def gray_scene():
    rgb = np.full((SCENE_HEIGHT, SCENE_WIDTH, 3), GRAY, np.uint8)
    top, bottom, width, levels = BARS
    rgb[top:bottom] = np.where(np.arange(SCENE_WIDTH) // width % 2, *levels).astype(np.uint8)[None, :, None]
    return rgb


def prepare(camera, guide):
    """MF and the gray picture; live view levels the exposure off after the scene change."""
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    with guide.fixture('A flat gray picture with a band of bars'):
        camera.board.set_scene_rgb(SCENE_WIDTH, SCENE_HEIGHT, gray_scene().tobytes())
    camera.return_to_shooting()
    settle_exposure(camera)


def _capture(camera, guide, *, quality=None, aspect='3:2'):
    # The selector moves only from the shooting display, before any menu.
    manual_focus(camera, guide)
    # Without the aspect-ratio mod, each guide selects its own aspect from
    # stock IMAGE SIZE, 3:2 included, rather than assuming the current one.
    if not MOD_ASPECTS:
        choose_native_aspect(camera, guide, aspect)
    elif aspect != '3:2':
        choose_aspect(camera, guide, aspect)
    if quality:
        choose_quality(camera, guide, *quality)
    prepare(camera, guide)
    size = ASPECTS[ASPECT_INDEX[aspect]].dimensions[0]
    if not MOD_ASPECTS and camera.catalog.firmware_id == 'x30-103':
        size = selected_photo_dimensions(camera)
    shots = camera.word(camera.symbols['film_grain_shots'])
    pair = shoot_pair(
        camera, guide, effect='GRAIN EFFECT', raw=bool(quality), size=size,
        choose_off=lambda: apply_menu_choice(camera, guide, 'film_grain_graininess_item', 0, 'OFF'),
        choose_on=lambda: apply_menu_choice(camera, guide, 'film_grain_graininess_item', 2, 'STRONG'))
    assert camera.word(camera.symbols['film_grain_shots']) == shots + 1, 'one grain pass, the ON shot'
    # RAW+JPEG: the RAF preview's encode grains the plane, and the JPEG's
    # encode of that plane skips it (3).
    assert camera.word(camera.symbols['film_grain_last_skipped']) == (3 if quality else 0)
    patch = next(patch for patch in (PATCH, GRAY_PATCH)
                 if CLIPPED < flat_patch(pair['OFF']['planes'], size, patch).mean() < 255 - CLIPPED)
    grain = flat_patch(pair['ON']['planes'], size, patch) - flat_patch(pair['OFF']['planes'], size, patch)
    guide.report['grain'] = dict(size=size, patch=patch, sd=round(float(grain.std()), 3),
                                 mean=round(float(grain.mean()), 3))
    assert abs(grain.mean()) < EXPOSURE_TOLERANCE, ('the exposure matches', guide.report['grain'])
    assert grain.std() > MIN_GRAIN_SD, ('grain on the flat field', guide.report['grain'])


def _quality_guide(quality):
    @still_capture_inputs
    @walkthrough(f'Shoot {quality[0]} with GRAIN EFFECT')
    def selected(camera, guide):
        _capture(camera, guide, quality=quality)
    selected.walkthrough_factory = True
    return selected


def _aspect_guide(aspect):
    @still_capture_inputs
    @walkthrough(f'Shoot {aspect.label} with GRAIN EFFECT')
    def selected(camera, guide):
        _capture(camera, guide, aspect=aspect.label)
    selected.walkthrough_factory = True
    return selected


fine_raw, normal_raw = (_quality_guide(quality) for quality in RAW_QUALITIES[:2])
# ULTRAFINE+RAW is a jpeg-max IMAGE QUALITY choice.
if built('jpeg-max'):
    ultrafine_raw = _quality_guide(RAW_QUALITIES[2])
for _aspect in ASPECTS:
    if MOD_ASPECTS or _aspect.label in NATIVE_ASPECTS:
        globals()['aspect_' + _aspect.label.replace(':', '_').replace('.', '_')] = _aspect_guide(_aspect)

if MOD_ASPECTS:
    @still_capture_inputs
    @walkthrough('Shoot 65:24 FINE+RAW with GRAIN EFFECT')
    def xpan_fine_raw(camera, guide):
        _capture(camera, guide, quality=RAW_QUALITIES[0], aspect='65:24')
