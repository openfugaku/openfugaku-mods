"""HALATION on the JPEG of every IMAGE QUALITY with RAW and every ASPECT
RATIO, through native input: the JPEG gains the glow over a HALATION OFF
shot, and the RAF's sensor data is byte-identical to the OFF shot's."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.developed_effects import (
    ASPECT_INDEX, EXPOSURE_TOLERANCE, NATIVE_ASPECTS, RAW_QUALITIES,
    choose_aspect, choose_native_aspect, choose_quality, flat_patch, prepare,
    rings, shoot_pair,
)
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.films.catalog import selected_photo_dimensions
from tools.walkthroughs.framing.exposure import fixed_exposure
from tools.walkthroughs.framing.outcomes import ASPECTS, apply_menu_choice
from tools.walkthroughs.target import built

# The aspect-ratio mod's ratios when the build has it, else stock IMAGE SIZE's.
MOD_ASPECTS = built('aspect-ratio')


def _native_size(camera, label):
    """The L JPEG size of stock aspect `label` once chosen: the X30's from its checked
    stock size table (films.catalog.selected_photo_dimensions), else ASPECTS'."""
    if camera.catalog.firmware_id == 'x30-103':
        return selected_photo_dimensions(camera)
    return ASPECTS[ASPECT_INDEX[label]].dimensions[0]


def _capture(camera, guide, *, quality=None, aspect='3:2'):
    fixed_exposure(camera, guide, iso=200)
    # Without the aspect-ratio mod each guide chooses its stock L aspect: the
    # X30's default is L 4:3.
    if not MOD_ASPECTS:
        choose_native_aspect(camera, guide, aspect)
    elif aspect != '3:2':
        choose_aspect(camera, guide, aspect)
    if quality:
        choose_quality(camera, guide, *quality)
    prepare(camera, guide)
    size = ASPECTS[ASPECT_INDEX[aspect]].dimensions[0] if MOD_ASPECTS else _native_size(camera, aspect)
    shots = camera.word(camera.symbols['halation_shots'])
    pair = shoot_pair(
        camera, guide, effect='HALATION', raw=bool(quality), size=size,
        choose_off=lambda: apply_menu_choice(camera, guide, 'halation_strength_item', 0, 'OFF'),
        choose_on=lambda: apply_menu_choice(camera, guide, 'halation_strength_item', 4, 'ULTRA'))
    passes = camera.word(camera.symbols['halation_shots']) - shots
    off, on = pair['OFF']['planes'], pair['ON']['planes']
    assert passes == 1, ('one halation pass, the ON shot', passes)
    # RAW+JPEG: the RAF preview's encode adds the glow to the plane, and the
    # JPEG's encode of that plane passes through (status 6).
    assert camera.word(camera.symbols['halation_last_status']) == (6 if quality else 0)
    assert camera.word(camera.symbols['halation_last_lit']) > 0
    added = rings(on, size) - rings(off, size)
    flat = flat_patch(on, size) - flat_patch(off, size)
    guide.report['halation'] = dict(size=size, passes=passes, luma=[round(float(v), 3) for v in added[:, 0]],
                                    red=[round(float(v), 3) for v in added[:, 2] - added[:, 1]],
                                    flat_patch=round(float(flat.mean()), 3))
    assert abs(flat.mean()) < EXPOSURE_TOLERANCE, ('the exposure matches; the dark field away from lamps gets no glow',
                                     guide.report['halation'])
    assert (added[:, 0] > 0.1).all(), ('light around every lamp', guide.report['halation'])
    assert (added[:, 2] - added[:, 1] > 0).all(), ('WARM is red', guide.report['halation'])


def _quality_guide(quality):
    @still_capture_inputs
    @walkthrough(f'Shoot {quality[0]} with HALATION')
    def selected(camera, guide):
        _capture(camera, guide, quality=quality)
    selected.walkthrough_factory = True
    return selected


def _aspect_guide(aspect):
    @still_capture_inputs
    @walkthrough(f'Shoot {aspect.label} with HALATION')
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
    @walkthrough('Shoot 65:24 FINE+RAW with HALATION')
    def xpan_fine_raw(camera, guide):
        _capture(camera, guide, quality=RAW_QUALITIES[0], aspect='65:24')
