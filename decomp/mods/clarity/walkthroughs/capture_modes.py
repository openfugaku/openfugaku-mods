"""CLARITY on the JPEG of FINE+RAW, ULTRAFINE+RAW, 65:24 FINE+RAW and IMAGE
SIZE S, through native input: the JPEG's squares gain contrast over a CLARITY
0 shot, the pass runs once per capture (RAW+JPEG's JPEG encode passes
through, status 6) and the RAF's sensor data is byte-identical to the 0
shot's. On the X70 the pairs are shot at a fixed manual exposure (1/250, F8,
ISO 200, framing.exposure.fixed_exposure): Program AE steps between two
neighboring exposures on this scene (about 1.4 % apart in the sensor data),
and which one a shot gets depends only on when the shutter is pressed, with
CLARITY 0 as with +5. One capture runs the whole chain: CLARITY, grain and,
where the build has them, Color Chrome and halation."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.developed_effects import (
    ASPECT_INDEX, EXPOSURE_TOLERANCE, RAW_QUALITIES, _jpeg_of, choose_aspect, choose_quality, settle_exposure, shoot_pair,
)
from tools.walkthroughs.films.catalog import selected_photo_dimensions
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.exposure import fixed_exposure
from tools.walkthroughs.framing.outcomes import ASPECTS, apply_menu_choice, manual_focus
from tools.walkthroughs.framing.size import choose_size
from tools.walkthroughs.target import built

from . import _scene as scene

VALUES = tuple(range(5, -6, -1))  # clarity.c clarity_choices, top to bottom
APPLIED = (0, 3)
REPEAT = 6
# Size: the aspect-ratio table when the build has that mod, else the camera's selected photo size.
MOD_ASPECTS = built('aspect-ratio')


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
    scene.draw(camera, guide)
    camera.return_to_shooting()
    full = ASPECTS[ASPECT_INDEX[aspect]].dimensions[0]
    if MOD_ASPECTS:
        size = ASPECTS[ASPECT_INDEX[aspect]].dimensions[size_index]
    else:
        size = selected_photo_dimensions(camera)
    shots = camera.word(camera.symbols['clarity_shots'])
    pair = shoot_pair(
        camera, guide, effect='CLARITY', raw=bool(quality), size=size,
        choose_off=lambda: apply_menu_choice(camera, guide, 'clarity_item', VALUES.index(0), '0'),
        choose_on=lambda: apply_menu_choice(camera, guide, 'clarity_item', VALUES.index(5), '+5'))
    passes = camera.word(camera.symbols['clarity_shots']) - shots
    off = scene.contrast(pair['OFF']['planes'][:, :, 0], size, full)
    on = scene.contrast(pair['ON']['planes'][:, :, 0], size, full)
    guide.report['clarity'] = dict(size=size, passes=passes, contrast_off=round(off, 3), contrast_on=round(on, 3),
                                   last_width=camera.word(camera.symbols['clarity_last_width']))
    assert passes == 1, ('one clarity pass, the +5 capture', passes)
    status = camera.word(camera.symbols['clarity_last_status'])
    assert status == REPEAT if quality else status in APPLIED, status
    assert on - off > 3, ('squares gain contrast', guide.report['clarity'])


def _quality_guide(quality):
    @still_capture_inputs
    @walkthrough(f'Shoot {quality[0]} with CLARITY')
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
    @walkthrough('Shoot 65:24 FINE+RAW with CLARITY')
    def xpan_fine_raw(camera, guide):
        _capture(camera, guide, quality=RAW_QUALITIES[0], aspect='65:24')

    @still_capture_inputs
    @walkthrough('Shoot IMAGE SIZE S with CLARITY')
    def size_s(camera, guide):
        _capture(camera, guide, size_index=2)


# The chain needs GRAIN EFFECT; Color Chrome and HALATION join it where the build has them.
CHROME, HALATION = built('color-chrome'), built('halation')
CHAIN = (['COLOR CHROME'] if CHROME else []) + ['CLARITY', 'GRAIN EFFECT'] + (['HALATION'] if HALATION else [])


def chain_fine_raw(camera, guide):
    """Each effect runs exactly once on one RAW+JPEG capture (on the RAF
    preview's encode); the JPEG's encode of the same plane passes every one
    through (Color Chrome, CLARITY and halation status 6, grain skipped 3)."""
    choose_quality(camera, guide, *RAW_QUALITIES[0])
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    scene.draw(camera, guide)
    if CHROME:
        apply_menu_choice(camera, guide, 'color_chrome_effect_item', 2, 'STRONG')
    apply_menu_choice(camera, guide, 'clarity_item', VALUES.index(5), '+5')
    apply_menu_choice(camera, guide, 'film_grain_graininess_item', 2, 'STRONG')
    if HALATION:
        apply_menu_choice(camera, guide, 'halation_strength_item', 3, 'STRONG')
    camera.return_to_shooting()
    camera.take_photo()
    settle_exposure(camera)      # the first RAW+JPEG write drains before the next shutter
    effects = [('color_chrome_shots', 'color_chrome_last_status', REPEAT)] * CHROME + [
        ('clarity_shots', 'clarity_last_status', REPEAT), ('film_grain_shots', 'film_grain_last_skipped', 3)] + [
        ('halation_shots', 'halation_last_status', 6)] * HALATION
    before = [camera.word(camera.symbols[w]) for w, _, _ in effects]
    photo = _jpeg_of(camera, camera.take_photo())   # the screenshot needs the finished frame
    with guide.step('View the photograph with every effect'):
        after = [camera.word(camera.symbols[w]) for w, _, _ in effects]
        statuses = tuple(camera.word(camera.symbols[s]) for _, s, _ in effects)
        guide.report['chain'] = dict(passes=[a - b for a, b in zip(after, before)], statuses=statuses,
                                     photo=photo['path'])
        assert [a - b for a, b in zip(after, before)] == [1] * len(effects), guide.report['chain']
        assert statuses == tuple(e for _, _, e in effects), guide.report['chain']


if built('film-grain'):
    chain_fine_raw = still_capture_inputs(walkthrough(
        f"Shoot FINE+RAW with {', '.join(CHAIN[:-1])} and {CHAIN[-1]}")(chain_fine_raw))
else:
    del chain_fine_raw
