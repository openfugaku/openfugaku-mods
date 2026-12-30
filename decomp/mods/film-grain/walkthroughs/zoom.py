"""GRAIN EFFECT looks the same at 35 and 50 mm as at 28 mm, like changing lenses: the same strength and size in the
saved JPEG. With DIGITAL TELE-CONV. upscaling on, the encoder scales a centered window of the plane up by 1.25 or 1.79
after the grain, so lib/grain filters the zoomed template finer by the zoom (the zoomed kernels in grain.c, fitted with
tools/film_grain/zoom.py). With upscaling off (the default) it saves the window at its own size, so the grain is
28 mm's, pixel for pixel: the still passes report no enlargement (zoom 4096). The grain alone is the ON photograph minus the OFF one at the same focal length and manual
exposure (the picture's own noise cancels), on a flat gray picture. Compared with 28 mm: sd, the half-width of the
horizontal autocorrelation, lag 1 and 3 on both axes, and the radial power spectrum.

28 mm SMALL is independent per pixel, finer than the 50 mm window's pixels scaled up 1.79 times, so SMALL at 50 mm
cannot match: its kernel trades a 25 % larger half-width against ringing at lag 2 (host table: tools/film_grain/zoom.py)."""
import json

import numpy as np

from fujimod.walkthroughs import walkthrough
from tools.film_grain.zoom import compare, statistics
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.framing.exposure import manual_exposure
from tools.walkthroughs.framing.outcomes import apply_menu_choice, manual_focus
from tools.walkthroughs.teleconverter import FOCAL_LENGTHS, choose_focal_length, luma_of, offered

TOLERANCE = 0.10                        # sd and half-width against 28 mm
LAG1 = {'35mm': .05, '50mm': .10}       # lag 1 difference, each axis
LAG3 = .12
SPECTRUM = {'35mm': .15, '50mm': .25}   # L1 distance of the radial spectrum's shares (0 identical, 2 disjoint)
SMALL_50MM = dict(half_width=1.30, lag1=.25, spectrum=.40)
# STRENGTH choices by stored roughness (grain.schema.json): the menu index and label.
GRAININESS = {'weak': (1, 'WEAK'), 'strong': (2, 'STRONG')}
# SIZE choices by menu label, as stored (grain.schema.json).
SIZE_NAMES = {'SMALL': 'small', 'LARGE': 'large'}


def grain_only(on, off):
    """The central 1024 x 1024 of ON minus OFF."""
    h, w = on.shape
    rows, columns = slice(h//2-512, h//2+512), slice(w//2-512, w//2+512)
    return on[rows, columns].astype(float) - off[rows, columns]


REFERENCE = {}                          # (graininess, size) -> 28 mm statistics, per image setting


def _prepare(camera, guide):
    """Manual exposure, MF, the flat gray picture and the still that settles its first develop."""
    manual_exposure(camera, guide, iso=200)
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    with guide.fixture('A flat gray picture'):
        camera.set_scene_rgb(4896, 3264, np.full((3264, 4896, 3), 118, np.uint8).tobytes())
    # The first still after a scene and exposure change develops with a
    # half-level black error: a broad -1/0 field that corrupts 28 mm's base.
    # A discarded still settles the still pipeline before the measured pair.
    camera.take_photo()


def _shoot(camera, guide, label):
    camera.return_to_shooting()
    camera.wait_until(lambda: camera.word(camera.symbols['film_grain_building']) == 0,
                      'GRAIN EFFECT ready', seconds=10)
    photo = camera.take_photo()
    with guide.step(f'View the GRAIN EFFECT {label} photograph'):
        return luma_of(camera, photo)


def _measure(camera, guide, graininess, other, *, restore):
    """The grain alone at one digital focal length.

    The effect starts ON: the card fixture sets it, and the reference guide
    puts it back after its own OFF photograph.
    """
    index, label = GRAININESS[graininess]
    choose_focal_length(camera, guide, other)
    on = _shoot(camera, guide, f'ON at {FOCAL_LENGTHS[other]}')
    apply_menu_choice(camera, guide, 'film_grain_graininess_item', 0, 'OFF')
    off = _shoot(camera, guide, f'OFF at {FOCAL_LENGTHS[other]}')
    if restore:
        apply_menu_choice(camera, guide, 'film_grain_graininess_item', index, label)
    return statistics(grain_only(on, off))


def _summary(stats):
    return {k: round(float(v), 3) for k, v in stats.items() if k != 'spectrum'}


def _settings(graininess, size, upscale):
    return json.dumps({'grain': {'roughness': graininess, 'size': SIZE_NAMES[size]},
                       'teleconverter': {'upscale_jpeg': upscale}}).encode() + b'\n'


def _suffix(upscale):
    return '' if upscale else '_native'


def _pipeline(graininess, size, upscale=True):
    """Boot-time preparation every measurement at one image setting resumes."""
    label = f'{GRAININESS[graininess][1]} {size}' + ('' if upscale else ', crops saved at their own size')
    settings = _settings(graininess, size, upscale)

    def run(camera, guide):
        _prepare(camera, guide)
    run.__name__ = f'{graininess}_{size.lower()}{_suffix(upscale)}_pipeline'
    return still_capture_inputs(card_files({'FUJIMOD/SETTINGS.JSN': settings})(
        walkthrough(f'Settle the still pipeline at {label}')(run)))


def _reference(graininess, size, pipeline, upscale=True):
    """Measure 28 mm once for this image setting; the zoom guides compare against it."""
    label = f'{GRAININESS[graininess][1]} {size}' + ('' if upscale else ', crops saved at their own size')
    settings = _settings(graininess, size, upscale)

    def run(camera, guide):
        stats = _measure(camera, guide, graininess, 0, restore=True)
        assert stats['sd'] > 0, ('No 28 mm grain to compare against', stats['sd'])
        REFERENCE[(graininess, size, upscale)] = stats
        guide.report['grain'] = dict(_summary(stats), against_28mm=None,
                                     zoom=camera.word(camera.symbols['film_grain_last_zoom']))
    run.__name__ = f'{graininess}_{size.lower()}{_suffix(upscale)}_28mm'
    return still_capture_inputs(card_files({'FUJIMOD/SETTINGS.JSN': settings})(
        walkthrough(f'Measure {label} grain at 28mm', start_from=pipeline)(run)))


def _guide(graininess, size, other, reference, upscale=True):
    focal = FOCAL_LENGTHS[other]
    label = f'{GRAININESS[graininess][1]} {size}'

    def run(camera, guide):
        base = REFERENCE.get((graininess, size, upscale))
        assert base is not None, f'Run {reference.__name__} in this run before this guide'
        stats = _measure(camera, guide, graininess, other, restore=False)
        found = dict(_summary(stats), against_28mm={k: round(v, 3) for k, v in compare(stats, base).items()},
                     zoom=camera.word(camera.symbols['film_grain_last_zoom']))
        guide.report['grain'] = found
        against = found['against_28mm']
        if not upscale:
            assert found['zoom'] == 4096, found
            limits = dict(half_width=1 + TOLERANCE, lag1=LAG1['35mm'], spectrum=SPECTRUM['35mm'])
        else:
            assert found['zoom'] == (3279, 2295)[other-1], found
            limits = SMALL_50MM if size == 'SMALL' and other == 2 else dict(
                half_width=1 + TOLERANCE, lag1=LAG1[focal], spectrum=SPECTRUM[focal])
        assert abs(against['sd'] - 1) <= TOLERANCE, ('strength', focal, against, found)
        assert 1 - TOLERANCE <= against['half_width'] <= limits['half_width'], ('size', focal, against, found)
        for key in ('h1', 'v1'):
            assert abs(against[key]) <= limits['lag1'], ('texture', key, focal, against, found)
        for key in ('h3', 'v3'):
            assert abs(against[key]) <= LAG3, ('texture', key, focal, against, found)
        assert against['spectrum'] <= limits['spectrum'], ('spectrum', focal, against, found)
    run.__name__ = f'{label.lower().replace(" ", "_")}{_suffix(upscale)}_{focal}'
    saved = '' if upscale else ', the crop saved at its own size,'
    return still_capture_inputs(
        walkthrough(f'Keep {label} grain the same strength and size at {focal}{saved} as at 28mm',
                    start_from=reference)(run))


if offered():
    weak_small_pipeline = _pipeline('weak', 'SMALL')
    weak_large_pipeline = _pipeline('weak', 'LARGE')
    strong_small_pipeline = _pipeline('strong', 'SMALL')
    strong_large_pipeline = _pipeline('strong', 'LARGE')
    weak_small_28mm = _reference('weak', 'SMALL', weak_small_pipeline)
    weak_large_28mm = _reference('weak', 'LARGE', weak_large_pipeline)
    strong_small_28mm = _reference('strong', 'SMALL', strong_small_pipeline)
    strong_large_28mm = _reference('strong', 'LARGE', strong_large_pipeline)
    weak_small_35mm = _guide('weak', 'SMALL', 1, weak_small_28mm)
    weak_small_50mm = _guide('weak', 'SMALL', 2, weak_small_28mm)
    weak_large_35mm = _guide('weak', 'LARGE', 1, weak_large_28mm)
    weak_large_50mm = _guide('weak', 'LARGE', 2, weak_large_28mm)
    strong_small_35mm = _guide('strong', 'SMALL', 1, strong_small_28mm)
    strong_small_50mm = _guide('strong', 'SMALL', 2, strong_small_28mm)
    strong_large_35mm = _guide('strong', 'LARGE', 1, strong_large_28mm)
    strong_large_50mm = _guide('strong', 'LARGE', 2, strong_large_28mm)
    strong_small_native_pipeline = _pipeline('strong', 'SMALL', upscale=False)
    strong_large_native_pipeline = _pipeline('strong', 'LARGE', upscale=False)
    strong_small_native_28mm = _reference('strong', 'SMALL', strong_small_native_pipeline, upscale=False)
    strong_large_native_28mm = _reference('strong', 'LARGE', strong_large_native_pipeline, upscale=False)
    strong_small_native_35mm = _guide('strong', 'SMALL', 1, strong_small_native_28mm, upscale=False)
    strong_small_native_50mm = _guide('strong', 'SMALL', 2, strong_small_native_28mm, upscale=False)
    strong_large_native_35mm = _guide('strong', 'LARGE', 1, strong_large_native_28mm, upscale=False)
    strong_large_native_50mm = _guide('strong', 'LARGE', 2, strong_large_native_28mm, upscale=False)
