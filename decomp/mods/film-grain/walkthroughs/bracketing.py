"""FILM SIMULATION BKT develops two frames before encoding the first; each
JPEG still records its own film's grain: under STRENGTH AUTO at ISO 6400 the
MakerNote GrainEffectRoughness is 0 for ACROS (its own grain) and AUTO's 40
(1.25 times WEAK's 32) for the color films."""
import importlib

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.films.catalog import catalog
from tools.walkthroughs.framing.exposure import manual_exposure
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.framing.outcomes import manual_focus
from .raw_conversion import _grain_tags

_films = importlib.import_module('decomp.mods.film-sims.walkthroughs.bracketing')
SLOTS = ('acros', 'provia', 'velvia')
ROUGHNESS = {'acros': 0, 'provia': 40, 'velvia': 40}
AUTO_SETTINGS = card_files({'FUJIMOD/SETTINGS.JSN': b'{"films":{"hidden":[]},"grain":{"roughness":"auto"}}\n'})


@AUTO_SETTINGS
@still_capture_inputs
@walkthrough('Prepare FILM SIMULATION BKT with ACROS first')
def bracket_grain_ready(camera, guide):
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    camera.return_to_shooting()
    camera.wait_until(lambda: camera.word('film_grain_graininess') == 3,
                      'STRENGTH AUTO loaded from settings', seconds=10)
    manual_exposure(camera, guide, iso=6400)
    _films._drive_bracketing(camera, guide)
    camera.prepare_still_capture()
    slugs = [film.slug for film in catalog(camera).films]
    for slot, slug in enumerate(SLOTS):
        _films._choose_bracket(camera, guide, slot, slugs.index(slug))
        camera.return_to_shooting()


@AUTO_SETTINGS
@still_capture_inputs
@walkthrough('Shoot FILM SIMULATION BKT with each frame\'s grain', start_from=bracket_grain_ready)
def bracket_grain(camera, guide):
    films = {film.value: film for film in catalog(camera).films}
    slots = [films[value].slug for value in _films._bracket_values(camera)]
    assert tuple(slots) == SLOTS, slots
    photos = camera.take_photo(expected_count=3, hold_seconds=3)['photos']
    roughness = [_grain_tags(camera.card_file(photo['path']))[0] for photo in photos]
    guide.report['bracket_roughness'] = dict(zip(slots, roughness))
    assert camera.word('film_still_missing') == 0, 'every frame\'s passes must find its film record'
    with guide.step('View each frame\'s GrainEffectRoughness: ACROS 0, PROVIA and VELVIA 40'):
        assert roughness == [ROUGHNESS[slug] for slug in slots], guide.report['bracket_roughness']
