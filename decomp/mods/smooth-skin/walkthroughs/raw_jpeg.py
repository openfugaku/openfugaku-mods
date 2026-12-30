"""SMOOTH SKIN EFFECT STRONG in JPEG and in FINE+RAW: both cores smooth the still, and the photographs match.

RAW+JPEG's plane starts 16 bytes into a cache line (pitch 9888, 9792 pixel bytes a row), so no row starts a line.
The split sequential stage (lib/still-passes exr2/picture.c) once needed one and ran on CPU0 alone there. The RAF
preview's encode runs the pass (the JPEG's encode is its repeat), so the pass time is that run's."""
import json

import numpy as np

from fujimod.walkthroughs import walkthrough
from tools import still_timing_record
from tools.walkthroughs.developed_effects import RAW_QUALITIES, _jpeg_of, choose_quality
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.outcomes import apply_menu_choice

from . import _scene as scene
from .shooting_menu import APPLIED, ITEM, TOLERANCE, _prepare, _word

STRONG = 2
REPEATED = 6                 # smooth_skin_last_status after the JPEG encode that repeats the preview's
SMOOTH_ORDER = 180           # FM_LOOK_SMOOTH
# The JPEG and the RAW+JPEG JPEG develop the same exposure of the scene; JPEG rounding apart they agree.
MEAN_LEVELS = 1.0


def _pass_ms(camera, runs):
    """SMOOTH SKIN's time in the last `runs` still-pass runs, the longest (ms of lib/still-passes' 3 MHz count)."""
    record = still_timing_record.read(camera)
    if not record or 'shot_passes' not in record:
        return None
    counts = [run.get(SMOOTH_ORDER, 0) for run in record['shot_passes'][-runs:]]
    return max(counts) * 1000 / still_timing_record.TIMER_HZ


def _shoot(camera, guide, label, runs):
    count = _word(camera, 'smooth_skin_shots')
    camera.return_to_shooting()
    photo = _jpeg_of(camera, camera.take_photo())
    with guide.step(f'View the {label} photograph with SMOOTH SKIN EFFECT STRONG'):
        assert _word(camera, 'smooth_skin_shots') == count + 1, 'one pass per capture'
        assert _word(camera, 'smooth_skin_last_level') == STRONG
        shot = dict(path=photo['path'], status=_word(camera, 'smooth_skin_last_status'),
                    core1_rows=_word(camera, 'smooth_skin_last_core1_rows'), pass_ms=_pass_ms(camera, runs))
        shot['luma'] = scene.luma(camera, photo['path'])
    return shot


@still_capture_inputs
@walkthrough('Shoot SMOOTH SKIN EFFECT STRONG in JPEG and in FINE+RAW', role='test')
def raw_jpeg_two_cores(camera, guide):
    _prepare(camera, guide)
    apply_menu_choice(camera, guide, ITEM, STRONG, 'STRONG')
    jpeg = _shoot(camera, guide, 'FINE', 1)
    assert jpeg['status'] == APPLIED, jpeg['status']
    choose_quality(camera, guide, *RAW_QUALITIES[0])
    raw = _shoot(camera, guide, 'FINE+RAW', 2)
    assert raw['status'] == REPEATED, raw['status']
    assert raw['path'][:-4] != jpeg['path'][:-4]
    difference = np.abs(raw['luma'].astype(int) - jpeg['luma'].astype(int))
    textures = {k: float(scene.texture(s["luma"])) for k, s in (('jpeg', jpeg), ('raw_jpeg', raw))}
    guide.report['shots'] = {
        k: dict(core1_rows=s['core1_rows'], pass_ms=s['pass_ms'], texture=textures[k], path=s['path'])
        for k, s in (('jpeg', jpeg), ('raw_jpeg', raw))}
    guide.report['luma_difference'] = dict(mean=float(difference.mean()), max=int(difference.max()))
    (guide.output/'shots.json').write_text(json.dumps(
        dict(shots=guide.report['shots'], luma_difference=guide.report['luma_difference']), indent=1) + '\n')
    if 'FM_CoreJobs_refused' in camera.symbols:     # lib/core-jobs/exr2
        assert jpeg['core1_rows'], 'core 1 smooths rows of the JPEG still'
        assert raw['core1_rows'], 'core 1 smooths rows of the RAW+JPEG still'
    assert difference.mean() <= MEAN_LEVELS, guide.report['luma_difference']
    assert abs(textures['raw_jpeg'] / textures['jpeg'] - 1) <= TOLERANCE, textures
