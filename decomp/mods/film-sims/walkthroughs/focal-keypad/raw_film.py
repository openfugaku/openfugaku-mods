"""X-S10 3.11: RAW CONVERSION develops with the RAW's film, whatever film is chosen for shooting.

An added film (NOSTALGIC Neg. here) is a choice over PROVIA for the pictures the camera takes. A RAW holds the camera's
own film, so a RAW taken with PROVIA must convert to PROVIA's picture while the added film is the chosen one:
film-sims has no added films on this body's RAW CONVERSION page (lib/film-engine/xp4/raw-conversion).

The scene is a still board picture and a conversion adds nothing random, so two conversions with one film are the same
picture, pixel for pixel. The guide converts without changing a setting on the page:

- a RAW taken with PROVIA, PROVIA chosen: the reference,
- a RAW taken with PROVIA, NOSTALGIC Neg. chosen before the conversion: the reference's picture and tone curves,
- a RAW taken with NOSTALGIC Neg., PROVIA chosen before the conversion: the reference again.

Between them the added film must still reach the camera's own pictures: the RAW taken with NOSTALGIC Neg. chosen, right
after a conversion, programs that film's curves for its embedded picture.
"""
from importlib import import_module
from io import BytesIO

import numpy as np
from PIL import Image

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import still_capture_inputs

tone = import_module('decomp.mods.film-sims.walkthroughs.focal-keypad.tone')
PROVIA, ADDED = tone.PROVIA, tone.NOSTALGIC


def _raw(camera, guide, key):
    """A RAW, and the three tone curves its own picture was developed with."""
    with guide.step(f'Take a RAW with {tone.NAMES[key]}'):
        photo = camera.take_raw_photo()
    return photo, tone._curves(tone._page(camera))[1]


def _convert(camera, guide, raw, taken, chosen):
    """(pixels, tone curves) of the JPEG RAW CONVERSION makes of `raw` with the page as it opens."""
    with guide.step(f'Convert the RAW taken with {tone.NAMES[taken]} while {tone.NAMES[chosen]} is chosen'):
        photo = camera.develop_raw_photo(raw)
        image = Image.open(BytesIO(camera.card_file(photo['path'])))
        image.load()
        assert image.size == tone.L, (photo['path'], image.size)
    assert camera.mod_value('film_choice_key') == chosen, hex(camera.mod_value('film_choice_key'))
    return np.asarray(image.convert('YCbCr'), np.int16), tone._curves(tone._page(camera))[1]


def _same(found, reference, what):
    apart = np.abs(found[0] - reference[0]).mean(axis=(0, 1)).round(3).tolist()
    print(f'RAW FILM {what}: mean difference (Y, Cb, Cr) from the reference {apart}, curves '
          f'{"the same" if found[1] == reference[1] else "different"}', flush=True)
    assert found[1] == reference[1], f'{what}: other tone curves than PROVIA\'s'
    assert apart == [0, 0, 0], (what, apart)


@still_capture_inputs
@walkthrough('RAW CONVERSION keeps the RAW\'s film while an added film is chosen on the X-S10', role='test')
def raw_keeps_its_film(camera, guide):
    camera.prepare_raw_capture()
    recipe = [tuple(points) for points in tone._recipe(camera, ADDED)]
    _raw(camera, guide, PROVIA)         # the first picture after the setup is exposed apart from the later ones

    raw, _ = _raw(camera, guide, PROVIA)
    reference = _convert(camera, guide, raw, PROVIA, PROVIA)
    assert reference[1] != recipe, 'the reference has the added film\'s curves'

    raw, _ = _raw(camera, guide, PROVIA)
    tone._choose_focal(camera, guide, ADDED)
    _same(_convert(camera, guide, raw, PROVIA, ADDED), reference, 'taken with PROVIA, NOSTALGIC Neg. chosen')

    # The added film is back for the camera's own pictures.
    raw, curves = _raw(camera, guide, ADDED)
    assert curves == recipe, 'the RAW after a conversion was not developed with the chosen film'
    tone._choose_focal(camera, guide, PROVIA)
    _same(_convert(camera, guide, raw, ADDED, PROVIA), reference, 'taken with NOSTALGIC Neg., PROVIA chosen')
    assert camera.focal_health().error == 0, camera.focal_health()
