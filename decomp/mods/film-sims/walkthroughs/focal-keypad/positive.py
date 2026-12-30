"""X-S10 3.11: photographs with Positive Film (lib/films/xt4/positive_film.json), before and after a start.

The guide takes a still of the same scene with PROVIA and with each added film, then starts the camera again on its own
card (`restart_with_sd_card`) and takes one more with the film the start restored.

- The still's RECC pages (tone.py reads them) hold the three curves, the chroma row and the luma bands of
  positive_film.json, the file the film is written in; they are compared with that file and not with the camera's copy.
- The photograph is another picture than PROVIA's and than every other added film's: the mean difference of a pixel is at
  least DIFFERENT levels in one of Y, Cb and Cr. Two stills with one film differ by SAME at most.
- After the start SETTINGS.JSN names the film, the picker opens on it, and the photograph is the one from before.

Two stills are taken before the ones compared, one after each start: the first still after the setup is exposed apart from
the later ones (tone.py)."""
from importlib import import_module
import json
from pathlib import Path

import numpy as np

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import still_capture_inputs

keep = import_module('decomp.mods.film-sims.walkthroughs.focal-keypad.keep')
tone = keep.tone

FILM = json.loads((Path(__file__).resolve().parents[3] / 'lib/films/xt4/positive_film.json').read_text())
DIFFERENT, SAME = 3, 0.5


def _photograph(camera, guide, key, text):
    slot, curve = tone._symbols()
    shot = tone._shoot(camera, guide, text, slot, curve)
    return dict(shot, pixels=np.asarray(shot['image'].convert('YCbCr'), np.int16))


def _apart(a, b):
    """The mean difference of a pixel's Y, Cb and Cr."""
    return np.abs(a['pixels'] - b['pixels']).mean(axis=(0, 1)).round(3).tolist()


def _is_positive_film(shot):
    matrix, page = shot['ycbcr']['matrix'], shot['ycbcr']
    assert shot['tone'] == (tone.STANDARD, [tuple(FILM[name]) for name in ('points', 'points2', 'points3')]), shot['tone']
    assert [matrix[name] for name in ('m00', 'm11', 'm01', 'm10')] == FILM['chroma'], matrix
    assert list(page['edges']) == FILM['bounds'], page['edges']
    assert page['bands'] == tuple(zip(FILM['corrections'], FILM['gains'])), page['bands']


@still_capture_inputs
@walkthrough('Take photographs with Positive Film on the X-S10', role='test')
def positive_film(camera, guide):
    camera.prepare_still_capture()
    keep._started(camera)
    _photograph(camera, guide, keep.PROVIA, 'Take a first still (the setup\'s exposure)')
    shots = {keep.PROVIA: _photograph(camera, guide, keep.PROVIA, 'Take a still with PROVIA')}
    for key in (keep.NOSTALGIC, keep.REALA, keep.NEUTRAL, keep.POSITIVE):
        keep._choose(camera, guide, key, keep.SAVED_NAMES[key])
        shots[key] = _photograph(camera, guide, key, f'Take a still with {keep.CAPTIONS[key]}')
    positive = shots[keep.POSITIVE]
    with guide.step('Positive Film\'s curves, chroma and luma bands develop its still'):
        _is_positive_film(positive)
    apart = {keep.CAPTIONS[key]: _apart(positive, shot) for key, shot in shots.items() if key != keep.POSITIVE}
    print('POSITIVE FILM mean difference (Y, Cb, Cr) from', apart, 'bars (Cb, Cr)',
          {keep.CAPTIONS[key]: shot['bars'].round(1).tolist() for key, shot in shots.items()}, 'ramp (R, G, B, Y)',
          {keep.CAPTIONS[key]: shot['ramp'][::6].round(1).tolist() for key, shot in shots.items()})
    with guide.step('Positive Film\'s photograph is another picture than PROVIA\'s and the other added films\''):
        assert min(max(difference) for difference in apart.values()) >= DIFFERENT, apart

    keep._restart(camera, guide, 'Switch the camera off and start it again')
    assert keep._saved_film(camera) == 'positive_film', keep._saved_film(camera)
    keep._shows(camera, guide, keep.POSITIVE, 'Positive Film is in use after the start')
    camera.prepare_still_capture()
    _photograph(camera, guide, keep.POSITIVE, 'Take a first still after the start')
    after = _photograph(camera, guide, keep.POSITIVE, 'Take a still with Positive Film after the start')
    same = _apart(positive, after)
    print('POSITIVE FILM after the start: mean difference from the still before it', same)
    with guide.step('The still after the start is the same photograph'):
        _is_positive_film(after)
        assert max(same) <= SAME, same
    assert camera.focal_health().error == 0, camera.focal_health()
