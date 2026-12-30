"""Every compiled shooting-film choice: native commits and illustrated photo outcomes."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files, ordinary_still_inputs
from tools.walkthroughs.films.catalog import catalog, target_builtins
from tools.walkthroughs.films.choices import choose_film, expected_recipe
from tools.walkthroughs.films.effects import photo_workflow
from tools.walkthroughs.films.observe import wait_loaded
from tools.walkthroughs.films import xpp
from tools.walkthroughs.target import built_symbols_or_none
from .prepared import CARD_FILES, CARD_FILMS, ordinary_films_ready


films = target_builtins()
if xpp.built_choices(built_symbols_or_none()):
    films += (xpp.WARM_CHROME,)


def _film(first):
    @card_files({**CARD_FILES, "FUJIMOD/SETTINGS.JSN": b'{"films":{"hidden":[]}}\n'})
    @ordinary_still_inputs
    @walkthrough(f'Film Simulation {first+1} and its photograph',start_from=ordinary_films_ready)
    def selected(camera, guide):
        if xpp.selects_films(camera):
            wait_loaded(camera, CARD_FILMS)
            camera.set_focus_mode('mf')
            xpp.film_and_photograph(camera, guide, films[first].slug)
            return
        if any(film.value >= 200 for film in catalog(camera).films):
            wait_loaded(camera, CARD_FILMS)
        camera.set_focus_mode('mf')
        choose_film(camera, guide, 1 if first == 0 else 0)
        film = catalog(camera).builtins[first]
        choose_film(camera, guide, first)
        def verify_result(camera, guide):
            photo_workflow(camera, guide, value=film.value, label=film.label,
                           expected_recipe=expected_recipe(camera, first))
        camera.verify_option('film_picker', first, verify_result)
    selected.walkthrough_factory = True
    return selected


for _index in range(len(films)):
    globals()[f'film_{_index+1:02}'] = _film(_index)
