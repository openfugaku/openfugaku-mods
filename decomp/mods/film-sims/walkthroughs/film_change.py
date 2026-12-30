"""The first photo after a film change is developed with the new film.

FINE+RAW develops each shot twice and the X70 runs a shot's passes after the first, so a pass that took the oldest
development's film gave the next shot the film before the change. COLOR CHROME picks REALA ACE's own table by the
film, so the shot after REALA ACE is the one that shows a stale film there. Every pass that depends on the film must
leave the first shot after a change equal to the next, which nothing separates from it but the change.
"""
import numpy as np

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.developed_effects import RAW_QUALITIES, choose_quality
from tools.walkthroughs.drive import hold_burst, select_burst_drive
from tools.walkthroughs.films.catalog import catalog
from tools.walkthroughs.films.choices import choose_film
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.framing.outcomes import manual_focus

# Grain differs from shot to shot by design.
SETTINGS = card_files({'FUJIMOD/SETTINGS.JSN': b'{"films":{"hidden":[]},"grain":{"roughness":"off"}}\n'})


def _rgb(camera, photo):
    evidence = camera.photo_store.get(photo['path'])
    pixels = np.asarray(evidence.rgb(), dtype=np.int16)
    evidence.release_pixels()
    return pixels


def _shoot_in_order(camera, guide, slugs):
    """One photo per entry, each through the film picker so that only the previous film differs."""
    films = [film.slug for film in catalog(camera).films]
    photos = []
    for slug in slugs:
        choose_film(camera, guide, films.index(slug))
        camera.return_to_shooting()
        photos.append(camera.take_photo())
    return photos


def _first_equals_second(camera, guide, photos, label):
    difference = np.abs(_rgb(camera, photos[-2]) - _rgb(camera, photos[-1]))
    result = guide.report['film_change'] = {'mean': float(difference.mean()), 'max': int(difference.max())}
    with guide.step(f'Compare the first {label} photo with the second'):
        assert result['max'] == 0, result
    assert camera.word('film_still_missing') == 0, 'every photo\'s passes must find its film record'


@SETTINGS
@still_capture_inputs
@needs_linked('film_still_encode')
@walkthrough('Change the film between two FINE+RAW photos')
def raw_jpeg_after_film_change(camera, guide):
    manual_focus(camera, guide)
    choose_quality(camera, guide, *RAW_QUALITIES[0])
    camera.prepare_still_capture()
    photos = _shoot_in_order(camera, guide, ('acros', 'classic_neg', 'classic_neg'))
    _first_equals_second(camera, guide, photos, 'CLASSIC Neg.')


@SETTINGS
@still_capture_inputs
@needs_linked('film_still_encode')
@walkthrough('Shoot PROVIA after REALA ACE')
def provia_after_reala_ace(camera, guide):
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    photos = _shoot_in_order(camera, guide, ('reala_ace', 'provia', 'provia'))
    _first_equals_second(camera, guide, photos, 'PROVIA')


@SETTINGS
@still_capture_inputs
@needs_linked('film_still_encode')
@walkthrough('Change the film between two FINE+RAW bursts')
def raw_burst_after_film_change(camera, guide):
    """A burst develops its frames on alternating stages, which the next burst reuses."""
    manual_focus(camera, guide)
    choose_quality(camera, guide, *RAW_QUALITIES[0])
    camera.prepare_still_capture()
    films = [film.slug for film in catalog(camera).films]
    select_burst_drive(camera, guide)
    camera.return_to_shooting()
    frames = []
    for slug in ('acros', 'classic_neg'):
        choose_film(camera, guide, films.index(slug))
        camera.return_to_shooting()
        paths = [path for path in hold_burst(camera, guide, 2) if path.upper().endswith('.JPG')]
        frames = [_rgb(camera, {'path': path}) for path in paths]
    with guide.step('Compare the first CLASSIC Neg. burst\'s photos with its last'):
        assert len(frames) > 1, paths
        difference = guide.report['burst'] = [int(np.abs(frame - frames[-1]).max()) for frame in frames]
        assert not any(difference), difference
    assert camera.word('film_still_missing') == 0, 'every photo\'s passes must find its film record'
