"""Effect combinations through native input, for lib/still-passes' fused traversal (lib/still-passes/exr2/workers): COLOR
CHROME, CLARITY, GRAIN EFFECT and NEGATIVE run as one traversal of the plane when two or more of them change a
shot and every pass between them is idle. Each guide shoots one combination on a colored lamp scene and keeps the saved
files (shot.jpg, and shot.raf with RAW) in its output, so two builds' runs can be compared byte for byte
(the fused traversal must save the same bytes as the passes alone).
The guides themselves check that every chosen effect applied once and, on a build with lib/still-passes/exr2/workers, which
passes fused."""
from hashlib import sha256
import json

import numpy as np

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.developed_effects import (
    RAW_QUALITIES, _jpeg_of, choose_quality, raf_sections, settle_exposure)
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.framing.exposure import fixed_exposure
from tools.walkthroughs.framing.outcomes import manual_focus
from tools.walkthroughs.target import built
from tools.walkthroughs.teleconverter import choose_focal_length, offered
from tools import still_timing_record

WIDTH, HEIGHT = 4896, 3264
SECTIONS = {
    'chrome': ('color-chrome', {'effect': 'strong', 'blue': 'strong'}),
    'clarity': ('clarity', {'value': 5}),
    'grain': ('grain', {'roughness': 'strong', 'size': 'large'}),
    'halation': ('halation', {'strength': 'ultra'}),
    'negative': ('film-negative', {'negative': 'on'}),
    'borders': ('film-borders', {'borders': 'on'}),
}
# Per effect: its shot counter, and the status symbol and values that mean "applied".
APPLIED = {
    'chrome': ('color_chrome_shots', 'color_chrome_last_status', (0, 3, 4)),
    'clarity': ('clarity_shots', 'clarity_last_status', (0, 3, 4)),
    'grain': ('film_grain_shots', 'film_grain_last_skipped', (0,)),
    'halation': ('halation_shots', 'halation_last_status', (0, 3, 4)),
    'negative': ('negative_shots', 'negative_last_status', (0, 3, 4)),
    'borders': ('borders_shots', 'borders_last_status', (0,)),
}
# The status of an effect after a RAW+JPEG capture's JPEG encode, the repeat of the preview's.
# Camera: X-E2S 1.11 RAW+JPEG with COLOR CHROME STRONG read color_chrome_shots +1 and color_chrome_last_status 6, as the emulator does here.
REPEATED = {'chrome': (6,), 'clarity': (6,), 'grain': (3,), 'halation': (6,), 'negative': (6,), 'borders': (6,)}
FUSABLE = ('chrome', 'clarity', 'grain', 'negative')
# The mod that provides each effect: a combination is shot only on builds that link all of them.
OWNERS = {'chrome': 'color-chrome', 'clarity': 'clarity', 'grain': 'film-grain', 'halation': 'halation',
          'negative': 'film-borders', 'borders': 'film-borders'}
REPORTED = ('x70_still_fused_members', 'x70_still_fused_status', 'x70_still_fused_runs',
            'color_chrome_last_core1_bands', 'negative_last_core1_bands', 'clarity_last_status',
            'halation_last_status', 'halation_last_lit', 'x70_effect_arena_refusals')


def scene(camera, guide):
    """Saturated color bars (COLOR CHROME's subject) over a gray ramp, with three lamps (HALATION's)."""
    # A dark field (like developed_effects' lamp scene), so exposure clips the lamps and HALATION lights tiles.
    rgb = np.empty((HEIGHT, WIDTH, 3), np.uint8)
    rgb[:] = np.linspace(4, 48, WIDTH).astype(np.uint8)[None, :, None]
    colors = ((90, 12, 12), (12, 70, 20), (12, 20, 90), (95, 80, 8), (85, 15, 80), (8, 80, 85))
    step = WIDTH // len(colors)
    for i, color in enumerate(colors):
        rgb[HEIGHT // 3:2 * HEIGHT // 3, i * step:(i + 1) * step] = color
    yy, xx = np.mgrid[0:HEIGHT, 0:WIDTH]
    # Inside the 50 mm window (columns 1076..3819, rows 717..2546), so every focal length shows a glow.
    for x, y, r in ((1500, 1000, 30), (2450, 2000, 60), (3400, 1300, 15)):
        rgb[np.hypot(xx - x, yy - y) <= r] = 255
    data = rgb.tobytes()
    with guide.fixture('Color bars over a gray ramp, with three lamps'):
        camera.set_scene_rgb(WIDTH, HEIGHT, data)
    guide.report['scene'] = dict(width=WIDTH, height=HEIGHT, sha256=sha256(data).hexdigest())


def _words(camera, names):
    return {n: camera.word(camera.symbols[n]) for n in names if n in camera.symbols}


def _timing(camera):
    """lib/still-passes' shot-time record (x70_still_timing) of this capture's JPEG run: kernel-timer counts
    (3 MHz) of the whole chain and per pass, by order (the RAW+JPEG JPEG's run is the repeat; the preview's
    chain ran before it and is not kept)."""
    return still_timing_record.read(camera)


def _guide(effects, focal=0, raw=False, ultrafine=False):
    if not all(built(OWNERS[e]) for e in effects):
        return None
    settings = {SECTIONS[e][0]: SECTIONS[e][1] for e in effects}
    files = {'FUJIMOD/SETTINGS.JSN': json.dumps(settings).encode() + b'\n'}
    label = ' + '.join(e.upper() for e in effects) or 'NO EFFECT'
    where = ('28mm', '35mm', '50mm')[focal]

    def run(camera, guide):
        # A fixed exposure where the body has an aperture ring: the sensor data (the RAF's CFA) is the same in
        # every run, so two builds' photographs differ only where their passes do. On the X30 (no aperture ring)
        # fixed_exposure leaves program AE on the same scene (framing.exposure.fixed_exposure). The guides' names
        # keep 28mm: the X30 has no digital teleconverter, so they shoot the full frame as the X70's 28mm does.
        fixed_exposure(camera, guide, 800)
        manual_focus(camera, guide)
        camera.prepare_still_capture()
        scene(camera, guide)
        if focal:
            choose_focal_length(camera, guide, focal)
        if raw:
            choose_quality(camera, guide, *RAW_QUALITIES[0])
        if ultrafine:   # jpeg-max's ULTRA FINE (no RAW)
            choose_quality(camera, guide, 'ULTRAFINE', 6, 1, raw_format=0)
        camera.return_to_shooting()
        camera.take_photo()                      # exposure settles on the scene
        settle_exposure(camera)
        camera.return_to_shooting()
        before = _words(camera, [APPLIED[e][0] for e in effects])
        photo = _jpeg_of(camera, camera.take_photo())
        with guide.step(f'Keep the {label} photograph at {where}{" with RAW" if raw else ""}'):
            data = camera.card_file(photo['path'])
            (guide.output/'shot.jpg').write_bytes(data)
            found = dict(jpeg=photo['path'], jpeg_sha256=sha256(data).hexdigest(), bytes=len(data))
            if raw:
                raf = photo['path'][:-4] + '.RAF'
                (guide.output/'shot.raf').write_bytes(camera.card_file(raf))
                found['raf'] = raf_sections(camera, photo)
            found['words'] = _words(camera, REPORTED)
            found['timing'] = _timing(camera)
            if 'x70_plane_bands_record' in camera.symbols:   # lib/plane-bands' latest traversal
                runs = camera.word(camera.symbols['x70_plane_bands_runs'])
                record = camera.symbols['x70_plane_bands_record'] + 16 * ((runs - 1) % 16)
                found['plane_bands'] = dict(zip(('in_place', 'ticks', 'core1_bands', 'stolen'),
                                                (camera.word(record + 4 * i) for i in range(4))))
            after = _words(camera, [APPLIED[e][0] for e in effects])
            found['applied'] = {}
            for e in effects:
                shots, status, ok = APPLIED[e]
                value = camera.word(camera.symbols[status])
                found['applied'][e] = dict(shots=after[shots] - before[shots], status=value)
            guide.report['shot'] = found
            for e in effects:
                # RAW+JPEG: the preview's encode applied the effect; the JPEG's (the latest status) is the repeat.
                ok = REPEATED[e] if raw else APPLIED[e][2]
                assert found['applied'][e]['shots'] == 1, (e, 'one application per capture', found['applied'][e])
                assert found['applied'][e]['status'] in ok, (e, found['applied'][e])
            if 'halation' in effects and not raw:
                assert found['words'].get('halation_last_lit', 1), ('HALATION lit tiles: the glow is in the photograph', found['words'])
            if 'x70_still_fused_members' in camera.symbols and not raw:     # RAW+JPEG: the latest run is the repeat
                fused = [e for e in FUSABLE if e in effects]
                if len(fused) >= 2 and 'halation' not in effects:
                    assert found['words']['x70_still_fused_members'], ('the passes fused', found['words'])
                if fused and 'FM_CoreJobs_refused' in camera.symbols:     # lib/core-jobs/exr2
                    assert found['words']['x70_still_fused_status'] == 0 and found['plane_bands']['core1_bands'], (
                        'a still uses both cores', found['words'], found['plane_bands'])
    run.__name__ = ('_'.join(effects) or 'off') + f'_{where}' + ('_raw' if raw else '') + ('_ultrafine' if ultrafine else '')
    return still_capture_inputs(card_files(files)(
        walkthrough(f'Shoot {label} at {where}{" with RAW+JPEG" if raw else ""}{" at ULTRA FINE" if ultrafine else ""}')(run)))


chrome_grain_28mm = _guide(('chrome', 'grain'))
chrome_negative_28mm = _guide(('chrome', 'negative'))
grain_negative_28mm = _guide(('grain', 'negative'))
chrome_grain_negative_28mm = _guide(('chrome', 'grain', 'negative'))
chrome_grain_negative_borders_28mm = _guide(('chrome', 'grain', 'negative', 'borders'))
chrome_grain_halation_28mm = _guide(('chrome', 'grain', 'halation'))
chrome_grain_halation_negative_28mm = _guide(('chrome', 'grain', 'halation', 'negative'))
chrome_clarity_grain_28mm = _guide(('chrome', 'clarity', 'grain'))
clarity_grain_28mm = _guide(('clarity', 'grain'))
chrome_clarity_grain_negative_28mm = _guide(('chrome', 'clarity', 'grain', 'negative'))
# The four effects a body without film-borders offers, all at their strongest (an X100T camera froze on this shot).
chrome_clarity_grain_halation_28mm = _guide(('chrome', 'clarity', 'grain', 'halation'))
chrome_clarity_grain_halation_28mm_ultrafine = (_guide(('chrome', 'clarity', 'grain', 'halation'), ultrafine=True)
                                                if built('jpeg-max') else None)
all_28mm = _guide(('chrome', 'clarity', 'grain', 'halation', 'negative'))
chrome_28mm = _guide(('chrome',))
off_28mm = _guide(())                 # the reference: every effect's change shows against it
chrome_grain_28mm_raw = _guide(('chrome', 'grain'), raw=True)
chrome_grain_negative_28mm_raw = _guide(('chrome', 'grain', 'negative'), raw=True)
chrome_grain_halation_28mm_raw = _guide(('chrome', 'grain', 'halation'), raw=True)
if offered():
    chrome_grain_35mm = _guide(('chrome', 'grain'), focal=1)
    chrome_grain_negative_35mm = _guide(('chrome', 'grain', 'negative'), focal=1)
    chrome_grain_negative_50mm = _guide(('chrome', 'grain', 'negative'), focal=2)
    grain_negative_50mm = _guide(('grain', 'negative'), focal=2)
    chrome_clarity_grain_50mm = _guide(('chrome', 'clarity', 'grain'), focal=2)
    chrome_grain_halation_50mm = _guide(('chrome', 'grain', 'halation'), focal=2)
    chrome_grain_negative_50mm_raw = _guide(('chrome', 'grain', 'negative'), focal=2, raw=True)
