"""Every compiled shooting-film choice: native commits and illustrated photo outcomes."""
from tools.walkthroughs.applicability import needs_built, needs_linked
from tools.walkthroughs.films.catalog import CARD_LOADER
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files, ordinary_still_inputs

from tools.walkthroughs.films.catalog import CARD_IDS, Film, card_document, card_film_fixture, catalog
from tools.walkthroughs.films.choices import choose_film, expected_recipe
from tools.walkthroughs.films.effects import photo_workflow
from tools.walkthroughs.films.observe import wait_loaded
from tools.walkthroughs.films import xpp


def _film_choice(first):
    # The film's own file, and as many others as the build's loader has slots for.
    files, loaded = card_film_fixture((CARD_IDS[first],))

    @card_files({**files, "FUJIMOD/SETTINGS.JSN": b'{"films":{"hidden":[]}}\n'})
    @ordinary_still_inputs
    @walkthrough(f'Record and review card film {first + 1:02}')
    def selected(camera, guide):
        wait_loaded(camera, loaded)
        camera.set_focus_mode('mf')
        if xpp.selects_films(camera):
            document = card_document(Film(f'card_{CARD_IDS[first]}', f'Desert {first + 1:02}', CARD_IDS[first], 0))
            xpp.film_and_photograph(camera, guide, None, card=(CARD_IDS[first], document))
            return
        films = [(index, film) for index, film in enumerate(catalog(camera).films)
                 if film.value >= 200]
        index, film = films[first]
        choose_film(camera, guide, index)

        def verify_result(camera, guide):
            photo_workflow(camera, guide, value=film.value, label=film.label,
                           expected_recipe=expected_recipe(camera, index))
        camera.verify_option('film_picker', index, verify_result)

    selected.walkthrough_factory = True
    return needs_linked(CARD_LOADER)(selected)


for _first in range(len(CARD_IDS)):
    globals()[f'card_films_{_first+1:02}'] = _film_choice(_first)
